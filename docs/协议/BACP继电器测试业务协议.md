# BACP继电器测试业务协议

版本：1.0
状态：阶段性实现（已接入`SET_TEST_CONFIG`、三模式`START_TEST/START_TEST_ACK`及`METRIC_RESULT`闭环；计划下发待后续实现）
公共定义：当前阶段不生成公共业务头；待业务协议评审通过后再确定归属目录

## 1. 适用范围

本文定义Qt实验工作台与GD32H7嵌入式之间的继电器测试业务负载。BACP基础帧头、分片标志和帧尾CRC16仍以`EsJDQJY/app/inc/bus_protocol.h`为准。

- `protocol_type=NONE`、`work_mode=NONE`。
- 整机任务使用`channel_id=0xFF`。
- 多字节字段统一为小端序。
- 电压、电流、电阻、功率和时间均使用带单位的定点整数，禁止传输C/C++浮点内存。
- 本文表格中的长度是线路长度，禁止使用`sizeof(struct)`或直接复制结构体。
- `action`中文说明、XML属性名和指标中文名称不进入线路负载。

### 1.1 TCP传输角色

- Qt上位机固定作为TCP服务端，监听本机全部IPv4网卡的`6000`端口。
- GD32H7嵌入式固定作为TCP客户端，使用静态地址`192.168.111.30`，主动连接上位机`192.168.111.100:6000`。
- 上位机网卡应配置为`192.168.111.100/24`；基础联调阶段不要求默认网关。
- 同一时刻只允许一台嵌入式设备占用当前TCP连接；新连接到来时服务端关闭旧连接。
- TCP只负责可靠字节流传输，连接建立后才允许发送BACP帧；TCP连接成功本身不代表任务配置已经校验通过。
- 基础链路阶段禁止发送遗留`Frame`心跳和测试命令，只验证监听、连接、断线检测与自动重连。

## 2. 命令表

| 命令 | 方向 | 名称 | 用途 |
|---:|---|---|---|
| `0x20` | Qt→MCU | `SET_TEST_CONFIG` | 下发本次测试的执行参数，不下发判定阈值 |
| `0x21` | Qt→MCU | `VALIDATE_CONFIG` | 校验配置、计划和硬件能力 |
| `0x22` | Qt→MCU | `START_TEST` | 启动已校验任务 |
| `0x23` | Qt→MCU | `STOP_TEST` | 正常停止或紧急停止 |
| `0x24` | Qt→MCU | `GET_TEST_STATUS` | 查询当前任务状态 |
| `0x25` | Qt→MCU | `POWER_APPLIED` | 确认程控电源目标值、实测值及到位结果 |
| `0x26` | Qt→MCU | `SET_TEST_PLAN` | 下发由XML白名单工作流编译的执行计划 |
| `0x27` | Qt→MCU | `STEP_SEQUENCE_END` | 通知步进扫描序列结束（模式1 Qt主控；负载12字节：task_id/flags+保留/last_actual_mv；无ACK，最终确认由TEST_FINISHED承担） |
| `0x30` | MCU→Qt | `STATE_CHANGED` | 上报状态、步骤、轮次及进度 |
| `0x31` | MCU→Qt | `POWER_REQUEST` | 请求Qt设置程控电源（模式1已停用，链路保留兼容） |
| `0x32` | MCU→Qt | `SAMPLE_SNAPSHOT` | 上报降采样曲线数据；格式在波形阶段单独冻结 |
| `0x33` | MCU→Qt | `CONTACT_EVENT` | 上报触点边沿及持续时间 |
| `0x34` | MCU→Qt | `METRIC_RESULT` | 上报单项指标、单位、有效性及故障信息 |
| `0x35` | MCU→Qt | `FAULT_EVENT` | 上报保护或流程故障 |
| `0x36` | MCU→Qt | `TEST_FINISHED` | 上报最终结论和指标位图摘要 |

ACK继续使用BACP的`cmd | 0x80`规则。ACK只确认命令已接收或已校验，步骤进度和测试结论必须由异步事件上报。

`START_TEST(0x22)`的即时应答固定为`START_TEST_ACK(0xA2)`：

- `flags.IS_ACK=1`，拒绝时同时置`flags.IS_ERR=1`；
- `seq_no`、`param[0].test_mode`及8字节请求负载原样返回；
- `param[1]`为投递结果：`0`已接受、`1`重复任务（幂等成功）、`2`参数错误、
  `3`任务模块未就绪、`4`已有任务运行、`5`配置CRC不支持、`6`任务队列已满；
- Qt只有在收到结果`0/1`后才把卡片切换为“任务执行中”；发送失败、应答超时或
  结果`2~6`均保持非运行状态。

## 3. 配置快照

### 3.1 `SET_TEST_CONFIG(0x20)`

负载为`64字节头 + metric_count × 16字节扩展项 + 4字节CRC32`。当前版本固定`metric_count=0`，Qt的指标上下限只保存在任务快照和数据库中，不发送给MCU。固定头布局沿用《实验工作台界面与通信逻辑规划》第5.3.2节，公共常量为：

- `BACP_RELAY_TEST_CONFIG_VERSION=1`
- `BACP_RELAY_TEST_CONFIG_HEADER_SIZE=64`
- `BACP_RELAY_METRIC_RULE_SIZE=16`

末尾CRC采用CRC-32/ISO-HDLC，覆盖CRC字段之前的整个配置负载。MCU必须保存收到的`config_crc32`，后续校验和启动命令使用它绑定同一份不可变配置快照。

### 3.2 `SET_TEST_PLAN(0x26)`

Qt不得下发XML原文。只有`RelayTestProfileService`校验通过的动作、执行端和参数引用才能由`RelayTestPlanCodec`编译。

计划负载为`12字节头 + step_count × 16字节步骤 + 4字节CRC32`。

#### 计划头

| 偏移 | 字段 | 类型 | 说明 |
|---:|---|---|---|
| 0 | `task_id` | `uint32` | 与配置相同的任务号 |
| 4 | `plan_version` | `uint16` | 当前为1 |
| 6 | `step_count` | `uint8` | 1~32 |
| 7 | `safety_finalize_version` | `uint8` | 当前为1；对应固件内置安全收尾 |
| 8 | `cycle_first_order` | `uint8` | 循环首步骤号；无循环为0 |
| 9 | `cycle_last_order` | `uint8` | 循环末步骤号；无循环为0 |
| 10 | `cycle_count` | `uint16` | 非循环为1；老化来自配置的`cycle_count` |

#### 计划步骤

| 相对偏移 | 字段 | 类型 | 说明 |
|---:|---|---|---|
| 0 | `order` | `uint8` | 从1连续递增 |
| 1 | `action` | `uint8` | 固定动作枚举 |
| 2 | `owner` | `uint8` | 1 Qt、2 MCU、3 Qt+MCU |
| 3 | `flags` | `uint8` | bit0位于Cycle；bit1携带开关状态 |
| 4 | `state` | `int8` | K0/NMOS为0或1；其他动作固定为-1 |
| 5 | `reserved[3]` | `uint8[3]` | 固定0 |
| 8 | `argument0` | `int32` | 动作参数0 |
| 12 | `argument1` | `int32` | 动作参数1 |

动作参数定义如下：

| 动作 | 枚举 | `argument0` | `argument1` |
|---|---:|---|---|
| `SAFE_CHECK` | 1 | 0 | 0 |
| `SET_POWER` | 2 | 目标电压mV | 0 |
| `ARM_ACQUISITION` | 3 | 0 | 0 |
| `SET_K0` | 4 | state | 0 |
| `SET_NMOS` | 5 | state | 0 |
| `MEASURE_METRICS` | 6 | 0 | 0 |
| `LOOP_STEP_VOLTAGE` | 7 | 起始电压mV | 步长mV；最高值取配置头；先升压吸合、再保持NMOS闭合带电降压 |
| `CAPTURE_PICKUP_VOLTAGE` | 8 | 0 | 0 |
| `CAPTURE_RELEASE_VOLTAGE` | 9 | 0 | 0 |
| `CALCULATE_HOLD_VOLTAGE` | 10 | 公式枚举；2为释放前最后一个四组稳定吸合电压点 | 0 |
| `MEASURE_PICKUP` | 11 | 0 | 0 |
| `MEASURE_RELEASE` | 12 | 0 | 0 |
| `SAFE_FINISH` | 13 | 0 | 0 |

任何新增动作、参数或公式都必须先修改本文和公共头，再同步修改Qt与MCU。编辑XML只能调整已登记规则，不能创造新的硬件命令。

## 4. 控制负载

### 4.1 快照绑定负载

`VALIDATE_CONFIG`和`START_TEST`负载均为8字节：

| 偏移 | 字段 | 类型 |
|---:|---|---|
| 0 | `task_id` | `uint32` |
| 4 | `config_crc32` | `uint32` |

MCU只有在任务号、配置CRC、计划任务号、配置/计划版本均匹配时才允许校验和启动。重复的`START_TEST(task_id, config_crc32)`必须幂等，不能重复闭合K0或NMOS。

#### 4.1.1 老化联调阶段约定

为先打通“Qt开始按钮→BACP→嵌入式统一试验任务→串口指标”链路，当前版本临时允许：

- Qt发送`START_TEST`时仍严格使用上述8字节负载；`task_id`必须非0。
- 联调阶段在BACP帧头`param[0]`携带`test_mode`：1单向步进升压、2额定24V综合、3老化；完整配置接入后模式以配置快照为准。
- `config_crc32=0`表示使用嵌入式内置的三模式联调参数，不代表配置校验通过；该值只允许用于当前联调版本。
- 三种模式共用统一任务、结果结构与安全收尾；内置参数为程控电源到位等待`1000ms`，老化默认`5`轮。
- 网络接收回调只校验并投递任务，所有延时、GPIO控制和计算均在独立试验任务中执行，禁止阻塞lwIP轮询。
- 同一`task_id`运行中重复下发必须按幂等请求处理；其他任务运行中返回忙，不能再次驱动K0/NMOS。
- AMC131M02线圈参数必须按真实采样计算。触点电阻按原理图使用ADS1278-1的8路触点压降、ADS1278-2的4路恒流监测和4.7Ω采样电阻计算；恒流监测模拟链路总差分增益约为1。ADS无帧、实际恒流过低或触点通道异常时必须标记无效。比较器无有效边沿时，动作时间和回跳时间同样必须标记无效，禁止以软件延时替代测量值。
- 时间指标必须以NMOS实际GPIO动作对应的同一硬件微秒计数器为零点。4组触点分别解析NC双阈值比较器和NO双阈值比较器，禁止把16路比较器的最早、最晚任意边沿直接作为某一项正式指标。
- 双阈值比较器按低阈值输出为bit0、高阈值输出为bit1组成2bit状态：`10b`确认触点闭合，`01b`确认触点断开，`00b`为阈值过渡区，`11b`为非法组合。该定义来自100mA恒流、10Ω下拉及LM2903输入极性，MCU接口由RS0108转换为3.3V。
- 每组分别输出吸合断开、吸合时间、吸合回跳、释放断开、释放时间和释放回跳；时间指标的`channel=0~3`表示触点组1~4，`channel=0xFF`表示4组有效结果的最大值。比较器事件缓冲溢出、初态不符、动作顺序异常、最终状态未在稳定窗口内保持时，该组结果必须置为无效并携带故障位。
- 联调结束后必须执行`NMOS_OFF → K0_OFF`安全收尾。

完整版本接入`SET_TEST_CONFIG`、`SET_TEST_PLAN`和`VALIDATE_CONFIG`后，必须删除`config_crc32=0`旁路。

### 4.2 `STOP_TEST`

8字节：`task_id:uint32 + reason:uint8 + reserved[3]`。无论当前步骤为何，收到有效停止命令后都进入固件内置安全收尾。

### 4.3 `GET_TEST_STATUS`

4字节：`task_id:uint32`。`task_id=0`表示查询当前任务；响应使用`STATE_CHANGED`负载。

### 4.4 `POWER_APPLIED`

20字节：

| 偏移 | 字段 | 类型 | 说明 |
|---:|---|---|---|
| 0 | `task_id` | `uint32` | 当前任务 |
| 4 | `request_id` | `uint32` | 原样回送`POWER_REQUEST.request_id` |
| 8 | `target_voltage_mv` | `int32` | MCU请求目标值 |
| 12 | `actual_voltage_mv` | `int32` | Qt回读的实际值 |
| 16 | `applied` | `uint8` | 1到位，0失败 |
| 17 | `reserved[3]` | `uint8[3]` | 固定0 |

`applied=1`仅表示程控电源达到Qt系统内置容差并稳定，不允许绕过MCU的电压量程、安全状态和任务号校验。

## 5. 校验和事件负载

### 5.1 配置校验结果

`VALIDATE_CONFIG`的ACK业务数据为16字节：`task_id:uint32, config_crc32:uint32, result:uint8, state:uint8, error_code:uint16, detail:uint32`。

### 5.2 `STATE_CHANGED`

16字节：`task_id:uint32, state:uint8, step_order:uint8, cycle_index:uint16, progress_permille:uint16, result:uint8, reserved:uint8, timestamp_us:uint32`。

状态值固定为：0空闲、1载入配置、2校验配置、3安全检查、4准备采集、5初始触点检查、6执行测试、7判定、8安全收尾、9完成、10故障。

### 5.3 `POWER_REQUEST`

16字节：`task_id:uint32, request_id:uint32, target_voltage_mv:int32, timeout_ms:uint32`。Qt必须在`POWER_APPLIED`中回送相同任务号、请求号和目标值；过期或重复请求号不能推进状态机。

### 5.4 `CONTACT_EVENT`

20字节：`task_id:uint32, cycle_index:uint16, contact_group:uint8, event_type:uint8, edge_timestamp_us:uint32, duration_us:uint32, contact_bitmap:uint16, reserved:uint16`。

### 5.5 `METRIC_RESULT`

24字节：`task_id:uint32, cycle_index:uint16, step_order:uint8, item_bit:uint8, channel:uint8, unit:uint8, valid:uint8, result:uint8, value:int32, timestamp_us:uint32, fault_flags:uint32`。

- 额定测试固定使用`cycle_index=1`；老化测试每完成一次“NMOS闭合、指标计算、NMOS断开、释放指标计算”后，将该轮产生的全部指标逐项上报，下一轮使用递增的`cycle_index`。
- 每轮已启用指标必须产生结果。采样、恒流或比较器条件不满足时仍发送该指标，设置`valid=0`并填写`fault_flags`，禁止通过缺少报文表示失败。
- Qt每收到一个`METRIC_RESULT`立即按数据库指标规则转换、判定并写入`measure_record`；任务指标弹框按`cycle_index`逐轮追加展示，不覆盖前一轮。

- `valid=0`时不能把`value=0`解释为有效测量值。
- `result`：当前MCU固定填写0（未判定）；1通过、2失败、3中止、4故障为保留值，MCU不得使用。
- 单位：1 uV、2 uA、3 mΩ、4 mW、5 us。
- `fault_flags=0`表示采样和计算链路正常；非0时按固件故障位图解释。`valid=0`表示指标不能参与正常阈值比较。
- 时间指标的数据库单位为`ms`；MCU计算值和`METRIC_RESULT.value`始终保持`us`，Qt收到后除以1000转换为`ms`再与数据库规则比较。
- 时间指标`channel=0~3`对应触点组1~4，`channel=0xFF`为四组最大值汇总。配置规则`channel=0`表示对四组及汇总结果通用。
- Qt判定规则：首先按`task_id`找到启动时冻结的任务快照，再按`item_bit + NC/NO通道`匹配指标规则；单位转换后比较上下限。无有效采样、单位不匹配或`fault_flags!=0`均判为失败；没有上下限的指标只记录，不形成PASS/FAIL。
- 每条结果完成Qt判定后写入`measure_record`，保存规则关系、轮次、通道、单位、上下限快照、工程值、有效性、判定、MCU时间戳及故障位图。

### 5.6 `FAULT_EVENT`

16字节：`task_id:uint32, fault_code:uint16, state:uint8, step_order:uint8, detail:uint32, cycle_index:uint16, severity:uint8, reserved:uint8`。

### 5.7 `TEST_FINISHED`

16字节：`task_id:uint32, result:uint8, final_state:uint8, completed_cycles:uint16, pass_metric_mask:uint16, fail_metric_mask:uint16, fault_code:uint16, reserved:uint16`。

## 6. 标准时序

```text
Qt生成数据库+XML不可变快照
  → SET_TEST_CONFIG
  → SET_TEST_PLAN
  → VALIDATE_CONFIG
  ← 校验ACK
  → START_TEST
  ← START_TEST_ACK（仅确认任务已投递；拒绝或超时不得进入运行态）
  ← STATE_CHANGED
  ← POWER_REQUEST（遇到Qt电源步骤）
  → POWER_APPLIED
  ← STATE_CHANGED / CONTACT_EVENT / METRIC_RESULT
  ← TEST_FINISHED
```

通信断开、STOP、动作超时、过压、过流或触点异常均由MCU立即转入内置安全收尾：`NMOS_OFF → CONTACT_SOURCE_OFF → POWER_ZERO确认 → K0_OFF`。该顺序不能由XML覆盖。

## 7. 当前实现边界

- TCP角色、自动重连和BACP心跳已经实现。
- Qt通过独立业务服务编码并发送`START_TEST`，UI不直接拼接协议字节；工作台只有在收到匹配的`START_TEST_ACK`后才建立执行记录并进入运行状态。
- 嵌入式已能异步接收`START_TEST`、立即返回投递结果，并按`test_mode`执行步进、额定综合或老化流程；不会在网络回调中延时。
- 三种模式统一生成`app_relay_test_result_t`；当前接收器输出串口，后续BACP结果上送只需注册新的结果接收器。接触电阻结果携带ADS1278触点通道0～7，额定/老化每轮分别输出4组NC和4组NO；采样或恒流条件不足时明确输出无效。
- ADS1278与AMC131M02正式采样任务不再周期打印通道电压；通道精度日志仅属于前期上板测试，不属于试验结果协议。旧`test.c/test.h`演示解析器已删除，TCP字节流只进入统一BACP解析器。
- `SET_TEST_CONFIG`已由Qt在`START_TEST`之前发送，MCU保存执行配置快照并校验任务号、模式及CRC；MCU只计算指标并通过`METRIC_RESULT`异步上报，Qt负责规则判定和数据库持久化。
- `SET_TEST_PLAN`、`VALIDATE_CONFIG`、`STATE_CHANGED`和`TEST_FINISHED`仍待实现；`config_crc32=0`仅保留为串口单板联调兼容旁路，Qt正式启动流程不再使用该旁路。
