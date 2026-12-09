// WRL log dialog: live until typed. While no callsign is typed the dialog follows the radio; the
// first typed character freezes frequency, band, mode and time; a radio that then leaves the band
// or mode is flagged and Update takes its values without touching the call or note.
//
// Runs offscreen against a sandboxed settings file; it never reads or writes the real preferences.

#include "models/radiostate.h"
#include "settings/radiosettings.h"
#include "ui/dialogs/wrllogdialog.h"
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

QPushButton *button(const WrlLogDialog &dialog, const QString &text) {
    for (QPushButton *b : dialog.findChildren<QPushButton *>())
        if (b->text() == text)
            return b;
    return nullptr;
}

// The read-out beside a row label ("Frequency", "UTC"). The dialog creates the field before the
// row label, so it is the QLabel just before it.
QString rowValue(const WrlLogDialog &dialog, const QString &rowLabel) {
    const auto labels = dialog.findChildren<QLabel *>();
    for (int i = 1; i < labels.size(); ++i)
        if (labels[i]->text() == rowLabel)
            return labels[i - 1]->text();
    return QString();
}

QString statusText(const WrlLogDialog &dialog) {
    // The status label is the one under the form; it is the only wrapped label.
    for (QLabel *l : dialog.findChildren<QLabel *>())
        if (l->wordWrap())
            return l->text();
    return QString();
}

QLineEdit *callEdit(const WrlLogDialog &dialog) {
    return dialog.findChildren<QLineEdit *>().first();
}

} // namespace

class TestWrlLogDialog : public QObject {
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

    void followsTheRadioWhileLive() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        WrlLogDialog dialog(&radio, QString());
        QCOMPARE(dialog.state(), WrlLogDialog::State::Live);
        QVERIFY(rowValue(dialog, "Frequency").contains("14.074000"));
        QVERIFY(rowValue(dialog, "Frequency").contains("20m"));
        QVERIFY(rowValue(dialog, "UTC").contains("live"));

        // Band and mode change on the radio with the window open: it follows, nothing typed.
        tune(radio, "FA00007040000;", "MD3;");
        QVERIFY(rowValue(dialog, "Frequency").contains("7.040000"));
        QVERIFY(rowValue(dialog, "Frequency").contains("40m"));
        QCOMPARE(dialog.state(), WrlLogDialog::State::Live);
    }

    void typingACallLocksIt() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        WrlLogDialog dialog(&radio, QString());
        QTest::keyClicks(callEdit(dialog), "K");
        QCOMPARE(dialog.state(), WrlLogDialog::State::Locked);
        QVERIFY(rowValue(dialog, "UTC").contains("locked"));

        radio.parseCATCommand("FA00007040000;"); // QSY to 40 m after the call was typed
        QVERIFY2(rowValue(dialog, "Frequency").contains("14.074000"), "a locked contact must not follow the radio");
        QVERIFY(button(dialog, "Update")->isVisibleTo(&dialog));
        QVERIFY(statusText(dialog).contains("7.040000"));
        QVERIFY(statusText(dialog).contains("14.074000"));
    }

    void tuningWithinTheLockedBandIsNotAMismatch() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        WrlLogDialog dialog(&radio, QString());
        QTest::keyClicks(callEdit(dialog), "K1ABC");
        radio.parseCATCommand("FA00014075000;"); // same band, same mode
        QVERIFY(!button(dialog, "Update")->isVisibleTo(&dialog));
    }

    void aModeChangeOnTheSameBandIsAMismatch() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        WrlLogDialog dialog(&radio, QString());
        QTest::keyClicks(callEdit(dialog), "K1ABC");
        radio.parseCATCommand("MD3;"); // CW
        QVERIFY(button(dialog, "Update")->isVisibleTo(&dialog));

        radio.parseCATCommand("MD2;"); // back to USB: the warning goes
        QVERIFY(!button(dialog, "Update")->isVisibleTo(&dialog));
    }

    void updateTakesTheRadioAndKeepsCallAndNote() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        WrlLogDialog dialog(&radio, QString());
        QTest::keyClicks(callEdit(dialog), "K1ABC");
        auto *note = dialog.findChild<QPlainTextEdit *>();
        note->setPlainText("first QSO");
        radio.parseCATCommand("FA00007040000;");
        radio.parseCATCommand("MD3;");

        QTest::mouseClick(button(dialog, "Update"), Qt::LeftButton);
        QCOMPARE(callEdit(dialog)->text(), QString("K1ABC"));
        QCOMPARE(note->toPlainText(), QString("first QSO"));
        QVERIFY(rowValue(dialog, "Frequency").contains("7.040000"));
        QCOMPARE(dialog.state(), WrlLogDialog::State::Locked);
        QVERIFY(!button(dialog, "Update")->isVisibleTo(&dialog));
    }

    void emptyingTheCallMakesItLiveAgain() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        WrlLogDialog dialog(&radio, QString());
        QTest::keyClicks(callEdit(dialog), "K");
        radio.parseCATCommand("FA00007040000;");
        QTest::keyClick(callEdit(dialog), Qt::Key_Backspace);
        QCOMPARE(dialog.state(), WrlLogDialog::State::Live);
        QVERIFY(rowValue(dialog, "Frequency").contains("7.040000"));
        QVERIFY(!button(dialog, "Update")->isVisibleTo(&dialog));
    }

    void newEmptiesAndGoesLive() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        WrlLogDialog dialog(&radio, QString());
        QTest::keyClicks(callEdit(dialog), "K1ABC");
        radio.parseCATCommand("FA00007040000;");
        QTest::mouseClick(button(dialog, "New"), Qt::LeftButton);
        QCOMPARE(dialog.state(), WrlLogDialog::State::Live);
        QVERIFY(callEdit(dialog)->text().isEmpty());
        QVERIFY(rowValue(dialog, "Frequency").contains("7.040000"));
    }

    void theOperatorsDataModeSurvivesRadioChanges() {
        RadioState radio;
        tune(radio, "FA00014074000;", "MD6;"); // DATA
        radio.parseCATCommand("DT0;");         // DATA-A: the operator names the mode
        WrlLogDialog dialog(&radio, QString());
        auto *combo = dialog.findChildren<QComboBox *>().first();
        QVERIFY(combo->isVisibleTo(&dialog));
        QCOMPARE(combo->currentText(), QString("FT8"));

        combo->setCurrentText("FT4");
        radio.parseCATCommand("FA00014080000;"); // the radio moves while the window is live
        QCOMPARE(combo->currentText(), QString("FT4"));
        QCOMPARE(dialog.state(), WrlLogDialog::State::Live);
    }

    void splitReadsTheTransmitSide() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        radio.parseCATCommand("FB00014080000;");
        radio.parseCATCommand("MD$2;");
        WrlLogDialog dialog(&radio, QString());
        QVERIFY(rowValue(dialog, "Frequency").contains("14.074000"));
        radio.parseCATCommand("FT1;"); // split on: the contact is made on VFO B
        QVERIFY(rowValue(dialog, "Frequency").contains("14.080000"));
    }

    void aBandEdgeCrossedWhileLiveClearsWhenTheRadioIsBack() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        WrlLogDialog dialog(&radio, QString());
        QVERIFY(button(dialog, "Submit")->isEnabled());
        radio.parseCATCommand("FA00012000000;"); // between bands: nothing WRL knows
        QVERIFY(!button(dialog, "Submit")->isEnabled());
        radio.parseCATCommand("FA00014074000;");
        QVERIFY2(button(dialog, "Submit")->isEnabled(), "Submit must come back when the radio is back in a band");
    }

    void submitOnAMismatchAsksFirst() {
        RadioState radio;
        tune(radio, "FA00014074000;");
        WrlLogDialog dialog(&radio, QString());
        QTest::keyClicks(callEdit(dialog), "K1ABC");
        radio.parseCATCommand("FA00007040000;");
        QTest::mouseClick(button(dialog, "Submit"), Qt::LeftButton);
        // Not sent (a request in flight would have disabled Cancel), and the operator is told how to go on.
        QVERIFY(button(dialog, "Cancel")->isEnabled());
        QVERIFY(statusText(dialog).contains("Press Submit again"));
        QCOMPARE(dialog.state(), WrlLogDialog::State::Locked);
    }
};

QTEST_MAIN(TestWrlLogDialog)
#include "test_wrllogdialog.moc"
