# 继电器智能校验装置 V2.0 项目协作规则（Codex）

## 1. 先读哪些文件

开始编码前，优先读取：

- `AGENTS.md`：本文件，项目协作规则。
- `docs2/08_需求到开发实施计划.md`：六阶段实施流程。

## 2. 项目结构

- `QtJDQJY/`：Qt 6 上位机（qmake、C++17、MinGW 64-bit）。
- `EsJDQJY/`：GD32H7 嵌入式固件（FreeRTOS、lwIP、Keil 工程）。
- `QtJDQJY/tools/`：Windows/Ubuntu 构建脚本。
- `QtJDQJY/tests/`：持久层、TCP 连接、BACP 编解码测试。
- `docs/继电器智能校验装置V2.0/`：硬件原理图、引脚分配、性能指标等硬件资料。
- `docs/分析文档/`：需求与功能分析。
- `docs/协议/`：BACP 协议与指标计算说明。
- `Doc/UIv3/`：UI 设计与原型。
- `docs2/`：当前维护的技术文档、任务清单与实施计划。

### 2.1 QtJDQJY 分层

- `src/ui`：界面视图、控件、弹窗；不拼接 SQL 或协议字节。
- `src/service`：业务服务；组合仓储与通信服务，不直接操作控件。
- `src/protocol`：BACP 编解码与格式化；不依赖 UI 和数据库。
- `src/comm`：TCP 多客户端链路与连接服务；不解析业务协议。
- `src/persist`：SQLite 连接、迁移、事务与 Repository。
- `src/model`：业务值对象与枚举；不执行 SQL 或协议编解码。
- `src/util`：日志、设置、主题等基础设施。

### 2.2 EsJDQJY 分层

- `app/src`：应用层业务（任务调度、试验流程、网络、存储）。
- `app/inc`：应用层头文件与配置宏。
- `board/`：板级驱动（GPIO、SPI、Flash、SDRAM、ADC）。
- `middleware/`：USB 调试、TCP 客户端等中间件。
- `drivers/`：GD32 标准外设库与 CMSIS。
- `project/keil`：Keil 工程文件。

## 3. 强约束

### 3.1 Qt

- 使用 Qt 6 + qmake + C++17。
- 类名 `PascalCase`，文件与类同名。
- 成员变量使用 `m_` 前缀。
- UI 不直接处理协议字节流，不直接拼 SQL。
- 业务服务不阻塞 UI 线程等待网络应答。
- 编译输出统一放到 `QtJDQJY/build/6.10.2`。

### 3.2 嵌入式

- 命名使用 `snake_case`。
- 应用层前缀 `app_`，板级前缀 `bsp_`，协议前缀 `bus_`。
- 配置优先进入 `app_*_config.h` 或对应模块头文件。
- 网络回调中禁止执行延时、Flash 擦写、ADC 读取或试验计算。
- 试验业务在独立 FreeRTOS 任务中执行。

### 3.3 协议

- 统一以 BACP 为准，`bus_protocol.h` 定义帧格式。
- `QtJDQJY/src/protocol/BacpRelayTestCodec.*` 与嵌入式
  `bus_relay_test.h` 必须保持一致。
- 遗留 `Frame.*` 视为旧协议，不扩展新需求。
- 协议改动必须双端同步，并同步更新 `docs2/02通信协议设计文档.md`。

## 4. 代码注释规则

### 4.1 Qt（QtJDQJY）

- 头文件顶部使用 Doxygen 风格：
  `/** @file xxx.h @brief 模块说明 */`。
- 类注释使用 `/** @class Xxx @brief 职责说明 */`。
- 公开方法使用 `@param`、`@return`，返回值布尔时说明 true/false 含义。
- 信号/槽注释说明数据方向和职责边界，不写协议字节细节。
- 业务关键步骤可加简短中文注释，禁止写“赋值变量”等无信息注释。
- UI 层注释不得描述 BACP 字段偏移或 SCPI 命令。

### 4.2 嵌入式（EsJDQJY）

- C 文件/头文件顶部统一使用
  `/* 文件名称 / 模块名称 / 版本 / 说明 */`。
- 公共结构体、枚举、宏使用 `/** @brief ... */`。
- 关键安全顺序、互锁、退出路径使用 `/* Note N: ... */` 编号注释，
  便于和协议/实施文档对应。
- 函数内部注释解释“为什么”，不重复代码本身。
- 驱动注释只描述硬件行为和约束，禁止虚构未验证参数。

### 4.3 公共约定

- 未实现、待确认内容统一标记 `【待补充】` 或 `【待确认】`。
- 遗留/临时实现必须注明联调边界和后续清理条件。
- 协议字段、单位、默认值注释必须与代码一致，禁止注释与实现不一致。

## 5. 数据库规则

- SQLite 启用 WAL、外键和 5 秒 busy timeout。
- 数据库版本使用 `PRAGMA user_version`，当前为 5。
- 初始化、迁移、建表、种子写入必须在同一 `TransactionGuard` 事务中。

## 6. 做事顺序

1. 判断任务属于 Qt / Embedded / Protocol / Docs 哪一层。
2. 涉及协议先改 `bus_relay_test.h`、BACP 编解码或协议文档。
3. 再改代码，保持双端同步。
4. 补测试或联调记录。
5. 更新 `docs2/07`、`docs2/09`、`docs2/10` 状态。

## 7. 构建与测试

- Windows 构建：
  - `QtJDQJY/tools/build-release-windows.ps1 -SkipZip`
  - 或手动在 `QtJDQJY/build/6.10.2` 执行 qmake + mingw32-make。
- 测试：
  - `QtJDQJY/tests/persist/persist_smoke_test.pro`
  - `QtJDQJY/tests/connection/tcp_connection_test.pro`
  - `QtJDQJY/tests/codec/bacp_codec_test.pro`
- 测试产物统一输出到 `QtJDQJY/build/6.10.2`。

## 8. 禁止事项

- 在 UI 层写协议字节、SCPI 命令或 SQL。
- 只改一端协议。
- 延续旧协议格式开发新功能。
- 使用与层级不匹配的命名前缀。
- 不更新文档直接提交“隐式规则”。
- 硬件不具备时虚构校验结果或扫码数据。

## 9. 输出要求

完成任务时默认给出：

1. 代码变更清单。
2. 受影响标准文档。
3. 是否存在 Qt / Embedded / Protocol 同步项。
4. 验证结果或未验证原因。

## 10. 当前已知边界

- `T-020` 正式硬件校验、`T-021` 扫码识别与 8 工位录入因硬件不具备暂缓。
- `VALIDATE_CONFIG / SET_TEST_PLAN / STOP_TEST / GET_TEST_STATUS` 等命令尚未双端完成。
- `STATE_CHANGED / TEST_FINISHED / POWER_REQUEST` 已具备 Qt 侧解析与部分嵌入式上送。
