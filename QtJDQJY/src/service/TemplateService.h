/**
 * @file TemplateService.h
 * @brief 型号库业务服务。
 *
 * Author : LiangJie
 * Created: 2026-04-29
 * Updated: 2026-05-07  接口改为 TemplateItemConfig（中间表配置模型）
 *
 * 在 TemplateRepo 之上做一层薄封装，便于将来增加缓存、校验、
 * 主从同步等横切关注点。
 */
#ifndef TEMPLATESERVICE_H
#define TEMPLATESERVICE_H

#include <QObject>
#include <QList>
#include <QMap>
#include <QString>
struct TemplateCaseMetricSelection;

class RelayTemplate;
class TemplateItem;
class TemplateItemConfig;
class TestCase;

/**
 * @brief 型号库业务服务。
 *
 * 在 TemplateRepo 之上做一层薄封装：分页查询、指标配置中间表、
 * 关联案例管理，并在增删改成功后发射 templatesChanged 通知 UI 刷新。
 */
class TemplateService : public QObject
{
    Q_OBJECT
public:
    explicit TemplateService(QObject *parent = nullptr);

    // ===== 主表 CRUD（直接转发到 Repo，成功后发 templatesChanged） =====
    /** @brief 新增型号，成功后发射 templatesChanged。 */
    bool addTemplate(RelayTemplate *t);
    /** @brief 更新型号，成功后发射 templatesChanged。 */
    bool updateTemplate(RelayTemplate *t);
    /** @brief 原子保存型号与全部子项，失败时返回可显示的错误。 */
    bool saveConfiguration(RelayTemplate *model, bool creating,
        const QList<TemplateItemConfig *> &items,
        const QMap<int, QList<TemplateCaseMetricSelection>> &cases, QString *error);
    /** @brief 删除指定型号，成功后发射 templatesChanged。 */
    bool deleteTemplate(int id, QString *errorText = nullptr);
    /** @brief 按主键取单条型号记录。 */
    RelayTemplate *getTemplate(int id, QObject *parent = nullptr);

    // ===== 分页查询（带过滤器；page 从 1 开始） =====
    /** @brief 带关键词和电压类别的分页查询。 */
    QList<RelayTemplate *> pageFiltered(const QString &keyword,
        const QString &voltageType, int contactGroups,
        int page, int pageSize, QObject *parent = nullptr);
    /** @brief 同条件下的总记录数。 */
    int totalCountFiltered(const QString &keyword, const QString &voltageType, int contactGroups);

    // ===== 指标配置中间表 =====
    /**
     * @brief 查询某型号的全部指标配置行。
     * @param templateId 型号主键。
     * @param parent     返回对象所有者。
     * @return 指标配置行列表（JOIN template_item 获取名称/单位，按 item_bit, channel 升序）。
     */
    QList<TemplateItemConfig *> templateItemConfigs(int templateId, QObject *parent = nullptr);

    /**
     * @brief 全量替换指标配置行（事务），成功后发出 templatesChanged。
     * @param templateId 型号主键。
     * @param items      新指标配置行列表。
     * @return 保存成功返回 true。
     */
    bool saveTemplateItemConfigs(int templateId, const QList<TemplateItemConfig *> &items);

    // ===== 关联案例 =====
    /** @brief 查询型号关联的案例主键列表。 */
    QList<int> linkedCaseIds(int templateId);
    /** @brief 全量替换型号关联的案例列表。 */
    bool       saveLinkedCases(int templateId, const QList<int> &caseIds);
    /** @brief 查询型号—案例—指标的三元选择记录。 */
    QList<TemplateCaseMetricSelection> caseMetricSelections(int templateId, int caseId);
    /** @brief 全量替换型号—案例下的指标选择。 */
    bool saveCaseMetricSelections(
        int templateId, int caseId,
        const QList<TemplateCaseMetricSelection> &selections);

    // ===== 字典/候选数据（型号编辑对话框用，UI 不直接访问 Repo） =====
    /** @brief 全部指标基础定义（template_item 字典表）。 */
    QList<TemplateItem *> itemDefs(QObject *parent = nullptr);
    /** @brief 全部测试案例（不分页，用于关联案例候选）。 */
    QList<TestCase *> allTestCases(QObject *parent = nullptr);

signals:
    /** @brief 型号被增删改后发出，供 UI 主动刷新。 */
    void templatesChanged();
};

#endif // TEMPLATESERVICE_H
