#pragma once
#include <QCoreApplication>
#include <QLibrary>
#include <stdexcept>
#include <string>
#include <JY5320Core.h>

/// 模拟输入通道总数（AI0～AI31）
constexpr int kChannelCount = 32;
/// 静态数字输入端口总数（P0～P7）
constexpr int kPortCount = 8;
/// 每个DI端口的线数（Pn.0、Pn.1）
constexpr int kLinesPerPort = 2;

/** @brief 检查原生API返回码，保留原始码，不套用C#错误枚举。
 * @throws std::runtime_error 返回码非0时抛出，消息含调用名与原始错误码。 */
inline void check(int code, const char* name) {
    if (code != 0) throw std::runtime_error(std::string(name) + " 失败，原生错误码=" + std::to_string(code));
}

/** @brief 原生SDK动态加载：按EXE目录加载JY5320Core.dll并解析全部所需入口，不打开板卡。
 *  控制台版与桌面版共用此加载器；头文件来自项目Lib/JY5320（缺失时回退本机SDK安装目录）。 */
struct Api {
    QLibrary lib;
#define API(name) decltype(&JY5320_##name) name = nullptr;
    API(OpenByAliasName) API(Close) API(AI_EnableChannel) API(AI_SetTerminalBoard) API(AI_SetMode) API(AI_SetSampleClock)
    API(AI_SetStartTriggerType) API(AI_SetSampleRate) API(AI_SetSamplesToAcquire) API(AI_SetReTriggerCount) API(AI_SetPreTriggerSamples)
    API(AI_Start) API(AI_Stop) API(AI_CheckBufferStatus) API(AI_ReadData)
    API(DI_AddLines) API(DI_ReadSinglePoint) API(DI_Start) API(DI_Stop)
#undef API
    /** @throws std::runtime_error DLL或依赖无法加载、导出缺失。 */
    void load() {
        lib.setFileName(QCoreApplication::applicationDirPath() + "/JY5320Core.dll");
        if (!lib.load()) throw std::runtime_error(lib.errorString().toStdString());
#define LOAD(name) name = reinterpret_cast<decltype(name)>(lib.resolve("JY5320_" #name)); if (!name) throw std::runtime_error("SDK缺少入口 " #name);
        LOAD(OpenByAliasName) LOAD(Close) LOAD(AI_EnableChannel) LOAD(AI_SetTerminalBoard) LOAD(AI_SetMode) LOAD(AI_SetSampleClock)
        LOAD(AI_SetStartTriggerType) LOAD(AI_SetSampleRate) LOAD(AI_SetSamplesToAcquire) LOAD(AI_SetReTriggerCount) LOAD(AI_SetPreTriggerSamples)
        LOAD(AI_Start) LOAD(AI_Stop) LOAD(AI_CheckBufferStatus) LOAD(AI_ReadData)
        LOAD(DI_AddLines) LOAD(DI_ReadSinglePoint) LOAD(DI_Start) LOAD(DI_Stop)
#undef LOAD
    }
};
