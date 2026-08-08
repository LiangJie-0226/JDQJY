# Bus Keil 工程说明                                                              

当前目录里的 [Bus.uvprojx](/F:/2026/Codex/Bus/project/keil/Bus.uvprojx:1) 已经生成完成，可以直接用 Keil 打开。  
如果你后续增删了 `app/src`、`board`、`lwIP` 或 `FreeRTOS` 相关源文件，需要同步更新 `uvprojx` 里的分组和文件列表。

当前工程默认使用：

- `GD32H759IM`
- `FreeRTOS + lwIP`
- `ENET0 RMII`
- `ARMClang / AC6`

IP和远端服务参数修改`app_net.h`；核心板LED、USB、PHY复位脚只在`bsp_core_board.h`维护。
晶振/RMII时钟修改`bsp_clock.h`，ENET实例、轮询/中断模式和默认MAC修改`bsp_enet_config.h`。
`main.h`仅保留通用时基接口，不再承担网络硬件配置。
