# Lib —— 第三方库（随项目分发）

本项目依赖的第三方库存放在此目录，使项目自包含、不依赖本机安装路径。

## JY5320 SDK（简思 JYTEK DAQ 驱动）

需要的文件与来源（SDK 安装目录默认 `C:/SeeSharp/JYTEK/Hardware/DAQ/JY5320/driver/CPP`）：

| 本项目内路径 | 来源 | 说明 |
|---|---|---|
| `JY5320/include/JY5320Core.h` | `<SDK>/include/JY5320Core.h` | 原生 C API 头文件（编译期） |
| `JY5320/bin/JY5320Core.dll` | `<SDK>/X64/JY5320Core.dll` | x64 驱动 DLL（运行期） |

拷贝方式（任选其一）：

- **Windows**：按下述步骤复制SDK头文件和DLL；发布脚本使用项目内Lib目录，不再提供单独SDK复制脚本。
- **Git Bash**（在 RelayTool 目录执行）：

```bash
mkdir -p Lib/JY5320/include Lib/JY5320/bin
cp /c/SeeSharp/JYTEK/Hardware/DAQ/JY5320/driver/CPP/include/JY5320Core.h Lib/JY5320/include/
cp /c/SeeSharp/JYTEK/Hardware/DAQ/JY5320/driver/CPP/X64/JY5320Core.dll Lib/JY5320/bin/
```

行为说明：

- `.pro` 优先使用 `Lib/JY5320/include` 编译；Lib 缺失时自动回退本机 SDK 安装目录（可 用 `qmake JY_SDK=目录` 覆盖），保证两种状态都能构建。
- 链接后若存在 `Lib/JY5320/bin/JY5320Core.dll`，自动拷贝到输出目录 `bin/`，无需手工部署。
- Qt/MinGW 运行库不在此目录：按 Windows 加载器规则它们必须与 exe 同目录，由 `windeployqt --qmldir . bin/RelayTool.exe` 统一部署到 `bin/`。
- 厂家驱动安装（JYDM 设备别名配置等）仍是运行前提；DLL 与 SDK 的分发须遵循厂家许可。
