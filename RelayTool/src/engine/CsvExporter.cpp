#include "CsvExporter.h"
#include <QSaveFile>
#include <QtMath>
#include <cmath>
#include <limits>

bool CsvExporter::writeCsvFile(const QString& path, double t0, double t1, const QVector<int>& channels,
                               const QVector<QVector<QPointF>>& series, int iRefChannel, double rate) {
    Q_UNUSED(iRefChannel); // Power references do not determine physical channel units.
    const int count=channels.size();
    if (count==0 || count>32 || series.size()!=count || !std::isfinite(t0) || !std::isfinite(t1) || t1<t0) return false;
    for (int channel:channels) if(channel<0 || channel>=32) return false;
    QVector<int> index(count,0);
    for(int c=0;c<count;++c) while(index[c]<series[c].size() && series[c][index[c]].x()<t0) ++index[c];
    bool hasData=false;
    for(int c=0;c<count;++c) if(index[c]<series[c].size() && series[c][index[c]].x()<=t1) hasData=true;
    if(!hasData) return false;
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)) return false;
    QByteArray header="Index,Time_s";
    for(int channel:channels) header+=QStringLiteral(",AI%1%2").arg(channel,2,10,QChar('0')).arg(channel>=16?"_A":"_V").toUtf8();
    header+='\n';
    if(file.write(header)!=header.size()) return false;
    while(true) {
        double time=std::numeric_limits<double>::infinity();
        for(int c=0;c<count;++c) if(index[c]<series[c].size()) time=std::min(time,series[c][index[c]].x());
        if(!std::isfinite(time) || time>t1) break;
        QByteArray row=QByteArray::number(rate>0? qRound64(time*rate):qRound64(time))+','+QByteArray::number(time,'f',6);
        for(int c=0;c<count;++c) {
            if(index[c]<series[c].size() && std::abs(series[c][index[c]].x()-time)<1e-9) {
                row+=','+QByteArray::number(series[c][index[c]].y(),'f',6);
                ++index[c];
            } else row+=",nan";
        }
        row+='\n';
        if(file.write(row)!=row.size()) return false;
    }
    return file.commit();
}
