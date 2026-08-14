# Qt 模型与持久层设计说明

## 1. 分层职责

- `src/model`：只表达业务数据、枚举和配置快照，不执行 SQL，也不处理 BACP 字节流。
- `src/persist`：管理数据库连接、结构迁移和事务边界。
- `src/persist/Repository`：每个仓储只维护一类主表或一种关联关系。
- `src/service`：组合多个仓储，生成工作台使用的业务快照，并负责业务校验。
- `src/ui`：展示与收集用户操作，只调用服务，不拼接 SQL 或协议帧。

当前型号相关仓储已拆分为：

- `TemplateRepo`：继电器型号主表与执行阈值装载。
- `TemplateMetricRepo`：型号选择的指标及阈值。
- `TemplateCaseLinkRepo`：型号、案例以及案例指标选择关系。
- `TestCaseRepo`：测试案例主表及 XML 内容。

## 2. 模型规则

- UI 需要父子对象生命周期管理的模型保留 `QObject`，禁止复制，通过父对象或 `qDeleteAll` 管理。
- 配置快照、枚举和任务参数使用普通值类型，可直接复制和返回。
- 数据库存储的状态统一通过 `ModelEnums.h` 转换，界面不再散落比较 `"admin"`、`"PASS"` 等魔法字符串。
- 字符串和字节数组的只读访问器返回 `const &`，避免无意义复制。

## 3. 数据库规则

- 连接统一由 `Database` 管理，并固定在创建连接的线程使用。
- SQLite 启用 WAL、外键约束和 5 秒 busy timeout。
- 所有 SQL 失败必须经过 `DaoHelper` 或带上下文的日志输出，禁止静默返回。
- 多表替换和批量写入必须使用 `TransactionGuard`；未提交时自动回滚。
- 数据库结构版本使用 `PRAGMA user_version`。初始化、迁移、建表和种子写入必须位于同一事务。
- 查询使用显式列名，不依赖 `SELECT *` 的列顺序；仅旧结构备份允许 `SELECT *`。

## 4. 任务父子关系

一次工作台执行先写入 `calib_task`，再为实际槽位写入 `sub_task`。`sub_task.calib_task_id` 是强制外键，不能再使用批次文本或 `LOCAL` 作为不存在的父主键。这样可以保证历史记录、测试结果和后续报告均能追溯到真实批次任务。

实验工作台的每个槽位使用独立的 `SlotExecutionContext`，分别保存测试计划、执行快照、连接状态、校验进度、BACP任务流水号和数据库子任务ID。切换单台/8台显示模式或选中其他卡片时，不会覆盖正在执行槽位的状态。

任务生命周期规则如下：

1. MCU接受开始命令后，Qt创建 `calib_task` 和 `sub_task`，并把协议任务流水号写入 `sub_task.protocol_task_id`。
2. 测试完成后，Qt根据最终结果更新子任务的完成轮次、通过/失败次数、失败指标数量和结束时间。
3. 通信在任务执行期间断开时，Qt将对应子任务和批次标记为 `ABORTED`，避免历史记录长期停留在运行状态。
4. 每项测量结果写入 `measure_record`，其中 `item_bit` 对应指标位、`channel` 标识NC/NO或通道、`valid` 区分有效值和采集失败、`timestamp_us` 保存嵌入式统一时基。

## 5. 回归验证

`QtJDQJY/tests/persist/persist_smoke_test.pro` 覆盖：

1. 新数据库初始化与重复初始化。
2. `user_version=3` 和12项指标字典。
3. SQLite 外键是否真正启用。
4. `TransactionGuard` 未提交自动回滚。
5. 合法批次/子任务写入，以及孤立子任务被外键拒绝。
6. 测量记录写入、按子任务读取以及指标、通道、有效性和时间戳回读。

该优化没有修改 BACP 协议定义，也不要求嵌入式同步修改。`TEST_FINISHED` 和逐项测量结果的BACP解析仍需在协议文档确定后双端同步实现。
