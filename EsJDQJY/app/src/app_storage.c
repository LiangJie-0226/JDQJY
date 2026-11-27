#include "app_storage.h"
#include "bsp_ads1278.h"
#include "bsp_data_flash.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "usb_debug.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/*
 * Data Flash记录采用“两阶段提交”：先写未提交头和Payload，读回CRC正确后，
 * 最后把committed字段从全1编程为固定标志。NOR Flash只能把1写成0，这种顺序
 * 可以在任意掉电点识别不完整记录，无需回写整个记录头。
 */
#define APP_STORAGE_RECORD_MAGIC                0x4A445152UL /* "JDQR" */
#define APP_STORAGE_RECORD_VERSION              1U
#define APP_STORAGE_RECORD_COMMITTED            0x434F4D54UL /* "COMT" */
#define APP_STORAGE_RECORD_UNCOMMITTED          0xFFFFFFFFUL
#define APP_STORAGE_CRC32_INITIAL               0xFFFFFFFFUL
#define APP_STORAGE_CRC32_POLYNOMIAL            0xEDB88320UL
#define APP_STORAGE_SELF_TEST_MAGIC             0x53544F52UL /* "STOR" */
#define APP_STORAGE_AMC_CALIBRATION_MAGIC       0x414D4343UL /* "AMCC" */
#define APP_STORAGE_AMC_CALIBRATION_VERSION     1U

typedef struct {
    uint32_t magic;                         /* 固定JDQR魔数，排除空白或随机数据。 */
    uint16_t version;                       /* 记录格式版本，用于未来兼容升级。 */
    uint16_t record_type;                   /* 测试结果或故障波形。 */
    uint32_t sequence;                      /* 业务记录序号，同时决定循环槽位。 */
    uint32_t payload_length;                /* 头部之后的有效负载长度。 */
    uint32_t payload_crc32;                 /* 仅覆盖Payload的IEEE CRC32。 */
    uint32_t committed;                     /* 最后写入COMT才表示记录完整。 */
    uint32_t reserved;                      /* 保留为全1，供格式扩展。 */
} app_storage_record_header_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t segment_count;
    uint32_t payload_crc32;
    bsp_amc131m02_calibration_segment_t
        segments[BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT];
} app_storage_amc_calibration_t;

/* 所有静态读写缓冲都受s_storage_mutex保护，因此无需为每个任务重复分配。 */
static SemaphoreHandle_t s_storage_mutex;
static uint8_t s_storage_ready;
static app_storage_status_t s_boot_self_test_status = APP_STORAGE_ERROR_NOT_READY;
static uint32_t s_boot_erase_address;
static bsp_data_flash_status_t s_boot_erase_error;
static uint8_t s_io_buffer[APP_STORAGE_IO_CHUNK_BYTES];
static app_adc_buffer_sample_t s_wave_buffer[APP_STORAGE_WAVE_CHUNK_SAMPLES];

/* CRC32增量更新，允许对Flash和SDRAM数据分块计算而不创建整块副本。 */
static uint32_t app_storage_crc32_update(uint32_t crc,
                                         const uint8_t *data,
                                         uint32_t length)
{
    uint32_t index;
    uint32_t bit;

    for(index = 0U; index < length; index++) {
        crc ^= data[index];
        for(bit = 0U; bit < 8U; bit++) {
            if(0U != (crc & 1U)) {
                crc = (crc >> 1U) ^ APP_STORAGE_CRC32_POLYNOMIAL;
            } else {
                crc >>= 1U;
            }
        }
    }
    return crc;
}

uint32_t app_storage_crc32(const void *data, uint32_t length)
{
    uint32_t crc = APP_STORAGE_CRC32_INITIAL;

    if((NULL == data) && (length > 0U)) {
        return 0U;
    }
    crc = app_storage_crc32_update(crc, (const uint8_t *)data, length);
    return crc ^ APP_STORAGE_CRC32_INITIAL;
}

/* 在限定时间内获取Data Flash唯一访问权，避免两个任务交叉拉动CS#。 */
static app_storage_status_t app_storage_lock(void)
{
    if(NULL == s_storage_mutex) {
        return APP_STORAGE_ERROR_MUTEX;
    }
    if(pdTRUE != xSemaphoreTake(s_storage_mutex,
                                pdMS_TO_TICKS(APP_STORAGE_MUTEX_TIMEOUT_MS))) {
        return APP_STORAGE_ERROR_MUTEX;
    }
    return APP_STORAGE_OK;
}

static void app_storage_unlock(void)
{
    (void)xSemaphoreGive(s_storage_mutex);
}

static void app_storage_log_erase_failure(uint32_t sector, bsp_data_flash_status_t status)
{
    char log[96];
    const int size = snprintf(log, sizeof(log),
        "\r\n[存储] Data Flash 擦除失败 address=0x%08lX bsp=%d\r\n",
        (unsigned long)sector, (int)status);
    if(size > 0 && size < (int)sizeof(log)) {
        (void)usb_debug_write_frame((const uint8_t *)log, (uint16_t)size);
    }
}

/* 按4KB物理扇区遍历擦除一个固定槽；调用地址和长度必须来自分区宏。 */
static app_storage_status_t app_storage_erase_range(uint32_t address,
                                                    uint32_t length)
{
    uint32_t offset;

    for(offset = 0U; offset < length; offset += BSP_DATA_FLASH_SECTOR_SIZE) {
        const uint32_t sector = address + offset;
        const bsp_data_flash_status_t status = bsp_data_flash_erase_sector(sector);
        if(BSP_DATA_FLASH_OK != status) {
            if(s_boot_self_test_status == APP_STORAGE_ERROR_NOT_READY) {
                s_boot_erase_address = sector;
                s_boot_erase_error = status;
            } else {
                app_storage_log_erase_failure(sector, status);
            }
            return APP_STORAGE_ERROR_ERASE;
        }
    }
    return APP_STORAGE_OK;
}

/* 从Data Flash按256字节分块读回Payload并与写入前CRC比较。 */
static app_storage_status_t app_storage_verify_crc(uint32_t address,
                                                   uint32_t length,
                                                   uint32_t expected_crc)
{
    uint32_t offset = 0U;
    uint32_t chunk;
    uint32_t crc = APP_STORAGE_CRC32_INITIAL;

    while(offset < length) {
        chunk = length - offset;
        if(chunk > sizeof(s_io_buffer)) {
            chunk = sizeof(s_io_buffer);
        }
        if(BSP_DATA_FLASH_OK != bsp_data_flash_read(address + offset,
                                                    s_io_buffer,
                                                    chunk)) {
            return APP_STORAGE_ERROR_READ;
        }
        crc = app_storage_crc32_update(crc, s_io_buffer, chunk);
        offset += chunk;
    }
    crc ^= APP_STORAGE_CRC32_INITIAL;
    return (crc == expected_crc) ? APP_STORAGE_OK : APP_STORAGE_ERROR_CRC;
}

/*
 * 读取并验证记录头。除魔数、版本、类型和提交标志外，还检查sequence，
 * 防止循环覆盖后调用者把同一槽中的新记录误认为旧记录。
 */
static app_storage_status_t app_storage_read_header(uint32_t address,
                                                    uint16_t expected_type,
                                                    uint32_t expected_sequence,
                                                    uint32_t slot_size,
                                                    app_storage_record_header_t *header)
{
    if(BSP_DATA_FLASH_OK != bsp_data_flash_read(address,
                                                (uint8_t *)header,
                                                sizeof(*header))) {
        return APP_STORAGE_ERROR_READ;
    }
    if((APP_STORAGE_RECORD_MAGIC != header->magic) ||
       (APP_STORAGE_RECORD_VERSION != header->version) ||
       (expected_type != header->record_type) ||
       (expected_sequence != header->sequence) ||
       (APP_STORAGE_RECORD_COMMITTED != header->committed) ||
       (header->payload_length > (slot_size - sizeof(*header)))) {
        return APP_STORAGE_ERROR_FORMAT;
    }
    return APP_STORAGE_OK;
}

/* 单独编程committed字段，这是两阶段提交的最后一步。 */
static app_storage_status_t app_storage_commit_record(uint32_t slot_address)
{
    uint32_t committed = APP_STORAGE_RECORD_COMMITTED;
    uint32_t commit_address = slot_address +
        (uint32_t)offsetof(app_storage_record_header_t, committed);

    if(BSP_DATA_FLASH_OK != bsp_data_flash_program(commit_address,
                                                   (const uint8_t *)&committed,
                                                   sizeof(committed))) {
        return APP_STORAGE_ERROR_WRITE;
    }
    return APP_STORAGE_OK;
}

/*
 * 使用最后一个专用4KB扇区验证Data Flash真实擦写能力。
 * 已存在正确图样时只读CRC，不重复擦除；首次或图样损坏时才重新擦写。
 */
static app_storage_status_t app_storage_self_test_locked(void)
{
    uint32_t index;
    uint32_t expected_crc;
    uint32_t read_crc;
    uint32_t read_magic;
    const uint32_t test_magic = APP_STORAGE_SELF_TEST_MAGIC;

    memset(s_io_buffer, 0, sizeof(s_io_buffer));
    /* 使用memcpy写入32位值，避免把uint8_t数组强转后产生未对齐访问。 */
    memcpy(s_io_buffer, &test_magic, sizeof(test_magic));
    for(index = sizeof(uint32_t); index < sizeof(s_io_buffer); index++) {
        s_io_buffer[index] = (uint8_t)(index ^ 0xA5U);
    }
    expected_crc = app_storage_crc32(s_io_buffer, sizeof(s_io_buffer));

    /* 已存在且正确时只读校验，不重复擦写，减少自检扇区磨损。 */
    if(BSP_DATA_FLASH_OK == bsp_data_flash_read(APP_STORAGE_SELF_TEST_ADDRESS,
                                                (uint8_t *)s_wave_buffer,
                                                sizeof(s_io_buffer))) {
        read_crc = app_storage_crc32(s_wave_buffer, sizeof(s_io_buffer));
        memcpy(&read_magic, s_wave_buffer, sizeof(read_magic));
        if((read_crc == expected_crc) &&
           (read_magic == APP_STORAGE_SELF_TEST_MAGIC)) {
            return APP_STORAGE_OK;
        }
    }

    if(APP_STORAGE_OK != app_storage_erase_range(APP_STORAGE_SELF_TEST_ADDRESS,
                                                 APP_STORAGE_SELF_TEST_SIZE)) {
        return APP_STORAGE_ERROR_ERASE;
    }
    if(BSP_DATA_FLASH_OK != bsp_data_flash_program(APP_STORAGE_SELF_TEST_ADDRESS,
                                                   s_io_buffer,
                                                   sizeof(s_io_buffer))) {
        return APP_STORAGE_ERROR_WRITE;
    }
    return app_storage_verify_crc(APP_STORAGE_SELF_TEST_ADDRESS,
                                  sizeof(s_io_buffer),
                                  expected_crc);
}

app_storage_status_t app_storage_init(void)
{
    const app_adc_buffer_status_t adc_status = app_adc_buffer_init();
    s_storage_ready = 0U;
    s_boot_self_test_status = APP_STORAGE_ERROR_NOT_READY;
    s_boot_erase_address = 0U;
    s_boot_erase_error = BSP_DATA_FLASH_OK;

    /* 网络参数只依赖 Data Flash，SDRAM 缓冲故障不应阻止 Flash 初始化。 */
    if(0U == bsp_data_flash_ready()) {
        return APP_STORAGE_ERROR_NOT_READY;
    }
    s_storage_mutex = xSemaphoreCreateMutex();
    if(NULL == s_storage_mutex) {
        s_boot_self_test_status = APP_STORAGE_ERROR_MUTEX;
        return APP_STORAGE_ERROR_MUTEX;
    }

#if (APP_STORAGE_BOOT_SELF_TEST_ENABLE != 0U)
    s_boot_self_test_status = app_storage_self_test_locked();
    if(APP_STORAGE_OK != s_boot_self_test_status) {
        return s_boot_self_test_status;
    }
#else
    s_boot_self_test_status = APP_STORAGE_OK;
#endif
    if(APP_ADC_BUFFER_OK != adc_status) {
        return APP_STORAGE_ERROR_BUFFER;
    }
    s_storage_ready = 1U;
    return APP_STORAGE_OK;
}

uint8_t app_storage_ready(void)
{
    return s_storage_ready;
}

app_storage_status_t app_storage_boot_self_test_status(void)
{
    return s_boot_self_test_status;
}

app_storage_status_t app_storage_self_test(void)
{
    app_storage_status_t status;

    if((0U == s_storage_ready) || (0U == bsp_data_flash_ready())) {
        return APP_STORAGE_ERROR_NOT_READY;
    }
    status = app_storage_lock();
    if(APP_STORAGE_OK != status) {
        return status;
    }
    status = app_storage_self_test_locked();
    app_storage_unlock();
    return status;
}

app_storage_status_t app_storage_test_record_save(uint32_t sequence,
                                                  const void *payload,
                                                  uint32_t payload_length)
{
    app_storage_record_header_t header;
    app_storage_status_t status;
    uint32_t slot_count = APP_STORAGE_TEST_SIZE / APP_STORAGE_TEST_SLOT_SIZE;
    uint32_t address;

    if((NULL == payload) || (0U == payload_length)) {
        return APP_STORAGE_ERROR_ARGUMENT;
    }
    if(payload_length > (APP_STORAGE_TEST_SLOT_SIZE - sizeof(header))) {
        return APP_STORAGE_ERROR_RANGE;
    }
    if(0U == s_storage_ready) {
        return APP_STORAGE_ERROR_NOT_READY;
    }

    status = app_storage_lock();
    if(APP_STORAGE_OK != status) {
        return status;
    }
    /* sequence对槽数取模，实现固定容量循环覆盖，不需要动态分配表。 */
    address = APP_STORAGE_TEST_BASE +
              ((sequence % slot_count) * APP_STORAGE_TEST_SLOT_SIZE);
    header.magic = APP_STORAGE_RECORD_MAGIC;
    header.version = APP_STORAGE_RECORD_VERSION;
    header.record_type = APP_STORAGE_RECORD_TEST_RESULT;
    header.sequence = sequence;
    header.payload_length = payload_length;
    header.payload_crc32 = app_storage_crc32(payload, payload_length);
    header.committed = APP_STORAGE_RECORD_UNCOMMITTED;
    header.reserved = 0xFFFFFFFFUL;

    /* 擦除→未提交头→Payload→读回CRC→提交标志。 */
    status = app_storage_erase_range(address, APP_STORAGE_TEST_SLOT_SIZE);
    if(APP_STORAGE_OK == status) {
        status = (BSP_DATA_FLASH_OK == bsp_data_flash_program(
                      address, (const uint8_t *)&header, sizeof(header))) ?
                 APP_STORAGE_OK : APP_STORAGE_ERROR_WRITE;
    }
    if(APP_STORAGE_OK == status) {
        status = (BSP_DATA_FLASH_OK == bsp_data_flash_program(
                      address + sizeof(header), (const uint8_t *)payload,
                      payload_length)) ? APP_STORAGE_OK : APP_STORAGE_ERROR_WRITE;
    }
    if(APP_STORAGE_OK == status) {
        status = app_storage_verify_crc(address + sizeof(header),
                                        payload_length,
                                        header.payload_crc32);
    }
    if(APP_STORAGE_OK == status) {
        status = app_storage_commit_record(address);
    }
    app_storage_unlock();
    return status;
}

app_storage_status_t app_storage_test_record_read(uint32_t sequence,
                                                  void *payload,
                                                  uint32_t payload_capacity,
                                                  uint32_t *payload_length,
                                                  app_storage_record_info_t *info)
{
    app_storage_record_header_t header;
    app_storage_status_t status;
    uint32_t slot_count = APP_STORAGE_TEST_SIZE / APP_STORAGE_TEST_SLOT_SIZE;
    uint32_t address;

    if((NULL == payload) || (NULL == payload_length)) {
        return APP_STORAGE_ERROR_ARGUMENT;
    }
    if(0U == s_storage_ready) {
        return APP_STORAGE_ERROR_NOT_READY;
    }
    status = app_storage_lock();
    if(APP_STORAGE_OK != status) {
        return status;
    }

    /* 必须使用保存时相同的sequence才能通过记录头校验。 */
    address = APP_STORAGE_TEST_BASE +
              ((sequence % slot_count) * APP_STORAGE_TEST_SLOT_SIZE);
    status = app_storage_read_header(address,
                                     APP_STORAGE_RECORD_TEST_RESULT,
                                     sequence,
                                     APP_STORAGE_TEST_SLOT_SIZE,
                                     &header);
    if((APP_STORAGE_OK == status) && (header.payload_length > payload_capacity)) {
        status = APP_STORAGE_ERROR_RANGE;
    }
    if(APP_STORAGE_OK == status) {
        status = (BSP_DATA_FLASH_OK == bsp_data_flash_read(
                      address + sizeof(header), (uint8_t *)payload,
                      header.payload_length)) ? APP_STORAGE_OK : APP_STORAGE_ERROR_READ;
    }
    if(APP_STORAGE_OK == status) {
        status = (app_storage_crc32(payload, header.payload_length) ==
                  header.payload_crc32) ? APP_STORAGE_OK : APP_STORAGE_ERROR_CRC;
    }
    if(APP_STORAGE_OK == status) {
        *payload_length = header.payload_length;
        if(NULL != info) {
            info->sequence = header.sequence;
            info->payload_length = header.payload_length;
            info->payload_crc32 = header.payload_crc32;
            info->version = header.version;
            info->record_type = header.record_type;
        }
    }
    app_storage_unlock();
    return status;
}

app_storage_status_t app_storage_fault_waveform_save(uint32_t sequence,
                                                     uint32_t fault_code,
                                                     uint32_t trigger_tick_ms,
                                                     uint32_t requested_samples,
                                                     app_storage_fault_info_t *saved_info)
{
    app_adc_buffer_snapshot_t snapshot;
    app_storage_fault_info_t fault_info;
    app_storage_record_header_t header;
    app_storage_status_t status;
    uint32_t max_samples;
    uint32_t slot_count = APP_STORAGE_FAULT_SIZE / APP_STORAGE_FAULT_SLOT_SIZE;
    uint32_t address;
    uint32_t data_address;
    uint32_t offset;
    uint32_t chunk;
    uint32_t crc;

    if(0U == s_storage_ready) {
        return APP_STORAGE_ERROR_NOT_READY;
    }
    /* 根据64KB槽、记录头和故障元数据尺寸动态计算最大帧数。 */
    max_samples = (APP_STORAGE_FAULT_SLOT_SIZE - sizeof(header) - sizeof(fault_info)) /
                  sizeof(app_adc_buffer_sample_t);
    if((0U == requested_samples) || (requested_samples > max_samples)) {
        requested_samples = max_samples;
    }
    if(APP_ADC_BUFFER_OK != app_adc_buffer_snapshot_recent(requested_samples,
                                                           &snapshot)) {
        return APP_STORAGE_ERROR_BUFFER;
    }
    if(0U == snapshot.sample_count) {
        return APP_STORAGE_ERROR_BUFFER;
    }

    status = app_storage_lock();
    if(APP_STORAGE_OK != status) {
        return status;
    }
    fault_info.fault_code = fault_code;
    fault_info.trigger_tick_ms = trigger_tick_ms;
    fault_info.sample_count = snapshot.sample_count;
    fault_info.adc_conversion_rate_sps_x1000 = bsp_ads1278_sample_rate_sps_x1000();
    fault_info.stored_frame_period_ms = APP_ADC_BUFFER_CAPTURE_PERIOD_MS;

    /* 先从SDRAM快照计算完整Payload CRC，再执行任何Flash擦除。 */
    crc = app_storage_crc32_update(APP_STORAGE_CRC32_INITIAL,
                                   (const uint8_t *)&fault_info,
                                   sizeof(fault_info));
    for(offset = 0U; offset < snapshot.sample_count; offset += chunk) {
        chunk = snapshot.sample_count - offset;
        if(chunk > APP_STORAGE_WAVE_CHUNK_SAMPLES) {
            chunk = APP_STORAGE_WAVE_CHUNK_SAMPLES;
        }
        if(APP_ADC_BUFFER_OK != app_adc_buffer_snapshot_read(&snapshot,
                                                             offset,
                                                             s_wave_buffer,
                                                             chunk)) {
            app_storage_unlock();
            return APP_STORAGE_ERROR_BUFFER;
        }
        crc = app_storage_crc32_update(crc,
                                       (const uint8_t *)s_wave_buffer,
                                       chunk * sizeof(app_adc_buffer_sample_t));
    }
    crc ^= APP_STORAGE_CRC32_INITIAL;

    /* 故障记录同样按sequence循环覆盖固定64KB槽。 */
    address = APP_STORAGE_FAULT_BASE +
              ((sequence % slot_count) * APP_STORAGE_FAULT_SLOT_SIZE);
    header.magic = APP_STORAGE_RECORD_MAGIC;
    header.version = APP_STORAGE_RECORD_VERSION;
    header.record_type = APP_STORAGE_RECORD_FAULT_WAVEFORM;
    header.sequence = sequence;
    header.payload_length = sizeof(fault_info) +
                            snapshot.sample_count * sizeof(app_adc_buffer_sample_t);
    header.payload_crc32 = crc;
    header.committed = APP_STORAGE_RECORD_UNCOMMITTED;
    header.reserved = 0xFFFFFFFFUL;

    status = app_storage_erase_range(address, APP_STORAGE_FAULT_SLOT_SIZE);
    if(APP_STORAGE_OK == status) {
        status = (BSP_DATA_FLASH_OK == bsp_data_flash_program(
                      address, (const uint8_t *)&header, sizeof(header))) ?
                 APP_STORAGE_OK : APP_STORAGE_ERROR_WRITE;
    }
    data_address = address + sizeof(header);
    if(APP_STORAGE_OK == status) {
        status = (BSP_DATA_FLASH_OK == bsp_data_flash_program(
                      data_address, (const uint8_t *)&fault_info,
                      sizeof(fault_info))) ? APP_STORAGE_OK : APP_STORAGE_ERROR_WRITE;
        data_address += sizeof(fault_info);
    }
    for(offset = 0U;
        (APP_STORAGE_OK == status) && (offset < snapshot.sample_count);
        offset += chunk) {
        chunk = snapshot.sample_count - offset;
        if(chunk > APP_STORAGE_WAVE_CHUNK_SAMPLES) {
            chunk = APP_STORAGE_WAVE_CHUNK_SAMPLES;
        }
        if(APP_ADC_BUFFER_OK != app_adc_buffer_snapshot_read(&snapshot,
                                                             offset,
                                                             s_wave_buffer,
                                                             chunk)) {
            status = APP_STORAGE_ERROR_BUFFER;
            break;
        }
        status = (BSP_DATA_FLASH_OK == bsp_data_flash_program(
                      data_address, (const uint8_t *)s_wave_buffer,
                      chunk * sizeof(app_adc_buffer_sample_t))) ?
                 APP_STORAGE_OK : APP_STORAGE_ERROR_WRITE;
        data_address += chunk * sizeof(app_adc_buffer_sample_t);
    }
    if(APP_STORAGE_OK == status) {
        status = app_storage_verify_crc(address + sizeof(header),
                                        header.payload_length,
                                        header.payload_crc32);
    }
    if(APP_STORAGE_OK == status) {
        status = app_storage_commit_record(address);
    }
    if((APP_STORAGE_OK == status) && (NULL != saved_info)) {
        *saved_info = fault_info;
    }
    app_storage_unlock();
    return status;
}

app_storage_status_t app_storage_amc_calibration_save(
    const bsp_amc131m02_calibration_segment_t *segments,
    uint32_t count)
{
    app_storage_amc_calibration_t record;
    app_storage_status_t status;
    uint32_t committed_magic = APP_STORAGE_AMC_CALIBRATION_MAGIC;

    if((NULL == segments) ||
       (BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT != count)) {
        return APP_STORAGE_ERROR_ARGUMENT;
    }
    if(0U == s_storage_ready) {
        return APP_STORAGE_ERROR_NOT_READY;
    }
    status = app_storage_lock();
    if(APP_STORAGE_OK != status) {
        return status;
    }

    memset(&record, 0xFF, sizeof(record));
    record.version = APP_STORAGE_AMC_CALIBRATION_VERSION;
    record.segment_count = (uint16_t)count;
    memcpy(record.segments, segments, sizeof(record.segments));
    record.payload_crc32 = app_storage_crc32(record.segments,
                                             sizeof(record.segments));

    status = app_storage_erase_range(APP_STORAGE_AMC_CALIBRATION_ADDRESS,
                                     APP_STORAGE_AMC_CALIBRATION_SIZE);
    if(APP_STORAGE_OK == status) {
        /* magic最后提交；掉电时记录仍保持未提交状态。 */
        status = (BSP_DATA_FLASH_OK == bsp_data_flash_program(
            APP_STORAGE_AMC_CALIBRATION_ADDRESS + sizeof(record.magic),
            ((const uint8_t *)&record) + sizeof(record.magic),
            sizeof(record) - sizeof(record.magic))) ?
            APP_STORAGE_OK : APP_STORAGE_ERROR_WRITE;
    }
    if(APP_STORAGE_OK == status) {
        status = app_storage_verify_crc(
            APP_STORAGE_AMC_CALIBRATION_ADDRESS +
                (uint32_t)offsetof(app_storage_amc_calibration_t, segments),
            sizeof(record.segments), record.payload_crc32);
    }
    if(APP_STORAGE_OK == status) {
        status = (BSP_DATA_FLASH_OK == bsp_data_flash_program(
            APP_STORAGE_AMC_CALIBRATION_ADDRESS,
            (const uint8_t *)&committed_magic,
            sizeof(committed_magic))) ? APP_STORAGE_OK : APP_STORAGE_ERROR_WRITE;
    }
    app_storage_unlock();
    return status;
}

app_storage_status_t app_storage_amc_calibration_load(
    bsp_amc131m02_calibration_segment_t *segments,
    uint32_t capacity,
    uint32_t *count)
{
    app_storage_amc_calibration_t record;
    app_storage_status_t status;

    if((NULL == segments) || (NULL == count) ||
       (capacity < BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT)) {
        return APP_STORAGE_ERROR_ARGUMENT;
    }
    /* 即使启动擦写自检失败，已存在的只读校准记录仍可安全加载。 */
    if((0U == bsp_data_flash_ready()) || (NULL == s_storage_mutex)) {
        return APP_STORAGE_ERROR_NOT_READY;
    }
    status = app_storage_lock();
    if(APP_STORAGE_OK != status) {
        return status;
    }
    status = (BSP_DATA_FLASH_OK == bsp_data_flash_read(
        APP_STORAGE_AMC_CALIBRATION_ADDRESS,
        (uint8_t *)&record,
        sizeof(record))) ? APP_STORAGE_OK : APP_STORAGE_ERROR_READ;
    if((APP_STORAGE_OK == status) &&
       ((record.magic != APP_STORAGE_AMC_CALIBRATION_MAGIC) ||
        (record.version != APP_STORAGE_AMC_CALIBRATION_VERSION) ||
        (record.segment_count != BSP_AMC131M02_CALIBRATION_SEGMENT_COUNT))) {
        status = APP_STORAGE_ERROR_FORMAT;
    }
    if((APP_STORAGE_OK == status) &&
       (app_storage_crc32(record.segments, sizeof(record.segments)) !=
        record.payload_crc32)) {
        status = APP_STORAGE_ERROR_CRC;
    }
    if(APP_STORAGE_OK == status) {
        memcpy(segments, record.segments, sizeof(record.segments));
        *count = record.segment_count;
    }
    app_storage_unlock();
    return status;
}

app_storage_status_t app_storage_waveform_calibration_save(
    const app_waveform_calib_store_t *record)
{
    app_storage_status_t status;
    uint32_t committed_magic = APP_WAVEFORM_CALIB_MAGIC;

    if(NULL == record) {
        return APP_STORAGE_ERROR_ARGUMENT;
    }
    if(0U == s_storage_ready) {
        return APP_STORAGE_ERROR_NOT_READY;
    }
    status = app_storage_lock();
    if(APP_STORAGE_OK != status) {
        return status;
    }

    status = app_storage_erase_range(APP_STORAGE_WAVEFORM_CALIB_ADDRESS,
                                     APP_STORAGE_WAVEFORM_CALIB_SIZE);
    if(APP_STORAGE_OK == status) {
        /* magic最后提交；掉电时记录仍保持未提交状态。 */
        status = (BSP_DATA_FLASH_OK == bsp_data_flash_program(
            APP_STORAGE_WAVEFORM_CALIB_ADDRESS + sizeof(record->magic),
            ((const uint8_t *)record) + sizeof(record->magic),
            sizeof(*record) - sizeof(record->magic))) ?
            APP_STORAGE_OK : APP_STORAGE_ERROR_WRITE;
    }
    if(APP_STORAGE_OK == status) {
        status = app_storage_verify_crc(
            APP_STORAGE_WAVEFORM_CALIB_ADDRESS +
                (uint32_t)offsetof(app_waveform_calib_store_t, channels),
            sizeof(record->channels), record->payload_crc32);
    }
    if(APP_STORAGE_OK == status) {
        status = (BSP_DATA_FLASH_OK == bsp_data_flash_program(
            APP_STORAGE_WAVEFORM_CALIB_ADDRESS,
            (const uint8_t *)&committed_magic,
            sizeof(committed_magic))) ? APP_STORAGE_OK : APP_STORAGE_ERROR_WRITE;
    }
    app_storage_unlock();
    return status;
}

app_storage_status_t app_storage_waveform_calibration_load(
    app_waveform_calib_store_t *record)
{
    app_storage_status_t status;

    if(NULL == record) {
        return APP_STORAGE_ERROR_ARGUMENT;
    }
    /* 即使启动擦写自检失败，已存在的只读校准记录仍可安全加载。 */
    if((0U == bsp_data_flash_ready()) || (NULL == s_storage_mutex)) {
        return APP_STORAGE_ERROR_NOT_READY;
    }
    status = app_storage_lock();
    if(APP_STORAGE_OK != status) {
        return status;
    }
    status = (BSP_DATA_FLASH_OK == bsp_data_flash_read(
        APP_STORAGE_WAVEFORM_CALIB_ADDRESS,
        (uint8_t *)record,
        sizeof(*record))) ? APP_STORAGE_OK : APP_STORAGE_ERROR_READ;
    if((APP_STORAGE_OK == status) &&
       ((record->magic != APP_WAVEFORM_CALIB_MAGIC) ||
        (record->version != APP_WAVEFORM_CALIB_FORMAT_VERSION) ||
        (record->channel_count != APP_WAVEFORM_CALIB_CHANNEL_COUNT))) {
        status = APP_STORAGE_ERROR_FORMAT;
    }
    if((APP_STORAGE_OK == status) &&
       (app_storage_crc32(record->channels, sizeof(record->channels)) !=
        record->payload_crc32)) {
        status = APP_STORAGE_ERROR_CRC;
    }
    app_storage_unlock();
    return status;
}

/* 双副本各占独立扇区，最后写入提交标记，避免断电覆盖原配置。 */
typedef struct {
    uint32_t magic;
    app_storage_network_t config;
    uint32_t crc;
    uint32_t committed;
} app_storage_network_record_t;

#define APP_STORAGE_NETWORK_MAGIC 0x4E434631UL /* NCF1：存储格式版本 1 */

static uint8_t app_storage_network_read(uint32_t addr, app_storage_network_record_t *record)
{
    return BSP_DATA_FLASH_OK == bsp_data_flash_read(addr, (uint8_t *)record, sizeof(*record))
        && record->magic == APP_STORAGE_NETWORK_MAGIC
        && record->committed == APP_STORAGE_RECORD_COMMITTED
        && record->crc == app_storage_crc32(&record->config, sizeof(record->config));
}

static uint32_t app_storage_network_latest(app_storage_network_record_t *record)
{
    app_storage_network_record_t a, b;
    const uint8_t has_a = app_storage_network_read(APP_STORAGE_NETWORK_A_ADDRESS, &a);
    const uint8_t has_b = app_storage_network_read(APP_STORAGE_NETWORK_B_ADDRESS, &b);
    if(has_a && (!has_b || a.config.revision >= b.config.revision)) {
        *record = a;
        return APP_STORAGE_NETWORK_A_ADDRESS;
    }
    if(has_b) {
        *record = b;
        return APP_STORAGE_NETWORK_B_ADDRESS;
    }
    return 0U;
}

app_storage_status_t app_storage_network_load(app_storage_network_t *config)
{
    app_storage_network_record_t record;
    app_storage_status_t status;
    if(config == NULL) return APP_STORAGE_ERROR_ARGUMENT;
    if(!bsp_data_flash_ready()) return APP_STORAGE_ERROR_NOT_READY;
    status = app_storage_lock();
    if(status != APP_STORAGE_OK) return status;
    if(app_storage_network_latest(&record) != 0U) {
        *config = record.config;
    } else {
        status = APP_STORAGE_ERROR_FORMAT;
    }
    app_storage_unlock();
    return status;
}

app_storage_status_t app_storage_network_save(const app_storage_network_t *config)
{
    app_storage_network_record_t previous, record, verify;
    uint32_t active, address;
    app_storage_status_t status;
    const uint32_t committed = APP_STORAGE_RECORD_COMMITTED;
    if(config == NULL) return APP_STORAGE_ERROR_ARGUMENT;
    if(!bsp_data_flash_ready()) return APP_STORAGE_ERROR_NOT_READY;
    if(s_boot_self_test_status != APP_STORAGE_OK) {
        /* 自检时 USB 可能尚未枚举，等客户端请求写入时补报底层错误。 */
        if(s_boot_self_test_status == APP_STORAGE_ERROR_ERASE) {
            app_storage_log_erase_failure(s_boot_erase_address, s_boot_erase_error);
        }
        return s_boot_self_test_status;
    }
    status = app_storage_lock();
    if(status != APP_STORAGE_OK) return status;
    active = app_storage_network_latest(&previous);
    address = active == APP_STORAGE_NETWORK_A_ADDRESS
        ? APP_STORAGE_NETWORK_B_ADDRESS : APP_STORAGE_NETWORK_A_ADDRESS;
    memset(&record, 0, sizeof(record));
    record.magic = APP_STORAGE_NETWORK_MAGIC;
    record.config = *config;
    record.crc = app_storage_crc32(&record.config, sizeof(record.config));
    record.committed = APP_STORAGE_RECORD_UNCOMMITTED;
    if(active != 0U && config->revision <= previous.config.revision) {
        status = APP_STORAGE_ERROR_FORMAT;
    } else if(APP_STORAGE_OK != app_storage_erase_range(address, BSP_DATA_FLASH_SECTOR_SIZE)) {
        status = APP_STORAGE_ERROR_ERASE;
    } else if(BSP_DATA_FLASH_OK != bsp_data_flash_program(address, (const uint8_t *)&record, sizeof(record))) {
        status = APP_STORAGE_ERROR_WRITE;
    } else if(BSP_DATA_FLASH_OK != bsp_data_flash_read(address, (uint8_t *)&verify, sizeof(verify))) {
        status = APP_STORAGE_ERROR_READ;
    } else if(memcmp(&record, &verify, sizeof(record)) != 0) {
        status = APP_STORAGE_ERROR_CRC;
    } else if(BSP_DATA_FLASH_OK != bsp_data_flash_program(address + offsetof(app_storage_network_record_t, committed),
                                                       (const uint8_t *)&committed, sizeof(committed))) {
        status = APP_STORAGE_ERROR_WRITE;
    } else if(!app_storage_network_read(address, &verify)) {
        status = APP_STORAGE_ERROR_FORMAT;
    }
    app_storage_unlock();
    return status;
}
