# RelayTool 板卡维护工具

## 板卡身份维护（2026-10-29）

点击顶部与采集、校准同级的“板卡身份”导航进入维护页面，“更多操作”中也保留入口。覆盖确认在页内显示，不使用弹窗。默认端口6000；点击“启动监听”后等待板卡主动连接。选择连接、读取身份后填写SN，可选填写板型、硬件版本及生产日期。已有SN会展示新旧差异，确认后写入；工具在成功应答后自动回读，一致才显示已固化。停止监听会关闭本工具的连接。超时或断开后结果未知，须重新读取。

当前交付工具端，板端身份命令尚未实现；现有固件不会完成身份固化。BACP草案及112字节字段见 [技术设计](../docs/05-板卡身份工具端技术设计.md)，无需修改原厂商SDK采集链路。板端当前主动连接192.168.100.131:6000；监听工具与原上位机不能同时占用同一端口。工具通过独立连接ID选择板卡，不把工位号当SN。

身份测试入口：`tests/verify.ps1 -Suites @('identity','identityui')`。通信测试使用本机TCP模拟板，不能替代实板Flash掉电验收。

基于 Qt Quick/QML 与 C++ 的 Windows 数据采集程序，支持模拟量波形、多通道频谱、16路开关量变位记录、通道校准及报警事件。支持桌面紧凑模式和触摸模式。

## 目录

| 目录 | 内容 |
| --- | --- |
| `src/` | C++采集、波形、校准、报警与记录逻辑 |
| `qml/` | 界面、主题、控件与图标 |
| `assets/` | Windows应用图标 |
| `data/` | 默认配置模板 `config.ini` |
| `translations/` | 中英文翻译源文件 |
| `Lib/` | 厂商SDK头文件及运行库，见 [SDK说明](Lib/README.md) |
| `scripts/` | 构建部署与安装打包脚本 |
| `tests/` | 正式测试、模拟DLL及频谱渲染工具 |
| `build/` | 本地构建和运行输出，不提交Git |

使用手册、测试计划与修复记录统一放在仓库 [Doc](../Doc/README.md)。

## 两个脚本

| 脚本 | 职责 | 产物 |
| --- | --- | --- |
| `scripts/build.ps1` | 编译Release程序，部署Qt/QML、MinGW运行库、厂商DLL和默认配置 | 可直接运行的 `build/publish/<本次标识>/RelayTool.exe` |
| `scripts/package.ps1` | 读取最近一次构建产物，生成Windows安装EXE，不重复编译 | `build/installer/RelayTool-Setup-1.0.2-x64.exe` |

先构建，再打包：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\package.ps1
```

构建默认使用Qt `C:\Qt\6.11.0\mingw_64` 与MinGW `C:\Qt\Tools\mingw1310_64`，其他路径通过 `-QtRoot`、`-MinGWRoot` 指定。构建不需要安装Inno Setup。

打包优先使用本机或缓存的Inno Setup 6；缺失时自动下载至build并验证编译器签名。安装定义直接由package.ps1生成，无需单独installer目录。首次运行需要联网，也可显式指定编译器：

```powershell
.\scripts\package.ps1 -Version 1.0.2 -ISCC 'C:\Program Files (x86)\Inno Setup 6\ISCC.exe'
```

默认读取 `build/publish/latest.json` 中最近一次成功构建目录；可用 `-PayloadDirectory` 指定其他完整构建。每次构建使用独立目录，避免混入旧运行库或用户数据。失败时不会更新latest.json。

Qt Creator链接后通过build.ps1的内部 `-DeployConfigOnly` 模式部署配置，不再提供单独配置部署脚本。

## 配置与安装

- 工程入口为 `RelayTool.pro`；厂商SDK头文件与DLL位于 `Lib/JY5320`，详见 [SDK说明](Lib/README.md)。真机采集需要另行安装完整厂商驱动，模拟模式不要求板卡。
- 默认配置模板为 `data/config.ini`。运行配置位于EXE同目录的 `data`，包含采集、校准和报警配置。
- 升级不覆盖已有配置，卸载保留用户配置与采集数据；安装包不带开发机运行数据。
- 安装包支持中文/英文向导、快捷方式和卸载，安装到当前用户目录；发行包暂未数字签名。
- 打包详细日志写入 `build/package/<本次标识>/`。应用输出沿用 `build/Desktop_Qt_6_10_2_MinGW_64_bit-Debug/bin/`，目录名不表示实际构建模式。

## 开发测试

正式测试入口为 `tests/verify.ps1`，独立于发布脚本保留，防止删除有效测试：

```powershell
.\tests\verify.ps1 -Suites @('core','spectrum')
```

完整测试不传Suites参数，包含默认60秒模拟稳定性用例。测试日志、结果和截图在 `tests/artifacts/audit-*`；生成物不提交Git。测试源码和频谱渲染工具需保留。

当前分支的真实板卡验证及完整5分钟稳定性验证尚未完成，软件回归不能替代现场验收。文档见 [Doc](../Doc/README.md)，安装交付说明见 [安装包说明](../Doc/安装包说明.md)。
