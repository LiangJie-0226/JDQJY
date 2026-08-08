#include "SettingMeta.h"

/**
 * @file SettingMeta.cpp
 * @brief 默认配置项元数据实现
 *
 * 作者：LiangJie
 * 创建时间：2026-04-29
 * 修改时间：2026-04-29
 *
 * 集中定义应用程序所有结构化配置项，便于 UI 层统一渲染与持久化管理。
 *
 * ┌─────────────────────────────────────────────────────────────┐
 * │ 决策 4C：双真相源按语义拆分                                  │
 * │   Ini → settings.ini（单机/便携偏好，每台机器独立）           │
 * │   Db  → system_config 表（业务参数，可审计、可跨终端同步）    │
 * └─────────────────────────────────────────────────────────────┘
 *
 * TODO（LiangJie 决策 5–10 行）：
 *   下面每一项的 storage 字段都给了默认建议，请按你的运维场景调整。
 *   判断标准：
 *     - "改了之后另一台机器也要看到一样的值吗？"  → Yes 选 Db
 *     - "这只是这台机当前用户的偏好吗？"          → Yes 选 Ini
 *     - 涉及合规/审计的参数（决策 3B 关键 key）   → 必须 Db
 */

using S = SettingStorage;

/**
 * @brief 集中定义全部默认配置项元数据（外观 / 导出 / 系统）。
 */
const QList<SettingMeta> &defaultSettingMetas()
{
    // P9：静态局部变量，C++11 起线程安全初始化；多次调用零分配
    static const QList<SettingMeta> kMetas = {
        // 外观 ─────────────────────────────────────────
        {"system_config/theme",                "界面主题",          "外观", "combo", "dark_industrial",
         {}, {}, 0, {"dark_industrial", "light"}, "切换整体界面配色方案",                             S::Ini},

        // 导出 ─────────────────────────────────────────
        {"system_config/report_output_dir",    "报告输出目录",      "导出", "path", "",
         {}, {}, 0, {}, "PDF/Word 报告默认保存位置",                                                    S::Db},
        {"system_config/testcase_template_dir","测试案例模板目录",  "导出", "path", "data/templates",
         {}, {}, 0, {}, "测试案例 XML 模板存放目录（运维可直接编辑）",                                  S::Ini},

        // 系统 ─────────────────────────────────────────
        {"system_config/device_port",          "串口端口",          "系统", "combo", "COM1",
         {}, {}, 0, {"COM1","COM2","COM3","COM4","COM5","COM6"}, "串口通信端口",                       S::Db},
        {"system_config/device_baud",          "波特率",            "系统", "combo", "115200",
         {}, {}, 0, {"9600","19200","38400","57600","115200"}, "串口波特率",                            S::Db},
        {"system_config/auto_save",            "自动保存",          "系统", "check", true,
         {}, {}, 0, {}, "测试完成后自动保存结果",                                                       S::Db},
        {"system_config/language",             "界面语言",          "系统", "combo", "zh-CN",
         {}, {}, 0, {"zh-CN","en"}, "界面显示语言",                                                     S::Ini},
        {"system_config/default_template",     "默认型号",          "系统", "line",  "JZC32F-24DC",
         {}, {}, 0, {}, "默认继电器型号编码",                                                           S::Db},
        {"system_config/data_retention_days",  "数据保留天数",      "系统", "spin",  365,
         1, 3650, 1, {}, "历史数据保留天数",                                                            S::Db},
    };
    return kMetas;
}
