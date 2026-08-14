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
        {"power_supply/slot1/portName",
         "卡槽1电源串口",
         "COM9", S::Ini, "程控电源", "line", {}, {}, 1.0, {},
         "卡槽1独立程控电源的串口名，例如COM9；保存后下一次任务生效。"},
        {"power_supply/slot2/portName",
         "卡槽2电源串口",
         "", S::Ini, "程控电源", "line", {}, {}, 1.0, {},
         "卡槽2独立程控电源串口；不得与其他卡槽重复。"},
        {"power_supply/slot3/portName",
         "卡槽3电源串口",
         "", S::Ini, "程控电源", "line", {}, {}, 1.0, {},
         "卡槽3独立程控电源串口；不得与其他卡槽重复。"},
        {"power_supply/slot4/portName",
         "卡槽4电源串口",
         "", S::Ini, "程控电源", "line", {}, {}, 1.0, {},
         "卡槽4独立程控电源串口；不得与其他卡槽重复。"},
        {"power_supply/slot5/portName",
         "卡槽5电源串口",
         "", S::Ini, "程控电源", "line", {}, {}, 1.0, {},
         "卡槽5独立程控电源串口；不得与其他卡槽重复。"},
        {"power_supply/slot6/portName",
         "卡槽6电源串口",
         "", S::Ini, "程控电源", "line", {}, {}, 1.0, {},
         "卡槽6独立程控电源串口；不得与其他卡槽重复。"},
        {"power_supply/slot7/portName",
         "卡槽7电源串口",
         "", S::Ini, "程控电源", "line", {}, {}, 1.0, {},
         "卡槽7独立程控电源串口；不得与其他卡槽重复。"},
        {"power_supply/slot8/portName",
         "卡槽8电源串口",
         "", S::Ini, "程控电源", "line", {}, {}, 1.0, {},
         "卡槽8独立程控电源串口；不得与其他卡槽重复。"},
        {"power_supply/baudRate",
         "程控电源波特率",
         9600, S::Ini, "程控电源", "combo", {}, {}, 1.0,
         {"9600", "19200", "38400", "57600", "115200"},
         "串口格式固定为8数据位、无校验、1停止位、无流控。"},
        {"power_supply/currentRangeA",
         "电流范围（A）",
         1.5, S::Ini, "程控电源", "doublespin", 0.001, 20.0, 0.1, {},
         "任务开始前通过NORMal:CURRent:RANGe命令设置。"},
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
         S::Db, "文件路径", "path", {}, {}, 1.0, {},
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
         "dark_industrial", S::Db, "应用行为", "combo", {}, {}, 1.0,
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
        {"system_config/historyPageSize",
         "历史记录每页条数",
         20, S::Ini, "历史记录", "spin", 10, 200, 10.0},
    };
    return kList;
}
