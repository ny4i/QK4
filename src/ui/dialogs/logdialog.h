#ifndef LOGDIALOG_H
#define LOGDIALOG_H

#include "models/radiostate.h"
#include "network/externallog.h"

#include <QDateTime>
#include <QDialog>
#include <QPointer>
#include <QTimer>

class CloudlogClient;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QrzClient;
class WrlClient;

/**
 * @brief The log dialog, opened by the bottom bar's LOG key, for whichever external logger is active
 *        (World Radio League, QRZ or Cloudlog / Wavelog). The operator types a callsign and a note (and, for WRL, may
 *        pick another logbook); the frequency, band, mode and UTC time come from the radio and the
 *        clock and are shown, so what is sent is what is on screen. Submit sends one contact. Once
 *        the service acknowledges it that is the end of it: nothing is kept locally.
 *
 * The two signal reports start at 59 on phone and 599 on CW and data. An edited report stays until
 * the contact is logged or the radio moves between phone and CW / data.
 *
 * Always live. The window follows the radio and the clock, typed callsign or not, so the timestamp
 * the service gets is the moment Submit is pressed. Once the contact is logged the call and note are
 * emptied (the logbook choice is kept) and the UTC row's marker reads "logged" in green in place of
 * "live", until the callsign field is clicked or typed in.
 *
 * Not modal: it may stay open while the operator works the radio. MainWindow keeps one at most
 * and raises it when LOG is pressed again. Deletes itself when closed. It cannot be closed while a request is
 * running, so the reply never arrives at a dead dialog. A failed or unconfirmed submit leaves the
 * fields as typed so the operator can send again; an unconfirmed one is never retried by itself.
 */
class LogDialog : public QDialog {
    Q_OBJECT

public:
    /// @p rememberedDataMode: the data mode last submitted (FT4, JS8, ...), offered when the radio
    /// is in DATA; empty means FT8. MainWindow keeps it and forgets it when the radio leaves DATA.
    LogDialog(RadioState *radioState, const QString &rememberedDataMode, QWidget *parent = nullptr);

    /// The mode the contact is made in: VFO B's with split on (the transmit side), else VFO A's.
    static RadioState::Mode transmitMode(const RadioState *radioState);
    static bool isDataMode(RadioState::Mode mode);

    /// MainWindow forgets the data mode when the radio leaves DATA; an open dialog forgets it too.
    void setRememberedDataMode(const QString &mode);

signals:
    /// Submit pressed in DATA-A or AFSK-A, with the mode the operator chose.
    void dataModeSubmitted(const QString &mode);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override; // a click in Callsign puts away "(logged)"

public slots:
    void reject() override; // Esc and the window's close button land here; ignored while sending

private:
    /// What the radio and the band plan say right now.
    struct Reading {
        qint64 freqHz = 0;
        QString band;
        QString modeText; // the mode as the radio settles it; empty in DATA-A / AFSK-A
        bool operatorPicksMode = false;
        QString blocker; // why nothing can be sent, empty when something can
    };
    Reading readingFromRadio() const;
    // Takes a reading as the contact's values and shows it. @p newContact puts the data-mode combo
    // back on the remembered mode and the reports on their default; otherwise the operator's
    // entries survive (the combo is only set when the radio has just entered a mode the operator
    // chooses, the reports when their default changes).
    void applyReading(const Reading &reading, bool newContact);
    void showDefaultReports(const Reading &reading, bool newContact);
    void showTime();        // the UTC row, with its live / sending / logged marker
    void showRadioStatus(); // the blocker, or nothing

    void onRadioChanged(); // any radio signal that can change frequency, band or mode
    void showStation();    // Cloudlog only: the station location the contact is filed under
    void dismissLogged();  // back to "(live)" once the next contact begins
    void onSubmit();
    void onSubmitted(const ExternalLog::Result &result);
    void setSending(bool sending);
    void showStatus(const QString &text, const char *state);

    // Only the active service's client exists. The service is read on open, so a dialog left open
    // while the operator switches loggers keeps sending to the one named in its title.
    ExternalLog::Service m_service = ExternalLog::Service::Wrl;
    WrlClient *m_wrlClient = nullptr;
    QrzClient *m_qrzClient = nullptr;
    CloudlogClient *m_cloudlogClient = nullptr;
    QPointer<RadioState> m_radioState; // MainWindow's
    QString m_rememberedDataMode;      // as MainWindow passed it, then as submitted here

    bool m_showLogged = false; // the last Submit was logged and the next contact has not begun
    QTimer m_clock;            // ticks the UTC row, except while sending

    // The contact's values: read from the radio and clock until Submit.
    qint64 m_freqHz = 0;
    QString m_band;
    QDateTime m_utc;
    QString m_blocker;                // why nothing can be sent right now, empty when something can
    QString m_myGrid;                 // Station page grid; sent only when ExternalLog::isValidGrid
    QString m_radioModeText;          // the mode as the radio settles it; empty in DATA-A / AFSK-A
    bool m_operatorPicksMode = false; // DATA-A or AFSK-A: the combo is shown and its text sent

    QString m_defaultRst; // "59" or "599", as last put in the report fields

    QLineEdit *m_callEdit = nullptr;
    QLineEdit *m_rstSentEdit = nullptr;
    QLineEdit *m_rstRcvdEdit = nullptr;
    QLabel *m_modeLabel = nullptr;       // the radio's mode, when it settles it
    QComboBox *m_modeCombo = nullptr;    // DATA-A / AFSK-A only
    QComboBox *m_logbookCombo = nullptr; // WRL only; starts on the External Loggers choice
    QLabel *m_stationLabel = nullptr;    // Cloudlog only, see showStation()
    QPlainTextEdit *m_noteEdit = nullptr;
    QLabel *m_freqLabel = nullptr;
    QLabel *m_utcLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_submitBtn = nullptr;
    QPushButton *m_closeBtn = nullptr;
    bool m_sending = false;
};

#endif // LOGDIALOG_H
