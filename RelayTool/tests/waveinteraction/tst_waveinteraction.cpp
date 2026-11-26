#include <QtTest>
#include <QPainter>
#include <QFontDatabase>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QTemporaryDir>
#include <QFile>
#include "WaveformView.h"
class TestWaveInteraction : public QObject {
    Q_OBJECT
    static QVector<double> data(std::initializer_list<double> values) {
        QVector<double> b(int(values.size()) * 32, 0.0); int i=0;
        for (double v: values) { for(int ch=0; ch<32; ++ch) b[i*32+ch]=v; ++i; }
        return b;
    }
    static void setup(WaveformView& w) { w.setWidth(800); w.setHeight(400); }
private slots:
    void milliampSignalsUseReadableCurrentScale() {
        WaveformView w; setup(w);w.setChannelEnabled(16,true);w.setCalibration(16,1,0);
        QVector<double> values(64,0);values[16]=-0.001;values[48]=0.001;w.appendBlock(0,100,values);
        double lo,hi;w.valueRangeA(lo,hi);QVERIFY(lo<-.001 && hi>.001);QVERIFY(hi<.01);
        QCOMPARE(w.currentDisplayFactor(),1000.0);QCOMPARE(w.currentDisplayUnit(),QString("mA"));
        values[16]=-2;values[48]=2;w.appendBlock(2,100,values);w.valueRangeA(lo,hi);QVERIFY(hi>2);QCOMPARE(w.currentDisplayUnit(),QString("A"));
    }
    void initTestCase() { QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc"); }
    void spectrumShowsAllVisibleChannelsIndependently() {
        WaveformView w; setup(w); w.setHeight(600); w.setChannelEnabled(25,true); w.setChannelEnabled(28,true);
        for(int ch : {0,25,28}) w.setCalibration(ch,1,0);
        QVector<double> samples(1024*32,0);
        for(int row=0;row<1024;++row) { const double t=row/1024.0; samples[row*32]=2*std::sin(2*M_PI*50*t); samples[row*32+25]=4*std::sin(2*M_PI*100*t); samples[row*32+28]=6*std::sin(2*M_PI*150*t); }
        w.appendBlock(0,1024,samples); w.setSpectrumMode(true);
        auto render=[&] { QImage image(800,600,QImage::Format_ARGB32_Premultiplied); image.fill(Qt::transparent); QPainter painter(&image); w.paint(&painter); painter.end(); return image; };
        render(); QCOMPARE(w.spectrumTraces_.size(),size_t(3));
        for(int i=0;i<3;++i) { const auto& trace=w.spectrumTraces_[i]; QVERIFY(std::abs(trace.f0-50*(i+1))<1); QVERIFY(std::abs(trace.rms-2*(i+1)/std::sqrt(2.0))<0.02); QCOMPARE(trace.n,1024); }
        QVERIFY(std::abs(w.spectrumF0()-50.0)<0.01);
        w.setFrozen(true); render();
        const auto hit=w.legendRects_[w.legendChannels_.indexOf(25)].center();
        QMouseEvent event(QEvent::MouseButtonPress,hit,hit,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier); w.mousePressEvent(&event);
        render(); QCOMPARE(w.spectrumTraces_.size(),size_t(2)); QCOMPARE(w.spectrumTraces_[1].channel,28);
        w.appendBlock(1024,1024,QVector<double>(1024*32,0)); w.specTimer_.invalidate(); render(); QVERIFY(std::abs(w.spectrumTraces_[1].f0-150.0)<0.01);
        w.hidden_[25]=false; w.specTimer_.invalidate(); render().save(QCoreApplication::applicationDirPath()+"/spectrum-multiple.png");
    }
    void legendTogglesCurveWithoutDiscardingSamples() {
        WaveformView w; setup(w); w.setChannelEnabled(25,true); w.appendBlock(0,100,data({1,2,3})); w.setFrozen(true);
        auto render=[&] { QImage image(800,400,QImage::Format_ARGB32_Premultiplied); image.fill(Qt::transparent); QPainter painter(&image); w.paint(&painter); };
        render(); const int index=w.legendChannels_.indexOf(25); QVERIFY(index>=0);
        const auto hit=w.legendRects_[index].center(); const auto series=w.series_[25].toVector(); const auto frozen=w.frozenSeries_[25].toVector();
        auto click=[&] { QMouseEvent event(QEvent::MouseButtonPress,hit,hit,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier); w.mousePressEvent(&event); QVERIFY(event.isAccepted()); render(); };
        click(); QVERIFY(w.hidden_[25]); QVERIFY(w.channelEnabled(25)); QVERIFY(w.legendChannels_.contains(25));
        QCOMPARE(w.series_[25].toVector(),series); QCOMPARE(w.frozenSeries_[25].toVector(),frozen);
        click(); QVERIFY(!w.hidden_[25]); QCOMPARE(w.frozenSeries_[25].toVector(),frozen);
        click(); w.setChannelEnabled(25,false); w.setChannelEnabled(25,true); QVERIFY(!w.hidden_[25]);
    }
    void mixedChannelsEnableAxisWithoutPowerReferences() {
        WaveformView w; setup(w); const auto single=w.plotRect();
        QVERIFY(!w.anyCurrentAxis());
        double low,high; w.valueRangeA(low,high); QVERIFY(std::isfinite(low)&&std::isfinite(high));
        w.setChannelEnabled(25,true); w.setChannelEnabled(28,true);
        QCOMPARE(w.iRef_,-1); QVERIFY(w.anyCurrentAxis()); QVERIFY(w.plotRect().right()<single.right());
        w.setCalibration(25,10,2); w.setCalibration(28,20,-3);
        w.valueRangeA(low,high); QCOMPARE(low,-213.0); QCOMPARE(high,207.0);
        QVector<double> block(64,0); block[0]=1; block[32]=3; block[25]=1; block[57]=2; block[28]=-1; block[60]=-2;
        w.appendBlock(0,100,block); w.autoScaleY();
        QVERIFY(w.yLoV_>0 && w.yHiV_<4); QVERIFY(w.yLoA_<-43 && w.yHiA_>22);
        w.setChannelEnabled(25,false); QVERIFY(w.anyCurrentAxis());
        w.setChannelEnabled(28,false); QVERIFY(!w.anyCurrentAxis()); QCOMPARE(w.plotRect(),single);
    }
    void currentCurvesUseRightScale() {
        WaveformView w; setup(w); w.setChannelEnabled(25,true); w.setChannelEnabled(28,true);
        w.yAuto_=false; w.yLoV_=-10; w.yHiV_=10; w.yLoA_=-100; w.yHiA_=100; w.windowSeconds_=1;
        QVector<double> block(64,0); block[25]=block[57]=50; block[28]=block[60]=-50;
        w.appendBlock(0,2,block);
        QImage image(800,400,QImage::Format_ARGB32_Premultiplied); image.fill(Qt::transparent); QPainter painter(&image); w.paint(&painter); painter.end();
        const auto plot=w.plotRect();
        for(int ch : {25,28}) {
            const int y=qRound(plot.top()+plot.height()*(ch==25?0.25:0.75));
            const QColor expected=w.channelColor(ch); bool found=false;
            for(int dy=-2;dy<=2;++dy) { const QColor pixel=image.pixelColor(200,y+dy); if(qAbs(pixel.red()-expected.red())+qAbs(pixel.green()-expected.green())+qAbs(pixel.blue()-expected.blue())<50) found=true; }
            QVERIFY2(found,"Current curve must use the right-hand ampere scale");
        }
    }
    void currentOnlyAxisDoesNotNeedReference() {
        WaveformView w; setup(w); w.setChannelEnabled(0,false); w.setChannelEnabled(16,true);
        QVERIFY(w.anyCurrentAxis()); w.appendBlock(0,100,data({1,2})); w.autoScaleY();
        QVERIFY(w.yLoA_<1 && w.yHiA_>2);
    }
    void liveDragKeepsOriginalTimeAnchor() {
        WaveformView w; setup(w); w.appendBlock(0,100,data({1,2}));
        QMouseEvent press(QEvent::MouseButtonPress,QPointF(200,100),QPointF(200,100),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        w.mousePressEvent(&press); w.appendBlock(10000,100,data({1,2}));
        QMouseEvent move(QEvent::MouseMove,QPointF(210,100),QPointF(210,100),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
        w.mouseMoveEvent(&move); QVERIFY(w.viewT1_<31);
    }
    void replayDoesNotApplyCalibrationTwice() {
        WaveformView w; setup(w); w.setCalibration(0,2,3); w.replayValues_=true;
        w.appendBlock(0,100,data({5,5})); QCOMPARE(w.series_[0].last().y(),5.0);
        w.replayValues_=false; w.appendBlock(2,100,data({5})); QCOMPARE(w.series_[0].last().y(),13.0);
    }
    void exportDoesNotDependOnFirstChannelHavingData() {
        QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/wave-export-XXXXXX");
        const QString name=dir.filePath("union.csv");
        QVERIFY(CsvExporter::writeCsvFile(name,0,1,{0,3},{{},{{0,4},{0.1,5}}},-1,10));
        QFile f(name); QVERIFY(f.open(QIODevice::ReadOnly)); const auto rows=f.readAll().trimmed().split('\n');
        QCOMPARE(rows.size(),3); QVERIFY(rows[1].endsWith(",nan,4.000000"));
    }
    void referenceValidationAndHistory() {
        WaveformView w; setup(w); w.setChannelEnabled(1,true); w.appendBlock(0,100,data({1,2}));
        w.setRefs(32,99); QCOMPARE(w.vRef_,-1); QCOMPARE(w.iRef_,-1);
        w.setRefs(0,1); QCOMPARE(w.series_[1].size(),2);
        w.setRefs(0,0); QCOMPARE(w.iRef_,-1);
        QVERIFY(w.setChannelEnabled(1,false)); QVERIFY(w.setChannelEnabled(1,false));
        QVERIFY(!w.setChannelEnabled(-1,true));
    }
    void primaryChannelTracksChanges() {
        WaveformView w; QSignalSpy changed(&w,&WaveformView::mainChannelChanged);
        w.setChannelEnabled(2,true); w.setMainChannel(2); QCOMPARE(changed.count(),1);
        w.setChannelEnabled(2,false); QCOMPARE(w.mainChannel(),0); QCOMPARE(changed.count(),2);
        w.setChannelEnabled(0,false); w.setChannelEnabled(5,true); QCOMPARE(w.mainChannel(),5);
    }
    void grabCancellationStopsDragging() {
        WaveformView w; w.dragging_=true; w.draggingCursor_=0; w.mouseUngrabEvent();
        QVERIFY(!w.dragging_); QCOMPARE(w.draggingCursor_,-1);
    }
    void extremeZoomStaysFinite() {
        WaveformView w; setup(w);
        for(int i=0;i<3000;++i) w.zoomOut();
        double a,b; w.timeRange(a,b); QVERIFY(std::isfinite(a)&&std::isfinite(b)); QVERIFY(b-a<=3600.0001);
        for(int i=0;i<3000;++i) w.zoomIn();
        w.timeRange(a,b); QVERIFY(b-a>=0.000099);
    }
    void frozenExportSurvivesRetention() {
        WaveformView w; setup(w); w.appendBlock(0,100,data({2,2,2})); w.setFrozen(true);
        w.appendBlock(10000,100,data({8,8,8}));
        QCOMPARE(w.frozenSeries_[0].first().y(),2.0);
        QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/wave-export-XXXXXX"); const QString name=dir.filePath("frozen.csv");
        QVERIFY(w.exportCsv(QUrl::fromLocalFile(name))); QFile file(name); QVERIFY(file.open(QIODevice::ReadOnly));
        const auto lines=file.readAll().trimmed().split('\n'); QCOMPARE(lines.size(),4); QVERIFY(lines[1].contains("2.000000"));
        w.setFrozen(false); QVERIFY(w.frozenSeries_[0].isEmpty());
    }
    void backgroundTrendContinuesWhileFrozen() {
        WaveformView w; setup(w); w.appendBlock(0,100,data({2,2,2})); w.setFrozen(true);
        w.appendBlock(200,100,data({8,8,8})); QCOMPARE(w.trend_.last(0),8.0);
    }
    void closingDuringExportCompletesSafely() {
        QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/wave-export-XXXXXX"); const QString name=dir.filePath("async.csv");
        { WaveformView w; setup(w); w.appendBlock(0,100,data({1,2,3})); w.exportCsvAsync(QUrl::fromLocalFile(name)); }
        QVERIFY(QFile::exists(name));
    }
    void zeroWheelAndMarginWheelIgnored() {
        WaveformView w; setup(w);
        QWheelEvent zero(QPointF(100,100),QPointF(100,100),QPoint(),QPoint(),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        w.wheelEvent(&zero); QVERIFY(w.follow_);
        QWheelEvent margin(QPointF(1,1),QPointF(1,1),QPoint(),QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        w.wheelEvent(&margin); QVERIFY(w.follow_);
    }
    void singleSampleHasFiniteRange() {
        WaveformView w; setup(w); w.appendBlock(0, 100, data({1}));
        double a,b; w.timeRange(a,b); QVERIFY(b>a); QVERIFY(std::isfinite(w.timeAt(100)));
    }
    void clearResetsOldInteraction() {
        WaveformView w; setup(w); w.appendBlock(1000,100,data({1,2}));
        w.setFrozen(true); w.dragging_=true; w.clear();
        QVERIFY(!w.frozen()); QVERIFY(w.follow_); QVERIFY(!w.dragging_); QCOMPARE(w.lastRaw(0),0.0);
    }
    void singleTriggerDisarms() {
        WaveformView w; setup(w); w.armTrigger(0,0,25);
        QSignalSpy hit(&w,&WaveformView::triggerFired); w.appendBlock(0,100,data({-1,1}));
        QCOMPARE(hit.count(),1); QVERIFY(!w.triggerArmed());
    }
    void autoTriggerRearms() {
        WaveformView w; setup(w); w.setTriggerAuto(true); w.armTrigger(0,0,25);
        w.appendBlock(0,100,data({-1,1})); QVERIFY(w.triggerArmed());
    }
    void triggerUsesEachAdjacentPair() {
        WaveformView w; setup(w); w.armTrigger(0,0,25);
        QSignalSpy hit(&w,&WaveformView::triggerFired); w.appendBlock(0,100,data({1,-1,1}));
        QCOMPARE(hit.count(),1);
    }
    void windowSelectionExitsManualZoom() {
        WaveformView w; setup(w); w.appendBlock(0,100,data({1,1,1})); w.zoomIn();
        QVERIFY(!w.follow_); w.setWindowSeconds(5); QVERIFY(w.follow_);
    }
    void visibleStatsDisableTrend() {
        WaveformView w; w.setTrendMode(true); w.setStatsWindow(0); QVERIFY(!w.trendMode());
        w.setTrendMode(true); QVERIFY(!w.trendMode());
    }
    void emptyAutoscaleKeepsRange() { WaveformView w; w.autoScaleY(); QVERIFY(w.yAuto_); }
    void clickingOutsidePlotDoesNotPan() {
        WaveformView w; setup(w);
        QMouseEvent e(QEvent::MouseButtonPress,QPointF(1,1),QPointF(1,1),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        w.mousePressEvent(&e); QVERIFY(!w.dragging_);
    }
    void blankStatisticsDontShowOldValues() {
        WaveformView w; setup(w); w.appendBlock(0,100,data({3,3,3})); w.recomputeStats();
        w.setStatsWindow(0); w.follow_=false; w.viewT0_=50; w.viewT1_=51; w.recomputeStats();
        QCOMPARE(w.mN_,qint64(0)); QCOMPARE(w.mMean_,0.0); QCOMPARE(w.mMin_,0.0);
    }
    void frozenMeasurementsKeepSnapshot() {
        WaveformView w; setup(w); w.appendBlock(0,100,data({2,2,2})); w.setFrozen(true);
        w.appendBlock(1000,100,data({8,8,8})); w.recomputeStats(); QCOMPARE(w.mMean_,2.0);
    }
    void invalidNumericArgumentsRejected() {
        WaveformView w; w.setRange(qQNaN()); QVERIFY(std::isfinite(w.range()));
        w.setWindowSeconds(qInf()); QVERIFY(std::isfinite(w.windowSeconds()));
        w.setStatsWindow(qQNaN()); QVERIFY(std::isfinite(w.statsWindow()));
    }
    void renderingPreservesNarrowSpikes() {
        WaveformView w; setup(w); w.setWindowSeconds(1);
        QVector<double> block(10000*32,0); block[5000*32]=8;
        w.appendBlock(0,10000,block);
        QImage image(800,400,QImage::Format_ARGB32); image.fill(Qt::black);
        QPainter p(&image); w.paint(&p); p.end();
        const QRectF plot=w.plotRect(); int found=0;
        for(int x=int(plot.center().x())-4;x<=int(plot.center().x())+4;++x)
            for(int y=int(plot.top())+5;y<int(plot.center().y())-40;++y) {
                const QColor c=image.pixelColor(x,y); if(c.green()>150 && c.red()<60) ++found;
            }
        QVERIFY(found>0);
    }
};
QTEST_MAIN(TestWaveInteraction)
#include "tst_waveinteraction.moc"
