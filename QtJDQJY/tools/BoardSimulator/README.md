# BoardSimulator — 下位机（板卡）模拟器

模拟 1~8 块嵌入式板卡接入 Qt 上位机：心跳认槽、应答启动链、按冻结计划生成继电器试验的
状态和指标数据，用于在没有实板时联调上位机、复现异常路径和做长时间老化压测。

行为对照固件 `EsJDQJY/app` 的 `app_net.c` 与 `app_relay_test.c`：

- 心跳 `HEARTBEAT(0x10)` 的 `param[0]` 带 1 基板卡 ID，上位机据此识别槽位；
- `SET_TEST_CONFIG` / `SET_TEST_PLAN` 只保存快照，不回应答；
- `VALIDATE_CONFIG`、`START_TEST`、`STOP_TEST` 回 `|0x80` 应答并沿用请求序号；
- `GET_TEST_STATUS` 返回状态快照，无任务时为 `(taskId=0, state=0)`；
- 状态上报顺序：启动 `1→3`，逐步 `6`，收尾 `8`，正常结束 `9`，故障或停止 `10`；
- `TEST_FINISHED` 永远晚于全部 `METRIC_RESULT`；合格判定由上位机完成，板卡只给物理量。

协议编解码刻意独立实现（不复用上位机 Codec），以便作为对照件暴露上位机的拆包或字段问题。

## 构建与运行

```powershell
.\tools\build-board-simulator.ps1          # 产物 build\6.10.2\BoardSimulator.exe
.\tools\build-board-simulator.ps1 -Test    # 同时构建并运行闭环集成测试
```

脚本会自动探测 Qt 套件，也可用 `-QtDir` / `-MingwDir` 指定。除与测试程序同目录的
`build\6.10.2\BoardSimulator.exe` 外，脚本还会生成一个**便携版**：
`build\6.10.2\tools\BoardSimulator\bin\BoardSimulator.exe`，自带 Qt 与 MinGW 运行库。

### 在控制台运行（推荐）

直接运行便携版即可，不要求 PATH 里有 Qt：

```powershell
# 1. 先启动 RelayTesterHost 并登录
# 2. 再启动模拟器（端口默认 6000）；--boards 8 让全部 8 个工位上线
D:\gitwork\JDQJY\QtJDQJY\build\6.10.2\tools\BoardSimulator\bin\BoardSimulator.exe --boards 8
# 3. 在上位机工作台配置工位并开始试验；本窗口输入 help 查看控制命令
```

`--boards` 决定模拟哪些板卡：`--boards 3` 只模拟 1~3 号，上位机上就只有 3 个工位在线，
其余显示“未连接”；`--boards 8` 才是全部 8 个。

`build\6.10.2\BoardSimulator.exe` 旁边没有运行库，只有在 PATH 含 Qt 的 `bin` 时才能启动
（Qt Creator 内，或 `run-tests.ps1` 这类已设置 PATH 的脚本）；在普通控制台直接运行会因缺少
`Qt6Core.dll` 而无法启动。

### 在 Qt Creator 中运行

用 Qt Creator 打开 `BoardSimulator.pro` 即可构建。模拟器是控制台程序，没有窗口：
Qt Creator 默认把输出放进“应用程序输出”面板，而那里**没有标准输入**，程序会提示
“标准输入已关闭”并继续模拟板卡（心跳、应答、上报都正常），只是无法输入控制命令。
需要交互时：左侧「项目」→ 选中套件的「Run / 运行设置」→ 勾选 **Run in terminal（在终端中运行）**
→ 重新运行，Qt Creator 会打开一个可输入命令的终端窗口。

注意：Qt Creator 的构建与上面的脚本共用 `build\6.10.2\BoardSimulator.exe`
（Qt Creator 默认 Debug，脚本为 Release），谁后构建谁覆盖。

## 配合上位机内置模拟电源

没有实物程控电源时，管理员进入上位机 **系统设置 → 系统配置 → 程控电源**：

1. 勾选“启用模拟电源”，模拟异常场景选“正常”，保存。
2. 确认底部持续显示“模拟电源 · 非实物”。此时不打开COM口，不需要虚拟串口驱动。
3. 启动本模拟器，待板卡上线后，在工作台正常配置并开始试验。

电源电压按“模拟到压时间”逐渐接近目标，沿用真实服务的容差与连续稳定次数判定。
“不到压”用于验证启动超时，“通信中断”用于验证故障收尾。运行期间切换模式延后生效，
输出关闭后再应用设置；常驻标识显示实际生效模式。默认仍是真实串口模式，不会因串口失败自动降级。

常用参数（`--help` 查看全部）：

| 参数 | 作用 |
|---|---|
| `--boards 3` / `--boards 1,3,5` | 模拟 1~3 号 / 指定编号的板卡 |
| `--host`、`--port` | 上位机地址和端口 |
| `--step-ms`、`--phase-ms` | 计划步骤、单轮内各测量阶段的间隔 |
| `--cycle-delay`、`--cycles` | 老化轮次间隔上限、轮次覆盖（压测用，如 `--cycles 2000 --cycle-delay 0`） |
| `--metric-gap-ms` | 相邻指标帧间隔；默认每个测量阶段成批发送 |
| `--fail 5,6`、`--invalid 1` | 启动即超限 / 无有效采样的指标位 |
| `--amc-not-ready 2` | 前两次综合校验返回“AMC快照未就绪”，验证上位机重试 |
| `--validate-fail 7` | 综合校验固定以该错误码失败 |
| `--power-handshake` | 设压步骤先发 `POWER_REQUEST`（当前固件未启用，仅额定/老化） |
| `--drop-after 5000` | 启动 5 秒后全部板卡断线一次，验证重连 |
| `--heartbeat-log`、`--metrics`、`--hex` | 显示心跳 / 逐项指标 / 每帧十六进制 |

## 运行期控制命令

| 命令 | 作用 |
|---|---|
| `status` | 各板卡链路与任务状态 |
| `fail <目标> <位列表\|->` | 后续指标超限；如 `fail 2 5,6`，`-` 清除 |
| `invalid <目标> <位列表\|->` | 后续指标无有效采样（`valid=0`） |
| `fault <目标> [故障码]` | 立即以故障中止当前任务，默认 `0x0301` |
| `stop <目标> [原因]` | 等同收到 `STOP_TEST`；原因 1 用户 2 断线 3 电源 4 超时 |
| `drop <目标>` / `link <目标>` | 断开 / 立即重连 TCP |
| `mute <目标>` | 停发或恢复心跳 |
| `split <目标>` | 切换逐小片发送，验证上位机拆包 |
| `garbage <目标>` | 发送非 BACP 字节和坏 CRC 帧，验证上位机重同步 |
| `quit` | 退出 |

`<目标>` 为板卡号或 `all`。指标位：0 线圈功率、1 线圈阻抗、2 吸合电压、3 保持电压、
4 释放电压、5 接触电阻、6 吸合时间、7 释放时间、8 吸合回跳、9 吸合断开、10 释放断开、
11 释放回跳。

## 集成测试

`tests\board_simulator\board_simulator_test.pro` 让模拟板卡经真实 TCP 接入上位机的产品代码
（连接服务、命令服务、工作流、持久化），仅程控电源用替身代替；执行计划用仓库自带的三个
案例 XML 由真实解析器生成。覆盖：帧级互通、心跳认槽与重连、额定 / 老化 / 步进三种模式的
完整闭环与判定、停止与断线收尾、综合校验重试、运行期电源握手、校验失败，以及直接运行
`BoardSimulator.exe` 的跨进程用例。

新增整体压力用例 `executableEightSlotsThousandRoundsTwice` 会实际启动 `BoardSimulator.exe`，
八工位各执行 1000 轮、每轮 40 条指标，连续运行两批；第二批仅工位 02 注入阻抗超限。
测试逐工位检查记录数量、每轮指标数、重复记录、最终判定及报告号隔离，并记录主线程事件间隔。

```powershell
# 只运行整体压力测试（模拟器和测试程序需先构建）
.\build\6.10.2\board_simulator_test.exe executableEightSlotsThousandRoundsTwice
```

证据默认写入测试程序同目录的 `simulator-qa/`：`stress-simulator.log`、
`stress-summary.csv` 和 `stress-results-*.db`；可用 `BOARD_SIM_ARTIFACT_DIR` 指定目录。
这里的电源到压仍由测试替身驱动，不代表真实串口、电气或触摸屏验收。
