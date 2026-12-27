// The one-time move of the WRL and QRZ API keys out of the settings file, when the OS credential store
// refuses the write: the settings file then holds the only lasting copy, so it must stay there. Its
// own suite because RadioSettings loads once per process; test_radiosettings.cpp covers the move
// that works.
//
// Runs against a sandboxed settings file and an in-memory store, never the real ones.

#include "settings/radiosettings.h"
#include "settings/securestore.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

namespace {

class RefusingStore : public FakeSecureStore {
public:
    bool store(const QString &, const QString &) override { return false; }
};

const QString kWrlSetting = QStringLiteral("externalLoggers/wrl/apiKey");
const QString kQrzSetting = QStringLiteral("externalLoggers/qrz/apiKey");

QString saved(const QString &key) {
    const QSettings file(QSettings::defaultFormat(), QSettings::UserScope, QStringLiteral("QK4"),
                         QStringLiteral("QK4"));
    return file.value(key).toString();
}

} // namespace

class TestApiKeyMigration : public QObject {
    Q_OBJECT

    QTemporaryDir m_tempDir;

private slots:
    void initTestCase() {
        QVERIFY2(m_tempDir.isValid(), "no temporary directory; refusing to run against real settings");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_tempDir.path());
        QSettings raw(QSettings::defaultFormat(), QSettings::UserScope, QStringLiteral("QK4"), QStringLiteral("QK4"));
        QVERIFY2(raw.fileName().startsWith(m_tempDir.path()),
                 qPrintable(QStringLiteral("settings not redirected; would have written to ") + raw.fileName()));
        raw.setValue(kWrlSetting, QStringLiteral("old-wrl")); // a value without "obf:" is read as it is
        raw.setValue(kQrzSetting, QStringLiteral("old-qrz"));
        raw.sync();
        RadioSettings::installSecureStoreForTesting(std::make_unique<RefusingStore>());
        RadioSettings::instance(); // loads, and tries the move
    }

    void aRefusedWriteKeepsTheOldCopy() {
        QCOMPARE(saved(kWrlSetting), QStringLiteral("old-wrl"));
        QCOMPARE(saved(kQrzSetting), QStringLiteral("old-qrz"));
    }

    // Otherwise the next start would move the old key in again, over the operator's choice.
    void aNewKeyDropsTheOldCopy() {
        RadioSettings::instance()->setWrlApiKey(QStringLiteral("new-wrl"));
        RadioSettings::instance()->setQrzApiKey(QStringLiteral("new-qrz"));
        QVERIFY(saved(kWrlSetting).isEmpty());
        QVERIFY(saved(kQrzSetting).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestApiKeyMigration)
#include "test_apikeymigration.moc"
