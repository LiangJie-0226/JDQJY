/**
 * @file workbench_report_ui_test.cpp
 * @brief 工作台卡片与共用任务详情弹框的离屏UI回归测试。
 */
#include <QtTest>

#include <QAbstractButton>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>

#include "ui/view/TaskMetricDialog.h"
#include "ui/widget/RelayWorkstationCard.h"

class WorkbenchReportUiTest final : public QObject
{
    Q_OBJECT

private slots:
    void cardUsesConfigurationEntryAndNoReportJump();
    void cardSwitchesToPrototypeSingleLayout();
    void detailUsesOuterScrollAndNoPercentage();
};

void WorkbenchReportUiTest::cardUsesConfigurationEntryAndNoReportJump()
{
    RelayWorkstationCard card(0);
    card.setRelayTypes({QStringLiteral("55.34.9.024.0040"),
                        QStringLiteral("MY4N-02-DC24")});
    card.setRelay(QStringLiteral("55.34.9.024.0040"), QStringLiteral("DC24V"),
                  QStringLiteral("600 Ω"), 4, QStringLiteral("SN-001"),
                  {QStringLiteral("老化试验"), QStringLiteral("步进升压试验")});
    card.setSelection(QStringLiteral("55.34.9.024.0040"), QStringLiteral("老化试验"));

    auto *configuration = card.findChild<QPushButton *>(
        QStringLiteral("WorkstationConfigButton"));
    QVERIFY(configuration != nullptr);
    bool hasSelectedCase = false;
    for (const QLabel *label : card.findChildren<QLabel *>(
             QStringLiteral("WorkstationConfigValue"))) {
        if (label->text() == QStringLiteral("老化试验"))
            hasSelectedCase = true;
    }
    QVERIFY(hasSelectedCase);

    const QList<QPushButton *> buttons = card.findChildren<QPushButton *>();
    for (const QPushButton *button : buttons) {
        QVERIFY2(!button->text().contains(QStringLiteral("查看校验报告")),
                 "工位卡片不应保留报告跳转入口");
    }

    QSignalSpy spy(&card, &RelayWorkstationCard::configurationRequested);
    QTest::mouseClick(configuration, Qt::LeftButton);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.takeFirst().at(0).toInt(), 0);
}

void WorkbenchReportUiTest::cardSwitchesToPrototypeSingleLayout()
{
    RelayWorkstationCard card(1);
    card.setRelayTypes({QStringLiteral("55.34.9.024.0040")});
    card.setRelay(QStringLiteral("55.34.9.024.0040"), QStringLiteral("DC24V"),
                  QStringLiteral("600 Ω"), 2, QStringLiteral("SN-002"),
                  {QStringLiteral("老化试验")});

    card.setExpanded(false);
    QVERIFY(card.findChild<QWidget *>(QStringLiteral("WorkstationModelBar"))->isHidden());
    QVERIFY(card.findChild<QPushButton *>(QStringLiteral("WorkstationProgressButton"))->isHidden());

    card.setExpanded(true);
    QVERIFY(!card.findChild<QWidget *>(QStringLiteral("WorkstationModelBar"))->isHidden());
    QVERIFY(!card.findChild<QLabel *>(QStringLiteral("WorkstationSketchTitle"))->isHidden());
    QVERIFY(!card.findChild<QPushButton *>(QStringLiteral("WorkstationProgressButton"))->isHidden());
    QVERIFY(card.findChild<QLabel *>(QStringLiteral("WorkstationModel"))
                ->text().contains(QStringLiteral("2组转换触点")));
}

void WorkbenchReportUiTest::detailUsesOuterScrollAndNoPercentage()
{
    TaskMetricDialog dialog(nullptr, QString(), true);
    QVERIFY(dialog.windowFlags().testFlag(Qt::FramelessWindowHint));
    QCOMPARE(dialog.size(), QSize(1180, 740));
    QVERIFY(dialog.findChild<QWidget *>(QStringLiteral("TaskDialogTitleBar")) != nullptr);
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("TaskDialogTitleClose")) != nullptr);
    dialog.updateLiveState(3U, 0U, 2U, 500U);

    const QList<QScrollArea *> scrollAreas = dialog.findChildren<QScrollArea *>();
    QCOMPARE(scrollAreas.size(), 1);
    QCOMPARE(scrollAreas.first()->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);

    bool hasRoundStatus = false;
    for (const QLabel *label : dialog.findChildren<QLabel *>()) {
        QVERIFY2(!label->text().contains(QLatin1Char('%')),
                 "任务详情不应显示进度百分比");
        if (label->text() == QStringLiteral("执行中 · 第2轮"))
            hasRoundStatus = true;
    }
    QVERIFY(hasRoundStatus);
}

QTEST_MAIN(WorkbenchReportUiTest)
#include "workbench_report_ui_test.moc"
