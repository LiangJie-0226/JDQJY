/** @file TestCaseView.h @brief 案例管理 QML 界面的业务入口。 */
#ifndef TESTCASEVIEW_H
#define TESTCASEVIEW_H

#include <QObject>

class TestCaseService;
class QQuickItem;
class QUrl;

class TestCaseView : public QObject
{
    Q_OBJECT
public:
    explicit TestCaseView(TestCaseService *svc, QQuickItem *page, QObject *parent = nullptr);

public slots:
    void reload();

private slots:
    void search();
    void changePage(int page);
    void editCase(int id);
    void deleteCase(int id);
    void exportXml(int id, const QUrl &url);
    void importXml(int id, const QUrl &url);

private:
    void feedback(const QString &message);

    TestCaseService *m_svc = nullptr;
    QQuickItem *m_view = nullptr;
    int m_page = 1;
};

#endif
