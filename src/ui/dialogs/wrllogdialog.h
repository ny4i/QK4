#ifndef WRLLOGDIALOG_H
#define WRLLOGDIALOG_H

#include "models/radiostate.h"
#include "network/wrlprotocol.h"

#include <QDateTime>
#include <QDialog>
#include <QPointer>

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class WrlClient;

/**
 * @brief "Log to WRL" dialog, opened by the bottom bar's LOG key. The operator types a
 *        callsign and a note and may pick another logbook; the frequency, band, mode and UTC
 *        time are read from the radio and the clock when the dialog opens and shown, so what is
 *        sent is what is on screen. Submit sends one contact. Once WRL acknowledges it that is
 *        the end of it: nothing is kept locally.
 *
 * Not modal: it may stay open while the operator works the radio. MainWindow keeps one at most
 * and raises it when LOG is pressed again. Deletes itself when closed. It cannot be closed while a request is
 * running, so the reply never arrives at a dead dialog. A failed or unconfirmed submit leaves the
 * fields as typed so the operator can send again; an unconfirmed one is never retried by itself.
 * New starts the next contact in the same dialog: the radio and clock are read again, the
 * callsign and note emptied, the logbook choice kept.
 */
class WrlLogDialog : public QDialog {
    Q_OBJECT

public:
    /// @p rememberedDataMode: the data mode last submitted (FT4, JS8, ...), offered when the radio
    /// is in DATA; empty means FT8. MainWindow keeps it and forgets it when the radio leaves DATA.
    WrlLogDialog(RadioState *radioState, const QString &rememberedDataMode, QWidget *parent = nullptr);

    /// The mode the contact is made in: VFO B's with split on (the transmit side), else VFO A's.
    static RadioState::Mode transmitMode(const RadioState *radioState);
    static bool isDataMode(RadioState::Mode mode);

    /// MainWindow forgets the data mode when the radio leaves DATA; an open dialog forgets it too.
    void setRememberedDataMode(const QString &mode);

signals:
    /// Submit pressed in DATA-A or AFSK-A, with the mode the operator chose.
    void dataModeSubmitted(const QString &mode);

public slots:
    void reject() override; // Esc and the window's close button land here; ignored while sending

private:
    void readRadio();       // frequency, band, mode, UTC and the blocker, shown on screen
    void startNewContact(); // New: read the radio again, empty the typed fields, unlock them
    void onSubmit();
    void onSubmitted(const Wrl::Result &result);
    void setSending(bool sending);
    void showStatus(const QString &text, const char *state);

    WrlClient *m_client = nullptr;
    QPointer<RadioState> m_radioState; // MainWindow's; read on open and on New
    QString m_rememberedDataMode;      // as MainWindow passed it, then as submitted here

    // Snapshot taken on open and on New (the radio may be retuned while the operator types).
    qint64 m_freqHz = 0;
    QString m_band;
    QDateTime m_utc;
    QString m_blocker;                // why nothing can be sent right now, empty when something can
    QString m_myGrid;                 // Station page grid; sent only when Wrl::isValidGrid
    QString m_radioModeText;          // the mode as the radio settles it; empty in DATA-A / AFSK-A
    bool m_operatorPicksMode = false; // DATA-A or AFSK-A: the combo is shown and its text sent

    QLineEdit *m_callEdit = nullptr;
    QLabel *m_modeLabel = nullptr;       // the radio's mode, when it settles it
    QComboBox *m_modeCombo = nullptr;    // DATA-A / AFSK-A only
    QComboBox *m_logbookCombo = nullptr; // per contact; starts on the External Loggers choice
    QPlainTextEdit *m_noteEdit = nullptr;
    QLabel *m_freqLabel = nullptr;
    QLabel *m_utcLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_newBtn = nullptr;
    QPushButton *m_submitBtn = nullptr;
    QPushButton *m_cancelBtn = nullptr;
    bool m_sending = false;
};

#endif // WRLLOGDIALOG_H
