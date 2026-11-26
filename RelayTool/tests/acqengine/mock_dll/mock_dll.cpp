// JY5320Core.dll 模拟设备（仅测试）：供 AcquisitionEngine 无板卡自动化测试。
// 场景与调用序通过 MOCK_* 导出由测试进程注入/读取（引擎只解析 JY5320_* 入口，互不干扰）。
// 数据模式：第 (全局样本号%1000) 号样本在通道 ch 上的电压 = 样本号%1000 * 0.001 + ch，
// 测试据此校验块内容与交错顺序。复刻真机怪癖：AI_ReadData 的 actualReadLength 恒为 0。
#include <JY5320Core.h>
#include <mutex>
#include <string>

namespace {
struct MockState {
    std::mutex mu;
    std::string log;                // 调用名按序拼接（循环类调用仅记首次）
    int scenario = 0;               // 0=正常 1=永远无数据 2=读2块后溢出 3=打开失败 4=SetSampleRate失败
    bool aiStarted = false;
    double rate = 0;
    unsigned long long available = 0, sampleCounter = 0;
    int reads = 0, openCalls = 0, closeCalls = 0;
    bool loggedCheck = false, loggedRead = false, loggedDiRead = false;
};
MockState g;

void rec(const char* name) {
    std::lock_guard<std::mutex> lk(g.mu);
    if (!g.log.empty()) g.log += ',';
    g.log += name;
}
void recOnce(const char* name, bool& flag) {
    std::lock_guard<std::mutex> lk(g.mu);
    if (flag) return;
    flag = true;
    if (!g.log.empty()) g.log += ',';
    g.log += name;
}
}

extern "C" {

// ===== 测试控制接口（非 SDK 入口） =====
__declspec(dllexport) void MOCK_Reset() {
    std::lock_guard<std::mutex> lk(g.mu);
    g.log.clear();
    g.scenario = 0;
    g.aiStarted = false;
    g.rate = 0;
    g.available = 0;
    g.sampleCounter = 0;
    g.reads = 0;
    g.openCalls = 0;
    g.closeCalls = 0;
    g.loggedCheck = g.loggedRead = g.loggedDiRead = false;
}
__declspec(dllexport) void MOCK_SetScenario(int s) {
    std::lock_guard<std::mutex> lk(g.mu);
    g.scenario = s;
}
__declspec(dllexport) int MOCK_GetLog(char* buf, int cap) {
    std::lock_guard<std::mutex> lk(g.mu);
    const int n = g.log.size() < size_t(cap) - 1 ? int(g.log.size()) : cap - 1;
    if (n > 0) memcpy(buf, g.log.data(), size_t(n));
    buf[n > 0 ? n : 0] = '\0';
    return n;
}
__declspec(dllexport) int MOCK_OpenCalls()   { std::lock_guard<std::mutex> lk(g.mu); return g.openCalls; }
__declspec(dllexport) int MOCK_CloseCalls()  { std::lock_guard<std::mutex> lk(g.mu); return g.closeCalls; }
__declspec(dllexport) unsigned long long MOCK_SamplesRead() { std::lock_guard<std::mutex> lk(g.mu); return g.sampleCounter; }

// ===== SDK 入口（签名与 JY5320Core.h 严格一致） =====
JY5320API int JY5320_OpenByAliasName(const char* aliasName, JY5320_DeviceHandle* hDevice) {
    rec("OpenByAliasName");
    std::lock_guard<std::mutex> lk(g.mu);
    g.openCalls++;
    if (g.scenario == 3) return -10001;
    if (!aliasName || aliasName[0] == '\0') return -10002;
    *hDevice = reinterpret_cast<JY5320_DeviceHandle>(0x5323);
    return 0;
}
JY5320API int JY5320_Close(JY5320_DeviceHandle) {
    rec("Close");
    std::lock_guard<std::mutex> lk(g.mu);
    g.closeCalls++;
    g.aiStarted = false;
    return 0;
}
JY5320API int JY5320_AI_EnableChannel(JY5320_DeviceHandle, unsigned int, unsigned char*,
                                      double*, double*, JY5320_AI_BandWidth*) { rec("AI_EnableChannel"); return 0; }
JY5320API int JY5320_AI_SetTerminalBoard(JY5320_DeviceHandle, JY5320_AI_TerminalBoard) { rec("AI_SetTerminalBoard"); return 0; }
JY5320API int JY5320_AI_SetMode(JY5320_DeviceHandle, JY5320_AI_SampleMode) { rec("AI_SetMode"); return 0; }
JY5320API int JY5320_AI_SetSampleClock(JY5320_DeviceHandle, JY5320_AI_ClockSource,
                                       JY5320_ExternalClockTerminal, double) { rec("AI_SetSampleClock"); return 0; }
JY5320API int JY5320_AI_SetStartTriggerType(JY5320_DeviceHandle, JY5320_AI_TriggerType) { rec("AI_SetStartTriggerType"); return 0; }
JY5320API int JY5320_AI_SetSampleRate(JY5320_DeviceHandle, double sampleRate, double* actualSampleRate) {
    rec("AI_SetSampleRate");
    std::lock_guard<std::mutex> lk(g.mu);
    if (g.scenario == 4) return -20000;
    g.rate = sampleRate;
    *actualSampleRate = sampleRate;
    return 0;
}
JY5320API int JY5320_AI_SetSamplesToAcquire(JY5320_DeviceHandle, unsigned int) { rec("AI_SetSamplesToAcquire"); return 0; }
JY5320API int JY5320_AI_SetReTriggerCount(JY5320_DeviceHandle, unsigned long long) { rec("AI_SetReTriggerCount"); return 0; }
JY5320API int JY5320_AI_SetPreTriggerSamples(JY5320_DeviceHandle, unsigned int) { rec("AI_SetPreTriggerSamples"); return 0; }
JY5320API int JY5320_DI_AddLines(JY5320_DeviceHandle, unsigned int*, unsigned int) { rec("DI_AddLines"); return 0; }
JY5320API int JY5320_DI_Start(JY5320_DeviceHandle) { rec("DI_Start"); return 0; }
JY5320API int JY5320_DI_Stop(JY5320_DeviceHandle) { rec("DI_Stop"); return 0; }
JY5320API int JY5320_AI_Start(JY5320_DeviceHandle) {
    rec("AI_Start");
    std::lock_guard<std::mutex> lk(g.mu);
    g.aiStarted = true;
    g.available = 0;
    return 0;
}
JY5320API int JY5320_AI_Stop(JY5320_DeviceHandle) {
    rec("AI_Stop");
    std::lock_guard<std::mutex> lk(g.mu);
    g.aiStarted = false;
    return 0;
}
JY5320API int JY5320_AI_CheckBufferStatus(JY5320_DeviceHandle, unsigned long long* avaliableSamples,
                                          unsigned long long* transferedSamples, bool* overrun) {
    recOnce("AI_CheckBufferStatus", g.loggedCheck);
    std::lock_guard<std::mutex> lk(g.mu);
    *transferedSamples = 0;
    *overrun = false;
    *avaliableSamples = g.available;
    if (g.scenario == 1) { *avaliableSamples = 0; return 0; }             // 永远无数据
    if (g.scenario == 2 && g.reads >= 2) { *overrun = true; return 0; }   // 读2块后溢出
    if (g.aiStarted) g.available += static_cast<unsigned long long>(g.rate / 100.0); // 每次+10ms数据
    *avaliableSamples = g.available;
    return 0;
}
JY5320API int JY5320_AI_ReadData(JY5320_DeviceHandle, double* dataBuffer, unsigned int dataLength,
                                 int, unsigned int* actualReadLength) {
    recOnce("AI_ReadData", g.loggedRead);
    std::lock_guard<std::mutex> lk(g.mu);
    if (!g.aiStarted) return -1;
    unsigned rows = dataLength;
    if (g.available < rows) rows = static_cast<unsigned>(g.available);
    for (unsigned r = 0; r < rows; ++r) {
        const double v = static_cast<double>((g.sampleCounter + r) % 1000) * 0.001;
        for (int ch = 0; ch < 32; ++ch)
            dataBuffer[size_t(r) * 32 + size_t(ch)] = v + ch;
    }
    g.sampleCounter += rows;
    g.available -= rows;
    g.reads++;
    *actualReadLength = 0; // 复刻真机怪癖：恒为0（引擎按请求块数采信）
    return 0;
}
JY5320API int JY5320_DI_ReadSinglePoint(JY5320_DeviceHandle, bool* readValues, int portID) {
    recOnce("DI_ReadSinglePoint", g.loggedDiRead);
    readValues[0] = (portID == 0); // P0.0=高电平，其余低
    readValues[1] = false;
    return 0;
}

} // extern "C"
