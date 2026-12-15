#include "securestore.h"

#include <QEventLoop>
#include <QObject>
#include <qtkeychain/keychain.h>

QtKeychainSecureStore::QtKeychainSecureStore(QString service) : m_service(std::move(service)) {}

std::optional<QString> QtKeychainSecureStore::retrieve(const QString &account) {
    QKeychain::ReadPasswordJob job(m_service);
    job.setAutoDelete(false); // stack object - QtKeychain must never delete it itself
    job.setKey(account);
    QEventLoop loop;
    QObject::connect(&job, &QKeychain::Job::finished, &loop, &QEventLoop::quit);
    job.start();
    loop.exec();

    if (job.error() == QKeychain::NoError)
        return job.textData();
    if (job.error() == QKeychain::EntryNotFound)
        return std::nullopt;
    // Keychain unavailable this run: whatever this process already wrote, if anything.
    if (m_sessionFallback.contains(account))
        return m_sessionFallback.value(account);
    return std::nullopt;
}

bool QtKeychainSecureStore::store(const QString &account, const QString &secret) {
    // Kept even on success, so a keychain outage LATER this run still returns the value
    // this process itself just set.
    m_sessionFallback.insert(account, secret);

    QKeychain::WritePasswordJob job(m_service);
    job.setAutoDelete(false);
    job.setKey(account);
    job.setTextData(secret);
    QEventLoop loop;
    QObject::connect(&job, &QKeychain::Job::finished, &loop, &QEventLoop::quit);
    job.start();
    loop.exec();
    return job.error() == QKeychain::NoError;
}

bool QtKeychainSecureStore::remove(const QString &account) {
    m_sessionFallback.remove(account);

    QKeychain::DeletePasswordJob job(m_service);
    job.setAutoDelete(false);
    job.setKey(account);
    QEventLoop loop;
    QObject::connect(&job, &QKeychain::Job::finished, &loop, &QEventLoop::quit);
    job.start();
    loop.exec();
    return job.error() == QKeychain::NoError || job.error() == QKeychain::EntryNotFound;
}

std::unique_ptr<SecureStore> defaultSecureStore() {
    return std::make_unique<QtKeychainSecureStore>();
}
