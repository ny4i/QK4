// Log dialog and External Loggers page: the dialog always follows the radio, typed callsign or not; a logged contact
// empties the call and note and marks the clock row until the next one begins. Nothing here reaches the network: with
// no API key the client refuses at once, and WRL's answers are injected as the client's signal.
//
// Runs offscreen against a sandboxed settings file; it never reads or writes the real preferences.

#include "models/radiostate.h"
#include "network/cloudlogclient.h"
#include "network/wrlclient.h"
#include "settings/radiosettings.h"
#include "ui/dialogs/logdialog.h"
#include "ui/pages/externalloggerspage.h"
#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

namespace {

QPushButton *button(const LogDialog &dialog, const QString &text) {
    for (QPushButton *b : dialog.findChildren<QPushButton *>())
        if (b->text() == text)
            return b;
    return nullptr;
}

// The read-out beside a row label ("Frequency", "UTC"). The dialog creates the field before the
// row label, so it is the QLabel just before it.
QString rowValue(const LogDialog &dialog, const QString &rowLabel) {
    const auto labels = dialog.findChildren<QLabel *>();
    for (int i = 1; i < labels.size(); ++i)
        if (labels[i]->text() == rowLabel)
            return labels[i - 1]->text();
    return QString();
}

QString statusText(const LogDialog &dialog) {
    // The status label is the one under the form; it is the only wrapped label.
    for (QLabel *l : dialog.findChildren<QLabel *>())
        if (l->wordWrap())
            return l->text();
    return QString();
}

QLineEdit *callEdit(const LogDialog &dialog) {
    return dialog.findChildren<QLineEdit *>().first();
}

// "sent/received", as shown.
QString reports(const LogDialog &dialog) {
    return dialog.findChild<QLineEdit *>("rstSentEdit")->text() + '/' +
           dialog.findChild<QLineEdit *>("rstRcvdEdit")->text();
}

void answer(const LogDialog &dialog, ExternalLog::Outcome outcome, bool duplicate = false) {
    ExternalLog::Result result;
    result.duplicate = duplicate;
    result.outcome = outcome;
    result.message = QStringLiteral("answer");
    emit dialog.findChild<WrlClient *>()->submitted(result);
}

} // namespace

class TestLogDialog : public QObject {
    Q_OBJECT

    QTemporaryDir m_tempDir;

    // A radio on 20 m USB, the usual start.
    static void tune(RadioState &radio, const QString &fa, const QString &mode = QStringLiteral("MD2;")) {
        radio.parseCATCommand(fa);
        radio.parseCATCommand(mode);
    }

private slots:
    void initTestCase() {
        QVERIFY2(m_tempDir.isValid(), "no temporary directory; refusing to run against real settings");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_tempDir.path());
        const QSettings probe(QSettings::defaultFormat(), QSettings::UserScope, QStringLiteral("QK4"),
                              QStringLiteral("QK4"));
        QVERIFY2(probe.fileName().startsWith(m_tempDir.path()),
                 qPrintable(QStringLiteral("settings not redirected; would have written to ") + probe.fileName()));
    }

    void init() { RadioSettings::instance()->setActiveExternalLogger(ExternalLog::Service::Wrl); }

    void followsTheRadioWhileLive() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        LogDialog dialog(&radio, QString());
        QVERIFY(rowValue(dialog, "Frequency").contains("14.074000"));
        QVERIFY(rowValue(dialog, "Frequency").contains("20m"));
        QVERIFY(!rowValue(dialog, "UTC").contains("logged"));

        // Band and mode change on the radio with the window open: it follows, nothing typed.
        tune(radio, "FA00007040000;", "MD3;");
        QVERIFY(rowValue(dialog, "Frequency").contains("7.040000"));
        QVERIFY(rowValue(dialog, "Frequency").contains("40m"));
    }

    void aTypedCallDoesNotStopItFollowing() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        LogDialog dialog(&radio, QString());
        QTest::keyClicks(callEdit(dialog), "K1ABC");
        tune(radio, "FA00007040000;", "MD3;");
        QVERIFY(rowValue(dialog, "Frequency").contains("7.040000"));
        QVERIFY(!rowValue(dialog, "UTC").contains("logged"));
    }

    void aLoggedContactClearsAndKeepsReading() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        LogDialog dialog(&radio, QString());
        QTest::keyClicks(callEdit(dialog), "K1ABC");
        auto *note = dialog.findChild<QPlainTextEdit *>();
        note->setPlainText("first QSO");
        answer(dialog, ExternalLog::Outcome::Logged);
        QVERIFY(callEdit(dialog)->text().isEmpty());
        QVERIFY(note->toPlainText().isEmpty());
        QVERIFY(rowValue(dialog, "UTC").contains("logged"));
        QVERIFY(statusText(dialog).isEmpty());
        QVERIFY(button(dialog, "Submit")->isEnabled());
        radio.parseCATCommand("FA00007040000;");
        QVERIFY(rowValue(dialog, "Frequency").contains("7.040000"));
    }

    void clickingOrTypingInTheCallPutsAwayLogged() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        LogDialog dialog(&radio, QString());
        answer(dialog, ExternalLog::Outcome::Logged);
        QTest::mouseClick(callEdit(dialog), Qt::LeftButton);
        QVERIFY(!rowValue(dialog, "UTC").contains("logged"));

        answer(dialog, ExternalLog::Outcome::Logged);
        QTest::keyClicks(callEdit(dialog), "W");
        QVERIFY(!rowValue(dialog, "UTC").contains("logged"));
        QCOMPARE(callEdit(dialog)->text(), QString("W"));
    }

    void anUnloggedAnswerKeepsTheEntry() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        LogDialog dialog(&radio, QString());
        QTest::keyClicks(callEdit(dialog), "K1ABC");
        answer(dialog, ExternalLog::Outcome::Uncertain);
        answer(dialog, ExternalLog::Outcome::Logged, true); // duplicate
        radio.parseCATCommand("FA00007040000;");
        QCOMPARE(callEdit(dialog)->text(), QString("K1ABC"));
        QVERIFY(rowValue(dialog, "Frequency").contains("7.040000"));
        QVERIFY(!rowValue(dialog, "UTC").contains("logged"));
    }

    void aRefusedSubmitKeepsReading() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        LogDialog dialog(&radio, QString());
        QTest::keyClicks(callEdit(dialog), "K1ABC");
        QTest::mouseClick(button(dialog, "Submit"), Qt::LeftButton); // no API key: refused locally
        QVERIFY(statusText(dialog).contains("API key"));
        QCOMPARE(callEdit(dialog)->text(), QString("K1ABC"));
    }

    void theOperatorsDataModeSurvivesRadioChanges() {
        RadioState radio;
        tune(radio, "FA00014074000;", "MD6;"); // DATA
        radio.parseCATCommand("DT0;");         // DATA-A: the operator names the mode
        LogDialog dialog(&radio, QString());
        auto *combo = dialog.findChildren<QComboBox *>().first();
        QVERIFY(combo->isVisibleTo(&dialog));
        QCOMPARE(combo->currentText(), QString("FT8"));

        combo->setCurrentText("FT4");
        radio.parseCATCommand("FA00014080000;"); // the radio moves while the window is live
        QCOMPARE(combo->currentText(), QString("FT4"));
    }

    void reportsDefaultByMode_data() {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("expected");
        QTest::newRow("LSB") << "MD1;" << "59/59";
        QTest::newRow("USB") << "MD2;" << "59/59";
        QTest::newRow("CW") << "MD3;" << "599/599";
        QTest::newRow("FM") << "MD4;" << "59/59";
        QTest::newRow("AM") << "MD5;" << "59/59";
        QTest::newRow("DATA") << "MD6;" << "599/599";
        QTest::newRow("CW-R") << "MD7;" << "599/599";
    }
    void reportsDefaultByMode() {
        QFETCH(QString, mode);
        QFETCH(QString, expected);
        RadioState radio;
        tune(radio, "FA00014074000;", mode);
        LogDialog dialog(&radio, QString());
        QCOMPARE(reports(dialog), expected);
    }

    void anEditedReportStaysUntilLoggedOrTheDefaultChanges() {
        RadioState radio;
        tune(radio, "FA00014030000;", "MD3;");
        LogDialog dialog(&radio, QString());
        auto *sent = dialog.findChild<QLineEdit *>("rstSentEdit");
        sent->selectAll();
        QTest::keyClicks(sent, "579 "); // the blank is not accepted
        QCOMPARE(reports(dialog), QString("579/599"));

        radio.parseCATCommand("FA00014031000;");         // tuning keeps it
        answer(dialog, ExternalLog::Outcome::Uncertain); // so does an answer that logged nothing
        QCOMPARE(reports(dialog), QString("579/599"));

        answer(dialog, ExternalLog::Outcome::Logged);
        QCOMPARE(reports(dialog), QString("599/599"));

        sent->setText("579");
        radio.parseCATCommand("MD2;"); // CW to phone
        QCOMPARE(reports(dialog), QString("59/59"));
    }

    void splitReadsTheTransmitSide() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        radio.parseCATCommand("FB00014080000;");
        radio.parseCATCommand("MD$2;");
        LogDialog dialog(&radio, QString());
        QVERIFY(rowValue(dialog, "Frequency").contains("14.074000"));
        radio.parseCATCommand("FT1;"); // split on: the contact is made on VFO B
        QVERIFY(rowValue(dialog, "Frequency").contains("14.080000"));
    }

    void aBandEdgeCrossedWhileLiveClearsWhenTheRadioIsBack() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        LogDialog dialog(&radio, QString());
        QVERIFY(button(dialog, "Submit")->isEnabled());
        radio.parseCATCommand("FA00012000000;"); // between bands: nothing WRL knows
        QVERIFY(!button(dialog, "Submit")->isEnabled());
        radio.parseCATCommand("FA00014074000;");
        QVERIFY2(button(dialog, "Submit")->isEnabled(), "Submit must come back when the radio is back in a band");
    }

    void cloudlogSubmitsThroughItsOwnClient() {
        RadioSettings *settings = RadioSettings::instance();
        settings->setGridSquare("EL88");
        settings->setActiveExternalLogger(ExternalLog::Service::Cloudlog);
        settings->setCloudlogStation("2", "Home (NY4I)");
        RadioState radio;
        tune(radio, "FA00014074000;");
        LogDialog dialog(&radio, QString());
        QCOMPARE(dialog.windowTitle(), QString("Log to Cloudlog / Wavelog"));
        QVERIFY(!dialog.findChild<WrlClient *>());
        QCOMPARE(rowValue(dialog, "Station"), QString("Home (NY4I)"));
        QVERIFY2(rowValue(dialog, "My Grid").isEmpty(), "the grid is the station location's, so ours is not shown");

        QTest::keyClicks(callEdit(dialog), "K1ABC");
        QTest::mouseClick(button(dialog, "Submit"), Qt::LeftButton); // no address: refused locally
        QVERIFY(statusText(dialog).contains("server address"));
        QCOMPARE(callEdit(dialog)->text(), QString("K1ABC"));

        settings->setCloudlogStation("3", "Portable (NY4I)"); // Options changed with the window open
        QCOMPARE(rowValue(dialog, "Station"), QString("Portable (NY4I)"));

        ExternalLog::Result logged;
        logged.outcome = ExternalLog::Outcome::Logged;
        emit dialog.findChild<CloudlogClient *>()->submitted(logged);
        QVERIFY(callEdit(dialog)->text().isEmpty());
        QVERIFY(rowValue(dialog, "UTC").contains("logged"));
        settings->setGridSquare(QString());
    }

    void eachLoggerButtonActivatesItsOwnService() {
        ExternalLoggersPage page;
        const auto press = [&](const QString &text) {
            for (QPushButton *b : page.findChildren<QPushButton *>())
                if (b->text() == text)
                    b->click();
            return RadioSettings::instance()->activeExternalLogger();
        };
        QVERIFY(press("Cloudlog / Wavelog") == ExternalLog::Service::Cloudlog);
        QVERIFY(press("QRZ Logbook") == ExternalLog::Service::Qrz);
        QVERIFY(press("Cloudlog / Wavelog") == ExternalLog::Service::Cloudlog);
        QVERIFY(press("World Radio League") == ExternalLog::Service::Wrl);
    }

    void validatingCloudlogKeepsPicksOrForgetsTheStation() {
        RadioSettings *settings = RadioSettings::instance();
        const Cloudlog::Station home{"2", "Home", "NY4I"};
        const Cloudlog::Station away{"3", "Away", "NY4I"};
        ExternalLoggersPage page;
        const auto answered = [&](const QVector<Cloudlog::Station> &stations) {
            emit page.findChild<CloudlogClient *>()->validated(true, "ok.", stations);
            return settings->cloudlogStationId();
        };
        settings->setCloudlogStation(QString(), QString());
        QCOMPARE(answered({home, away}), QString()); // several: the operator chooses
        QCOMPARE(answered({away}), QString("3"));    // only one: it is the one
        QCOMPARE(answered({home, away}), QString("3"));
        QCOMPARE(answered({home, {"4", "New", ""}}), QString()); // gone from the server
    }
};

QTEST_MAIN(TestLogDialog)
#include "test_wrllogdialog.moc"
