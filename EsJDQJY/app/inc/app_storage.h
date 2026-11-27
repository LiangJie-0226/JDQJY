#ifndef APP_STORAGE_H
#define APP_STORAGE_H

/*
 * 模块功能：在bsp_data_flash之上提供统一的应用存储服务，集中处理分区、
 * FreeRTOS互斥、扇区擦除、分页写入、CRC32读回校验和掉电提交标志。
 * 业务模块不得绕过本模块并发擦写Data Flash。
 */

#include "app_adc_buffer.h"
#include "app_waveform_calib.h"
#include "bsp_amc131m02.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ======================== Data Flash分区配置 ========================
 * 0x00000000~0x0000FFFF：元数据/未来分区表，64KB；
 * 0x00010000~0x0040FFFF：测试记录，4MB，单槽4KB；
 * 0x00410000~0x01C0FFFF：故障波形，24MB，单槽64KB；
 * 0x01C10000~0x01FFEFFF：日志、校准历史和后续扩展；
 * 0x01FFF000~0x01FFFFFF：启动自检专用4KB扇区。
 */
#define APP_STORAGE_METADATA_BASE               0x00000000UL
#define APP_STORAGE_METADATA_SIZE               0x00010000UL
#define APP_STORAGE_AMC_CALIBRATION_ADDRESS     0x00000000UL
#define APP_STORAGE_AMC_CALIBRATION_SIZE        0x00001000UL
/* 16路ADS1278波形通道分段校准表，占用元数据分区第2个4KB扇区。 */
#define APP_STORAGE_WAVEFORM_CALIB_ADDRESS      0x00001000UL
#define APP_STORAGE_WAVEFORM_CALIB_SIZE         0x00001000UL
#define APP_STORAGE_NETWORK_A_ADDRESS           0x00002000UL
#define APP_STORAGE_NETWORK_B_ADDRESS           0x00003000UL
#define APP_STORAGE_TEST_BASE                   0x00010000UL
#define APP_STORAGE_TEST_SIZE                   0x00400000UL
#define APP_STORAGE_TEST_SLOT_SIZE              0x00001000UL
#define APP_STORAGE_FAULT_BASE                  0x00410000UL
#define APP_STORAGE_FAULT_SIZE                  0x01800000UL
#define APP_STORAGE_FAULT_SLOT_SIZE             0x00010000UL
#define APP_STORAGE_SELF_TEST_ADDRESS           0x01FFF000UL
#define APP_STORAGE_SELF_TEST_SIZE              0x00001000UL
#define APP_STORAGE_BOOT_SELF_TEST_ENABLE       1U

/* 阻塞访问和分块搬运参数。 */
#define APP_STORAGE_MUTEX_TIMEOUT_MS            10000U
#define APP_STORAGE_IO_CHUNK_BYTES              256U
#define APP_STORAGE_WAVE_CHUNK_SAMPLES          8U

/* 编译期检查：禁止分区重叠或越过W25Q256JV的32MB边界。 */
#if ((APP_STORAGE_TEST_BASE + APP_STORAGE_TEST_SIZE) > APP_STORAGE_FAULT_BASE)
#error "Data Flash test partition overlaps fault partition"
#endif
#if ((APP_STORAGE_WAVEFORM_CALIB_ADDRESS + APP_STORAGE_WAVEFORM_CALIB_SIZE) > APP_STORAGE_NETWORK_A_ADDRESS) \
 || ((APP_STORAGE_NETWORK_A_ADDRESS + 0x1000UL) > APP_STORAGE_NETWORK_B_ADDRESS) \
 || ((APP_STORAGE_NETWORK_B_ADDRESS + 0x1000UL) > (APP_STORAGE_METADATA_BASE + APP_STORAGE_METADATA_SIZE))
#error "Data Flash network configuration overlaps another partition"
#endif
#if ((APP_STORAGE_FAULT_BASE + APP_STORAGE_FAULT_SIZE) > APP_STORAGE_SELF_TEST_ADDRESS)
#error "Data Flash fault partition overlaps self-test sector"
#endif
#if ((APP_STORAGE_SELF_TEST_ADDRESS + APP_STORAGE_SELF_TEST_SIZE) > 0x02000000UL)
#error "Data Flash partition exceeds W25Q256JV capacity"
#endif

/* 应用存储接口状态码。 */
typedef enum {
    APP_STORAGE_OK = 0,                    /* 操作成功。 */
    APP_STORAGE_ERROR_ARGUMENT = -1,       /* 参数为空或长度为0。 */
    APP_STORAGE_ERROR_NOT_READY = -2,      /* Data Flash或管理层未初始化。 */
    APP_STORAGE_ERROR_MUTEX = -3,          /* 互斥锁创建或获取失败。 */
    APP_STORAGE_ERROR_RANGE = -4,          /* Payload超出固定槽容量。 */
    APP_STORAGE_ERROR_ERASE = -5,          /* 4KB扇区擦除失败。 */
    APP_STORAGE_ERROR_WRITE = -6,          /* Flash分页编程失败。 */
    APP_STORAGE_ERROR_READ = -7,           /* Flash读回失败。 */
    APP_STORAGE_ERROR_CRC = -8,            /* Payload读回CRC32不一致。 */
    APP_STORAGE_ERROR_FORMAT = -9,         /* 记录头、序号或提交标志无效。 */
    APP_STORAGE_ERROR_BUFFER = -10         /* SDRAM环形缓冲或快照不可用。 */
} app_storage_status_t;

typedef enum {
    APP_STORAGE_RECORD_TEST_RESULT = 1,    /* 普通继电器测试结果。 */
    APP_STORAGE_RECORD_FAULT_WAVEFORM = 2  /* 故障前ADS1278波形。 */
} app_storage_record_type_t;

typedef struct {
    uint32_t sequence;                     /* 调用者提供的单调记录序号。 */
    uint32_t payload_length;               /* 有效负载长度，单位字节。 */
    uint32_t payload_crc32;                /* 负载IEEE CRC32。 */
    uint16_t version;                      /* 当前磁盘记录格式版本。 */
    uint16_t record_type;                  /* app_storage_record_type_t。 */
} app_storage_record_info_t;

typedef struct {
    uint32_t fault_code;                   /* 业务层故障编码。 */
    uint32_t trigger_tick_ms;              /* 故障触发系统时间，单位ms。 */
    uint32_t sample_count;                 /* 实际保存的SDRAM帧数。 */
    uint32_t adc_conversion_rate_sps_x1000; /* ADS1278内部转换数据率。 */
    uint32_t stored_frame_period_ms;        /* 当前SDRAM实际保存帧周期。 */
} app_storage_fault_info_t;

/* 初始化SDRAM环形缓冲、互斥锁并按配置执行保留扇区自检。 */
app_storage_status_t app_storage_init(void);
/* 返回1表示Data Flash、自检和管理层均正常。 */
uint8_t app_storage_ready(void);
/* 返回启动阶段自检状态，用于USB诊断。 */
app_storage_status_t app_storage_boot_self_test_status(void);
/* 手动重新执行专用扇区自检；不得在中断中调用。 */
app_storage_status_t app_storage_self_test(void);
/* 计算标准IEEE CRC32；空数据长度为0时结果为0。 */
uint32_t app_storage_crc32(const void *data, uint32_t length);

/** @brief 网络配置的持久化字段，IPv4 数组按网络字节顺序排列。 */
typedef struct {
    uint32_t revision;
    uint8_t mac[6];
    uint8_t ip[4];
    uint8_t mask[4];
    uint8_t gateway[4];
    uint8_t board_id;
    uint8_t reserved;
} app_storage_network_t;

/** @brief 读取最近提交的网络配置。 */
app_storage_status_t app_storage_network_load(app_storage_network_t *config);
/** @brief 将配置写入备用扇区并回读确认。 */
app_storage_status_t app_storage_network_save(const app_storage_network_t *config);

/* 测试记录：每个sequence映射到一个4KB槽，保存前自动擦除该槽。 */
app_storage_status_t app_storage_test_record_save(uint32_t sequence,
                                                  const void *payload,
                                                  uint32_t payload_length);
app_storage_status_t app_storage_test_record_read(uint32_t sequence,
                                                  void *payload,
                                                  uint32_t payload_capacity,
                                                  uint32_t *payload_length,
                                                  app_storage_record_info_t *info);

/* 把SDRAM环形缓冲中最近的ADS1278帧保存为一条Data Flash故障波形。 */
app_storage_status_t app_storage_fault_waveform_save(uint32_t sequence,
                                                     uint32_t fault_code,
                                                     uint32_t trigger_tick_ms,
                                                     uint32_t requested_samples,
                                                     app_storage_fault_info_t *saved_info);

/* AMC131M02校准参数固定保存在元数据区首个4KB扇区，并带版本与CRC。 */
app_storage_status_t app_storage_amc_calibration_save(
    const bsp_amc131m02_calibration_segment_t *segments,
    uint32_t count);
app_storage_status_t app_storage_amc_calibration_load(
    bsp_amc131m02_calibration_segment_t *segments,
    uint32_t capacity,
    uint32_t *count);

/*
 * 16路ADS1278波形分段校准整表固化：擦除元数据区第2个4KB扇区后整体写入，
 * magic最后提交；装载时校验magic/版本/通道数/CRC。
 */
app_storage_status_t app_storage_waveform_calibration_save(
    const app_waveform_calib_store_t *record);
app_storage_status_t app_storage_waveform_calibration_load(
    app_waveform_calib_store_t *record);

#ifdef __cplusplus
}
#endif

#endif /* APP_STORAGE_H */
