#include <QtTest>
#include <QTemporaryDir>
#include "engine/CsvExporter.h"
#include "engine/RingBuffer.h"

/** CSV导出单元测试：表头/时间窗过滤/电流列后缀/换行符/ASCII表头/大数据量。 */
class TestCsvExport : public QObject {
    Q_OBJECT
private slots:
    void multipleCurrentColumnsDoNotDependOnPowerReference() {
        QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/csvexport-XXXXXX");
        const auto path=dir.filePath("mixed.csv");
        QVERIFY(CsvExporter::writeCsvFile(path,0,1,{0,25,28},{{{0,1}},{{0,.001}},{{0,.002}}},-1,100));
        QFile file(path);QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readLine(),QByteArray("Index,Time_s,AI00_V,AI25_A,AI28_A\n"));
    }
    void headerRowsAndWindow() {
        QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/csvexport-XXXXXX");
        const QString path = dir.filePath("t.csv");
        const double rate = 1000.0;
        QVector<QPointF> s0, s1;
        for (int i = 0; i < 100; ++i) {
            s0.append(QPointF(i / rate, i * 0.1));
            s1.append(QPointF(i / rate, -i * 0.1));
        }
        QVERIFY(CsvExporter::writeCsvFile(path, 0.02, 0.05, {0, 1}, {s0, s1}, -1, rate));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly | QIODevice::Text));
        const QStringList lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QCOMPARE(lines.first(), QStringLiteral("Index,Time_s,AI00_V,AI01_V"));
        QCOMPARE(lines.size(), 1 + 31); // 表头 + 0.02~0.05s（含端点31点）
        const QStringList r1 = lines.at(1).split(QLatin1Char(','));
        QCOMPARE(r1.at(0).toLongLong(), 20);
        QCOMPARE(r1.at(1).toDouble(), 0.02);
    }

    void currentChannelSuffix() { // 电流基准列 _A，其余 _V
        QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/csvexport-XXXXXX");
        const QString path = dir.filePath("a.csv");
        QVector<QPointF> s0{{0.0, 1.0}}, s16{{0.0, 2.0}};
        QVERIFY(CsvExporter::writeCsvFile(path, 0, 1, {0, 16}, {s0, s16}, 16, 100.0));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(f.readLine()), QStringLiteral("Index,Time_s,AI00_V,AI16_A\n"));
    }

    void byteLevelChecks() { // 换行恒 \n；表头纯ASCII
        QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/csvexport-XXXXXX");
        const QString path = dir.filePath("b.csv");
        QVector<QPointF> s0{{0.0, 1.5}};
        QVERIFY(CsvExporter::writeCsvFile(path, 0, 1, {0}, {s0}, -1, 100.0));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray raw = f.readAll();
        QVERIFY(!raw.contains('\r'));
        const QByteArray header = raw.left(raw.indexOf('\n'));
        for (char ch : header)
            QVERIFY(ch >= 0x20 && ch <= 0x7e);
    }

    void ringBufferLargeExport() { // 回放规模：RingBuffer→toVector→导出全量
        RingBuffer<QPointF> r;
        const double rate = 1024.0;
        for (int i = 0; i < 8192; ++i)
            r.append(QPointF(i / rate, 5.0));
        QCOMPARE(r.size(), 8192);
        const QVector<QPointF> v = r.toVector();
        QCOMPARE(v.size(), 8192);
        QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/csvexport-XXXXXX");
        const QString path = dir.filePath("big.csv");
        QVERIFY(CsvExporter::writeCsvFile(path, 0, 8.1, {0}, {v}, -1, 1024.0));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QStringList lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QCOMPARE(lines.size(), 1 + 8192);
    }
};

QTEST_MAIN(TestCsvExport)
#include "tst_csvexport.moc"
