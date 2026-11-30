/**
 * @file SettingMeta.cpp
 * @brief 系统设置元数据定义实现（当前只有一个函数：defaultSettingMetas）。
 */
#include "SettingMeta.h"
#include <QCoreApplication>

/**
 * @brief 返回系统设置的全部元数据列表（静态定义；首次调用后复用同一份内存）。
 *
 * 每个 SettingMeta 描述一个设置项的 key / 描述 / 默认值 / 存储策略。
 * Storage 决定真相源：
 *   - SettingStorage::Db  → DB 是真相源，INI 作缓存；启动时 DB→INI，保存时 INI→DB
 *   - SettingStorage::Ini → INI 是真相源，DB 不参与
 *
 * @attention **调用时机约束**：kList 的默认值依赖于 QCoreApplication::applicationDirPath()，
 *            因此本函数**必须在 QApplication 构造之后**首次调用，
 *            否则返回的路径为空字符串；禁止在静态初始化期调用。
 *
 * @return 设置元数据列表的引用，调用方请勿修改。
 */
const QList<SettingMeta> &defaultSettingMetas()
{
    using S = SettingStorage;
    static const QList<SettingMeta> kList = {
        // ============ 数据库配置 ============
        {"dbPath",
         "数据库文件路径",
         QCoreApplication::applicationDirPath() + "/data/relay.db",
         S::Ini, "数据存储", "path", {}, {}, 1.0, {},
         "修改后重新启动软件生效。"},

        // ============ TCP通信配置 ============
        {"device/port",
         "TCP监听端口",
         6000, S::Ini, "设备通信", "spin", 1, 65535, 1.0, {},
         "Qt作为TCP服务端监听该端口，修改后重新启动软件生效。"},

        // ============ 程控电源串口配置 ============
        {"power_supply/simulationEnabled", "启用模拟电源", false, S::Ini, "程控电源", "check",
         {}, {}, 1.0, {}, "仅软件联调，不打开串口。运行中修改将在批次结束后或下次启动生效。"},
        {"power_supply/simulationRiseMs", "模拟到压时间（ms）", 300, S::Ini, "程控电源", "spin",
         0, 30000, 50.0, {}, "模拟电压逐步接近目标，仍按到压容差及连续稳定次数判定。"},
        {"power_supply/simulationScenario", "模拟异常场景", "正常", S::Ini, "程控电源", "combo",
         {}, {}, 1.0, {"正常", "不到压", "通信中断"}, "仅模拟模式有效；不到压触发超时，通信中断触发故障收尾。"},
        {"power_supply/portName",
         "共享电源串口",
         "COM9", S::Ini, "程控电源", "line", {}, {}, 1.0, {},
         "全部卡槽共用一台程控电源，例如COM9；空闲时保存生效。"},
        {"power_supply/baudRate",
         "程控电源波特率",
         9600, S::Ini, "程控电源", "combo", {}, {}, 1.0,
         {"9600", "19200", "38400", "57600", "115200"},
         "串口格式固定为8数据位、无校验、1停止位、无流控。"},
        {"power_supply/voltageToleranceV",
         "到压容差（V）",
         0.05, S::Ini, "程控电源", "doublespin", 0.001, 5.0, 0.01, {},
         "实测值进入目标电压±该容差后才计为一次稳定样本。"},
        {"power_supply/readyTimeoutMs",
         "到压超时（ms）",
         10000, S::Ini, "程控电源", "spin", 1000, 120000, 500.0, {},
         "超时仍未到达目标电压时，不向MCU下发开始任务。"},
        {"power_supply/pollIntervalMs",
         "读压周期（ms）",
         200, S::Ini, "程控电源", "spin", 50, 5000, 50.0},
        {"power_supply/stableSamples",
         "连续稳定次数",
         3, S::Ini, "程控电源", "spin", 1, 20, 1.0, {},
         "连续多次到压可避免单个瞬时值误触发任务。"},

        // ============ 测试案例模板路径 ============
        {"system_config/testcase_template_dir",
         "测试案例 XML 模板路径",
         QCoreApplication::applicationDirPath() + "/data/templates",
         S::Ini, "文件路径", "path", {}, {}, 1.0, {},
         "用于创建测试案例时读取XML模板。"},

        // ============ 报告输出 ============
        {"system_config/report_output_dir",
         "报告输出目录",
         QCoreApplication::applicationDirPath() + "/reports",
         S::Ini, "文件路径", "path", {}, {}, 1.0, {},
         "校验报告和导出文件的默认保存目录。"},

        // ============ 应用行为 ============
        {"system_config/autoLogin",
         "自动登录",
         false, S::Ini, "应用行为", "check"},
        {"system_config/lockIntervalSeconds",
         "无操作锁屏时间（秒）",
         0, S::Ini, "应用行为", "spin", 0, 86400, 60.0, {},
         "0表示不自动锁屏。"},
        {"system_config/language",
         "界面语言",
         "zh_CN", S::Ini, "应用行为", "combo", {}, {}, 1.0,
         {"zh_CN", "en_US"}},
        {"system_config/theme",
         "主题名称",
         "dark_industrial", S::Ini, "应用行为", "combo", {}, {}, 1.0,
         {"dark_industrial", "light"}},
        {"system_config/startupMaximized",
         "启动时最大化",
         true, S::Ini, "窗口显示", "check"},
        {"system_config/startupWidth",
         "非最大化时的窗口宽度",
         1280, S::Ini, "窗口显示", "spin", 860, 3840, 10.0},
        {"system_config/startupHeight",
         "非最大化时的窗口高度",
         768, S::Ini, "窗口显示", "spin", 540, 2160, 10.0},

        // ============ 历史查询 ============
        {"archive/enabled", "空闲自动归档", true, S::Ini, "历史归档", "check",
         {}, {}, 1.0, {}, "无运行或待启动试验时，每分钟检查一次，每次处理一个完整批次。"},
        {"archive/retainDays", "主库明细保留天数", 30, S::Ini, "历史归档", "spin",
         1, 3650, 1.0, {}, "超过保留期的已结束批次归档并清理明细。"},
        {"archive/directory", "归档目录", QCoreApplication::applicationDirPath() + "/data/archive",
         S::Ini, "历史归档", "path"},
        {"archive/backupDirectory", "归档备份目录", QCoreApplication::applicationDirPath() + "/data/archive-backup", S::Ini, "历史归档", "path",
         {}, {}, 1.0, {}, "自动归档必须先备份到独立目录，校验成功后才清理主库。"},
        {"system_config/historyPageSize",
         "历史记录每页条数",
         20, S::Ini, "历史记录", "spin", 10, 200, 10.0},
    };
    return kList;
}
