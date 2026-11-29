#ifndef WRITERCRASHHARNESS_H
#define WRITERCRASHHARNESS_H
#include <QSaveFile>
// 仅测试进程使用；不进入产品构建，不连接任何板卡或电源。
inline int runWriterCrashChild() {
    const auto path=qEnvironmentVariable("ACCEPTANCE_WRITER_CHILD_DB"),phase=qEnvironmentVariable("ACCEPTANCE_WRITER_PHASE");
    if(!QStringList{"buffered","sqlite-uncommitted","committed","tail","graceful"}.contains(phase))return 21;
    QString error;if(!Schema::ensureInitialized(path,&error))return 22;
    CalibTask batch;batch.setRelayModel("crash-audit");batch.setOperatorName("acceptance");batch.setCycleCount(296);batch.setStatus("RUNNING");if(!CalibTaskRepo::insert(&batch))return 23;
    SubTask task;task.setCalibTaskId(batch.id());task.setRelaySn("SIMULATED-CRASH-AUDIT");task.setSlot(0);task.setPlannedCycleCount(296);const auto id=SubTaskRepo::insert(&task);if(id.isEmpty())return 24;
    const auto record=[&](int cycle){MeasureRecord r;r.setSubTaskId(id);r.setCycleNo(cycle);r.setItemBit(0);r.setItemName("线圈功率");r.setUnit("W");r.setValue(.8);r.setValid(true);r.setOutcome(TestOutcome::Pass);r.setSlot(0);return r;};
    int accepted=0,committed=0,pending=0;
    std::unique_ptr<MeasurementWriter> writer;
    if(phase=="sqlite-uncommitted") {
        if(!Database::instance()->transaction())return 25;
        for(int i=1;i<=256;++i){auto r=record(i);if(!MeasureRecordRepo::insert(&r))return 26;++accepted;}
        pending=accepted; // SQL语句成功但事务未提交，强退必须全部回滚。
    } else {
        writer=std::make_unique<MeasurementWriter>(path,nullptr,4096,256,600000);
        if(phase!="buffered") {
            for(int i=1;i<=256;++i){if(!writer->enqueue(record(i)))return 27;++accepted;}
            bool done=false,ok=false;writer->afterDrained(id,[&](bool value){done=true;ok=value;});
            QElapsedTimer timer;timer.start();while(!done&&timer.elapsed()<10000){QCoreApplication::processEvents();QThread::msleep(1);}if(!done||!ok)return 28;committed=256;
        }
        if(phase=="buffered"||phase=="tail"||phase=="graceful")for(int i=1;i<=40;++i){if(!writer->enqueue(record(committed+i)))return 29;++accepted;}
        pending=writer->pendingCount();
    }
    QSaveFile ready(path+".ready.json");if(!ready.open(QIODevice::WriteOnly))return 30;
    ready.write(QJsonDocument(QJsonObject{{"phase",phase},{"subTaskId",id},{"accepted",accepted},{"committedBeforeExit",committed},{"pending",pending}}).toJson());if(!ready.commit())return 31;
    if(phase=="graceful"){writer.reset();return 0;}
    return QCoreApplication::exec(); // 由父验收进程TerminateProcess，绝不运行析构排空。
}
#endif
