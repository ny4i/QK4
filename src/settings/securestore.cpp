#include "securestore.h"

std::optional<QString> FakeSecureStore::retrieve(const QString &account) {
    if (!m_values.contains(account))
        return std::nullopt;
    return m_values.value(account);
}

bool FakeSecureStore::store(const QString &account, const QString &secret) {
    m_values.insert(account, secret);
    return true;
}

bool FakeSecureStore::remove(const QString &account) {
    m_values.remove(account);
    return true;
}
