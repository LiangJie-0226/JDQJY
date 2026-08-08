#ifndef DATASTREAMPANEL_H
#define DATASTREAMPANEL_H

#include <QWidget>
#include <QTableWidget>

/**
 * @file DataStreamPanel.h
 * @brief 主视图底部：扫描明细表（自动滚动）。
 *
 * 每行代表一次扫描步，由上层在电压扫描过程中调用 addRow() 实时追加。
 * 表格保留最近 m_maxRows 行，超出后从顶部移除旧行。
 * 「标记」列按 PICKUP/RELEASE 着色（绿/琥珀），其余列保持等宽字体便于对齐数值。
 */
class DataStreamPanel : public QWidget
{
    Q_OBJECT
public:
    explicit DataStreamPanel(QWidget *parent = nullptr);

    /**
     * @brief 单行扫描步数据条目结构体
     *
     * 封装一次扫描步的全部字段，供 addRow() 使用。
     * 各参数字符串由调用方格式化（保留单位或占位符 "--"）。
     */
    struct Entry {
        int stepIndex = 0;           /**< 扫描步序号，如 245 */
        QString setVoltage;          /**< 设定电压，如 "3.85V" */
        QString readVoltage;         /**< 实测电压，如 "3.82V" */
        QString coilR;               /**< 线圈电阻（该步测得，若无则 "--"） */
        QString contactState;        /**< 触点状态摘要，如 "NC1● NC2○ NC3●" */
        QString pickupV;             /**< 吸合电压（该步若为吸合临界点则填值，否则 "--"） */
        QString releaseV;            /**< 释放电压（该步若为释放临界点则填值，否则 "--"） */
        QString mark;                /**< 标记："PICKUP" / "RELEASE" / "" */
    };

    /** @brief 追加一行扫描步数据到表格底部并自动滚动，超限时移除最早行。
     *  @param e  包含整行数据的 Entry 结构体 */
    void addRow(const Entry &e);

    /** @brief 清空表格所有行。 */
    void clear();

private:
    QTableWidget *m_table = nullptr; /**< 底层 QTableWidget 实例 */
    int m_maxRows = 500;             /**< 最大保留行数，防止内存无限增长 */
};

#endif // DATASTREAMPANEL_H
