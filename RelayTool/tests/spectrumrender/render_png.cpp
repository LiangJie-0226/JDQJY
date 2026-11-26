// 频谱修复的像素级验证（测试计划 §3）：离屏直接调用 WaveformView::paint() 渲染到 QImage，
// 导出频谱/波形两张 PNG。paint() 的 window() 访问均有空值保护，无需真实窗口。
// 用法：render_png.exe <输出目录>   （生成 spectrum.png 与 waveform.png）
#include <QGuiApplication>
#include <QPainter>
#include <QImage>
#include <QFileInfo>
#include <cmath>
#include "WaveformView.h"

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QPA_FONTDIR", "C:/Windows/Fonts"); // 离屏平台默认找不到字体目录，指向系统字体
    QGuiApplication app(argc, argv);
    const QString outDir = app.arguments().value(1, QStringLiteral("."));

    WaveformView wave;
    wave.setWidth(1000);
    wave.setHeight(600);
    wave.setChannelEnabled(0, true);
    wave.setMainChannel(0);
    wave.setStatsWindow(1.0);

    // 演示信号：100Hz 正弦 ±10V，1s 统计窗 @10240S/s（与单元测试同口径）
    const double rate = 10240.0;
    const qint64 total = qint64(5.0 * rate);
    QVector<double> block(1024 * 32, 0.0);
    for (qint64 first = 0; first < total; first += 1024) {
        const int rows = int(qMin<qint64>(1024, total - first));
        for (int r = 0; r < rows; ++r)
            block[size_t(r) * 32 + 0] = 10.0 * std::sin(2 * M_PI * 100.0 * (first + r) / rate);
        wave.appendBlock(quint64(first), rate, block);
    }

    const auto render = [&](const QString& path) {
        QImage img(1000, 600, QImage::Format_ARGB32_Premultiplied);
        QPainter p(&img);
        wave.paint(&p);
        p.end();
        img.save(path);
        qInfo("%s %dx%d", qPrintable(QFileInfo(path).fileName()), img.width(), img.height());
    };

    wave.setSpectrumMode(true);   // 1) 频谱模式（验证：X轴=频率、无时间轴叠加）
    render(outDir + QStringLiteral("/spectrum.png"));
    wave.setSpectrumMode(false);  // 2) 波形模式（回归验证：时间轴仍正常显示）
    render(outDir + QStringLiteral("/waveform.png"));
    return 0;
}
