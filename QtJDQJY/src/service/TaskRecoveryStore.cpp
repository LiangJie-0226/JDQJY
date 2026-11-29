#include "TaskRecoveryStore.h"
#include "persist/Database.h"
#include <QDataStream>
#include <QIODevice>
#include <QSqlQuery>
#include <QSqlError>
namespace {
QByteArray encode(const RelayTestProfile &p) {
    QByteArray bytes; QDataStream s(&bytes, QIODevice::WriteOnly); s.setVersion(QDataStream::Qt_6_0);
    s << quint32(1) << p.templateId << p.templateCode << p.templateName << p.testCaseId
      << p.testCaseName << p.testCaseVersion << p.dutSerial << p.contactGroups
      << p.enabledMetricMask << p.requiredMetricMask;
    const auto &c=p.caseRule;
    s << quint8(c.mode) << c.startVoltageMv << c.maxVoltageMv << c.stepVoltageMv << c.ratedVoltageMv
      << c.currentLimitUa << c.stableTimeMs << c.energizeTimeMs << c.deenergizeTimeMs
      << c.actionTimeoutMs << c.cycleCount << c.cycleDelayMs << c.metricMask;
    const auto &w=p.workflow;
    s << w.mode << w.hasCycle << w.cycleCountSource << w.cycleFirstOrder << w.cycleLastOrder << quint32(w.steps.size());
    for (const auto &v:w.steps) s << v.order << v.code << v.owner << v.state << v.inCycle << v.action << v.parameters;
    s << quint32(p.metrics.size());
    for (const auto &v:p.metrics) s << v.linkId << v.itemBit << v.name << v.channel << v.unit << v.description
        << v.hasMin << v.hasMax << v.minValue << v.maxValue << v.required;
    return s.status()==QDataStream::Ok ? bytes : QByteArray();
}
bool decode(const QByteArray &bytes, RelayTestProfile *p) {
    if (bytes.isEmpty() || bytes.size()>1024*1024) return false;
    QDataStream s(bytes); s.setVersion(QDataStream::Qt_6_0); quint32 version=0,count=0; quint8 mode=0;
    s >> version; if (version!=1) return false;
    s >> p->templateId >> p->templateCode >> p->templateName >> p->testCaseId
      >> p->testCaseName >> p->testCaseVersion >> p->dutSerial >> p->contactGroups
      >> p->enabledMetricMask >> p->requiredMetricMask;
    auto &c=p->caseRule;
    s >> mode >> c.startVoltageMv >> c.maxVoltageMv >> c.stepVoltageMv >> c.ratedVoltageMv
      >> c.currentLimitUa >> c.stableTimeMs >> c.energizeTimeMs >> c.deenergizeTimeMs
      >> c.actionTimeoutMs >> c.cycleCount >> c.cycleDelayMs >> c.metricMask;
    if (mode<1 || mode>3 || !c.cycleCount) return false;
    c.mode=RelayCaseRule::Mode(mode);
    auto &w=p->workflow;
    s >> w.mode >> w.hasCycle >> w.cycleCountSource >> w.cycleFirstOrder >> w.cycleLastOrder >> count;
    if (count>128) return false;
    for (quint32 i=0;i<count;++i) { RelayWorkflowStep v;
        s >> v.order >> v.code >> v.owner >> v.state >> v.inCycle >> v.action >> v.parameters; w.steps.append(v); }
    s >> count; if (count>128) return false;
    for (quint32 i=0;i<count;++i) { RelayMetricRule v;
        s >> v.linkId >> v.itemBit >> v.name >> v.channel >> v.unit >> v.description
          >> v.hasMin >> v.hasMax >> v.minValue >> v.maxValue >> v.required; p->metrics.append(v); }
    return s.status()==QDataStream::Ok && s.atEnd() && p->isValid();
}
}
bool TaskRecoveryStore::loadProfile(const QString &id, RelayTestProfile *profile) {
    auto q=Database::instance()->prepare("SELECT profile FROM task_execution_snapshot WHERE sub_task_id=?");
    q.addBindValue(id); if(!q.exec() || !q.next()) return false;
    RelayTestProfile result; if(!decode(q.value(0).toByteArray(),&result)) return false;
    if(profile)*profile=result;
    return true;
}
bool TaskRecoveryStore::save(const QString &id, const RelayTestProfile &profile) {
    const auto bytes=encode(profile); if (bytes.isEmpty()) return false;
    auto q=Database::instance()->prepare("INSERT INTO task_execution_snapshot(sub_task_id,profile) VALUES(?,?)");
    q.addBindValue(id); q.addBindValue(bytes); return q.exec();
}
bool TaskRecoveryStore::load(int slot, quint32 taskId, RecoverableTask *out, QString *error) {
    auto q=Database::instance()->prepare(
        "SELECT st.sub_task_id,st.calib_task_id,st.planned_cycle_count,x.profile,x.completed_rounds,COALESCE(o.rounds,0) "
        "FROM sub_task st JOIN task_execution_snapshot x ON x.sub_task_id=st.sub_task_id "
        "LEFT JOIN task_resume_offset o ON o.sub_task_id=st.sub_task_id "
        "WHERE st.slot=? AND st.protocol_task_id=? AND st.result='PENDING'");
    q.addBindValue(slot); q.addBindValue(taskId);
    if (!q.exec()) { if(error)*error=q.lastError().text(); return false; }
    if (!q.next()) { if(error)*error=QStringLiteral("没有匹配的未完成任务快照"); return false; }
    RecoverableTask result; result.slot=slot; result.taskId=taskId;
    result.subTaskId=q.value(0).toString(); result.calibTaskId=q.value(1).toString();
    if (!decode(q.value(3).toByteArray(), &result.profile)
        || result.profile.caseRule.cycleCount!=q.value(2).toInt()) {
        if(error)*error=QStringLiteral("任务冻结快照损坏或版本不支持，禁止接管");
        return false;
    }
    result.completedRounds=qBound(0,q.value(4).toInt(),int(result.profile.caseRule.cycleCount));
    result.roundOffset=qBound(0,q.value(5).toInt(),result.completedRounds);
    if(q.next()) { if(error)*error=QStringLiteral("任务身份重复，禁止接管"); return false; }
    if(out)*out=result;
    return true;
}
bool TaskRecoveryStore::updateProgress(const QString &id, int rounds) {
    auto q=Database::instance()->prepare("UPDATE task_execution_snapshot SET completed_rounds=MAX(completed_rounds,?) WHERE sub_task_id=?");
    q.addBindValue(rounds); q.addBindValue(id); return q.exec();
}
