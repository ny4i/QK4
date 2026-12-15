#ifndef SECURESTORE_H
#define SECURESTORE_H

#include <QMap>
#include <QString>
#include <memory>
#include <optional>

// Where the WRL and QRZ API keys actually live: the OS-native credential store
// (Keychain on macOS, Credential Manager on Windows, Secret Service on Linux), reached
// through QtKeychain, so the secret itself never sits in QSettings. See
// docs/secure-storage-design.md for the design and the field survey (QLog, AetherSDR and
// Nexus all use the same approach - a standard keychain library, nothing stricter) behind
// dropping an earlier master-password-vault proposal in favor of this.
class SecureStore {
public:
    virtual ~SecureStore() = default;
    virtual std::optional<QString> retrieve(const QString &account) = 0;
    virtual bool store(const QString &account, const QString &secret) = 0;
    virtual bool remove(const QString &account) = 0;
};

// The real store. Each call blocks until QtKeychain's job finishes (a local QEventLoop,
// the same bridge QLog uses around the same async Job API) so RadioSettings's existing
// synchronous getters/setters don't have to change shape.
//
// Falls back to an in-memory, session-only value - never written to disk - when the OS
// store itself is unavailable this run (a headless Linux box with no keyring daemon, a
// locked keychain, an ACL denial against an inconsistently-signed build), the same
// degradation AetherSDR's CallsignLookupService applies. A keychain failure must never
// make WRL/QRZ logging simply stop working for the rest of the session.
class QtKeychainSecureStore : public SecureStore {
public:
    explicit QtKeychainSecureStore(QString service = QStringLiteral("QK4"));

    std::optional<QString> retrieve(const QString &account) override;
    bool store(const QString &account, const QString &secret) override;
    bool remove(const QString &account) override;

private:
    QString m_service;
    QMap<QString, QString> m_sessionFallback;
};

// An in-memory store for tests - no test may ever touch a real OS keychain, the same
// discipline test_radiosettings.cpp already enforces for QSettings itself (see the
// comment there about an earlier redirect attempt that silently failed and deleted a
// developer's real saved radios).
class FakeSecureStore : public SecureStore {
public:
    std::optional<QString> retrieve(const QString &account) override;
    bool store(const QString &account, const QString &secret) override;
    bool remove(const QString &account) override;

    // Test-only: what was actually written, bypassing retrieve()'s normal path.
    QMap<QString, QString> raw() const { return m_values; }

private:
    QMap<QString, QString> m_values;
};

// The production default, swapped per build target so the test binary never needs to
// build or link QtKeychain at all: the app links securestore_qtkeychain.cpp's real
// implementation; tests link securestore_test_stub.cpp's stub, which is never actually
// reached because every test calls RadioSettings::installSecureStoreForTesting() before
// the singleton is first constructed (see test_radiosettings.cpp).
std::unique_ptr<SecureStore> defaultSecureStore();

#endif // SECURESTORE_H
