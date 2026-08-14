/**
 * @file TransactionGuard.cpp
 * @brief 数据库事务 RAII 守卫实现。
 */
#include "TransactionGuard.h"
#include "Database.h"

TransactionGuard::TransactionGuard(Database *db)
    : m_db(db)
    , m_active(db && db->transaction())
{
}

TransactionGuard::~TransactionGuard()
{
    if (m_active && !m_finished)
        m_db->rollback();
}

bool TransactionGuard::commit()
{
    if (!m_active || m_finished)
        return false;
    if (!m_db->commit())
        return false;
    m_finished = true;
    return true;
}

bool TransactionGuard::rollback()
{
    if (!m_active || m_finished)
        return false;
    if (!m_db->rollback())
        return false;
    m_finished = true;
    return true;
}
