#ifndef TASKRECOVERYSTORE_H
#define TASKRECOVERYSTORE_H
#include "model/RelayTestProfile.h"
struct RecoverableTask {
    QString subTaskId;
    QString calibTaskId;
    quint32 taskId = 0;
    int slot = -1;
    int completedRounds = 0;
    int roundOffset = 0;
    RelayTestProfile profile;
};
// 保存完整冻结配置，恢复时绝不重新读取可能已经修改的型号和XML。
class TaskRecoveryStore final {
public:
    static bool loadProfile(const QString &subTaskId, RelayTestProfile *profile);
    static bool save(const QString &subTaskId, const RelayTestProfile &profile);
    static bool load(int slot, quint32 taskId, RecoverableTask *task, QString *error);
    static bool updateProgress(const QString &subTaskId, int completedRounds);
};
#endif
