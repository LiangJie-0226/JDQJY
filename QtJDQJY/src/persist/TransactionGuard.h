/**
 * @file TransactionGuard.h
 * @brief 数据库事务 RAII 守卫：构造时开启事务，析构时自动回滚（若未显式提交）。
 *
 * 使用示例：
 * @code
 *   auto *db = Database::instance();
 *   TransactionGuard tx(db);
 *   if (!tx) return false;       // 事务开启失败
 *   // ... 执行若干数据库操作 ...
 *   if (someCondition)
 *       return false;            // tx 析构时自动 rollback()
 *   return tx.commit();         // 提交事务
 * @endcode
 */
#ifndef TRANSACTIONGUARD_H
#define TRANSACTIONGUARD_H

class Database;

class TransactionGuard
{
public:
    /**
     * @brief 构造事务守卫，尝试在 db 上开启事务。
     * @param db Database 单例指针（不可为空）。
     */
    explicit TransactionGuard(Database *db);

    /** @brief 析构时自动回滚（若未显式 commit）。 */
    ~TransactionGuard();

    /** @brief 事务是否成功开启。 */
    bool active() const { return m_active; }
    explicit operator bool() const { return m_active; }

    /**
     * @brief 提交事务（仅可在事务开启且未提交时调用）。
     * @return 提交成功返回 true。
     */
    bool commit();

    /**
     * @brief 显式回滚事务（仅可在事务开启且未提交时调用，析构时不再重复回滚）。
     * @return 回滚成功返回 true。
     */
    bool rollback();

    TransactionGuard(const TransactionGuard &) = delete;
    TransactionGuard &operator=(const TransactionGuard &) = delete;

private:
    Database *m_db = nullptr;
    bool m_active = false;   ///< 是否已经成功开启事务。
    bool m_finished = false; ///< 是否已经成功提交或回滚，防止重复结束事务。
};

#endif // TRANSACTIONGUARD_H
