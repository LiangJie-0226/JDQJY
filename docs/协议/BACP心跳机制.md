# BACP 心跳机制

## 1. 目的

心跳用于确认“嵌入式 TCP 客户端、网络链路和 Qt 服务端协议处理”均处于可用状态。TCP 建立连接后，仅靠 socket 状态不能及时发现网线拔出、上位机异常退出或半开连接，因此增加应用层 BACP 心跳。

## 2. 通信方向

1. 嵌入式客户端主动发送心跳请求。
2. Qt 服务端收到合法请求后立即发送心跳应答。
3. 嵌入式在规定时间内没有收到应答时主动关闭 socket。
4. `app_net` 原有自动重连机制随后每 2 秒重新连接 Qt 服务端。

## 3. BACP 帧定义

心跳沿用 `EsJDQJY/app/inc/bus_protocol.h` 定义的 BACP V1 帧，不增加私有文本报文。

| 字段 | 心跳请求 | 心跳应答 |
|---|---:|---:|
| magic | `0xBA` | `0xBA` |
| version | `0x01` | `0x01` |
| cmd | `0x10` | `0x11` |
| protocol_type | `0x00` | 与请求一致 |
| work_mode | `0x00` | 与请求一致 |
| channel_id | `0xFF` | 与请求一致 |
| flags | `ACK_REQ(bit0)` | `IS_ACK(bit1)` |
| seq_no | 每次递增 | 与请求一致 |
| param[0] | 板卡 ID（1 基，1..8） | 与请求一致 |
| param[1..7] | 当前为 0（保留） | 与请求一致 |
| payload_len | `0` | 与请求一致 |
| CRC16 | 对帧头计算 | 重新计算 |

空负载心跳帧固定为 20 字节。所有多字节字段及 CRC 的字节序继续使用当前 BACP 实现规定的小端序。

### 3.1 多设备槽位路由（param[0] = 板卡 ID）

单台 Qt 上位机通过**单一 TCP 服务端端口**接收最多 8 个嵌入式客户端（每块 GD32H7 物理板一个客户端）连接。为区分各设备，约定：

- 嵌入式心跳请求帧 `param[0]` 携带**板卡 ID**，取值 `1..8`（1 基），由每片固件的 `APP_NET_BOARD_ID` 配置（建议按硬件拨码/编译配置分别设定，禁止 8 片固件使用同一 ID）。
- Qt 端 `BacpHeartbeatCodec::parseSlot()` 读取 `param[0]`，转换为 0 基槽位 `slot = boardId - 1`（范围 0..7），作为该设备的路由键。
- `DeviceConnectionService` 按 `slot` 把连接状态、原始业务数据路由到对应工位卡片（`#1..#8` 对应 slot 0..7）。
- 该字段为**协议双端同步字段**：Qt 端解析与嵌入式端填充必须一致，改动需两端同步并更新本文档。

### 3.2 按槽位落库（slot 写入结果表）

为避免 8 个工位的测试数据相互混淆，结果库以 0 基 `slot` 作为工位区分键：

- `sub_task`（每只继电器一次执行）增加 `slot INTEGER DEFAULT -1` 列，记录该子任务归属的槽位。
  - 由 `TaskExecuteView::onTestStarted(int slot)` 在启动执行时写入：关联批次号（`lotNumber`，作为 `calib_task_id` 关联键）、`test_case_id`、`relay_sn`（样品编号）、`cycle_count`（`rounds`）与开始时间。
  - 由 `TaskExecuteView::onTestFinished(int slot, bool)` 在结束时调用 `SubTaskRepo::markFinished()` 写入 `result`/`pass_count`/`fail_count`/`fail_items` 与完成时间。
- `measure_record`（每条测量值）增加 `slot INTEGER DEFAULT -1` 列，记录该测量值归属的槽位。
  - 由 `TaskExecuteView::onMeasurement(int slot, int channel, int itemType, double value, const QString &unit)` 写入：绑定当前槽位 `m_slotSubTaskId[slot]` 对应的 `sub_task_id`，并落库 `value`/`unit`/`item_name`/`cycle_no`。
- 旧库通过 `Schema.cpp` 的 `ALTER TABLE ... ADD COLUMN slot` 幂等迁移；新库由 `db/schema.sql` 建表自带 `[idx]_slot` 索引。
- `slot == -1` 表示未绑定位（兼容早期单设备无槽位数据的记录）。

## 4. 时间参数

| 参数 | 默认值 | 说明 |
|---|---:|---|
| 心跳周期 | 2000 ms | 嵌入式已连接时每 2 秒发送一次 |
| 应答超时 | 6000 ms | 连续 6 秒未收到有效应答则认为连接失效 |
| TCP 重连周期 | 2000 ms | 断开后沿用 `app_net` 自动重连周期 |

心跳周期和超时由 `app_net.h` 统一配置。应答超时必须大于心跳周期。

## 5. 分层职责

- Qt `TcpLink`：单一 TCP 服务端、多客户端模式，只负责原始字节收发，不解析协议，保留所有嵌入式客户端 socket。
- Qt `BacpHeartbeatCodec`：负责心跳帧的粘包、拆包、CRC 校验、应答组包，并从心跳帧解析板卡 ID（`parseSlot`）。
- Qt `DeviceConnectionService`：管理多路客户端会话，把收到的原始字节交给各路独立的心跳编解码器，按解析出的 `slot` 把连接状态与业务数据路由到对应工位卡片，并发送生成的应答。
- Embedded `app_net`：负责定时发送心跳（含 `param[0]=APP_NET_BOARD_ID`）、识别应答、超时断开及自动重连。
- Embedded `bus_protocol`：负责统一 BACP 封包、流式解析和 CRC16。
- Qt `TaskExecuteView`：按 `slot` 维护 8 张工位卡片，并在 `onTestStarted(slot)` / `onMeasurement(slot,...)` / `onTestFinished(slot,...)` 中把 `slot` 写入 `sub_task` / `measure_record`（经 `SubTaskRepo` / `MeasureRecordRepo`），实现多工位数据落库隔离。

## 6. 异常处理

- CRC、版本或长度非法：丢弃该帧，不刷新在线时间。
- 序号不匹配：不视为当前心跳应答。
- Qt 未连接客户端：不启动心跳发送。
- 心跳超时：嵌入式关闭当前 socket，由自动重连状态机恢复连接。
- 心跳与业务帧粘连：流式解析器逐帧处理，不依赖一次 TCP 接收对应一帧。
