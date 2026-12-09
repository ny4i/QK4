#ifndef WRLLOGDIALOG_H
#define WRLLOGDIALOG_H

#include "models/radiostate.h"
#include "network/wrlprotocol.h"

#include <QDateTime>
#include <QDialog>
#include <QPointer>
#include <QTimer>

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class WrlClient;

/**
 * @brief "Log to WRL" dialog, opened by the bottom bar's LOG key. The operator types a
 *        callsign and a note and may pick another logbook; the frequency, band, mode and UTC
 *        time come from the radio and the clock and are shown, so what is sent is what is on
 *        screen. Submit sends one contact. Once WRL acknowledges it that is the end of it:
 *        nothing is kept locally.
 *
 * Live until typed. The timestamp WRL gets is the START of the contact, the moment the operator
 * commits to it by typing the first character of the callsign:
 *  - Live: the window follows the radio and the clock, so an operator who tunes around, listens
 *    and changes band or mode sees the right values. The UTC row says "live".
 *  - Locked: the first character typed in Callsign freezes frequency, band, mode and time as they
 *    are at that moment (the contact may last 30 minutes; it is logged as it began). The UTC row
 *    says "locked". If the radio then leaves that band or mode, the dialog says so and offers
 *    Update, which re-reads the radio and the clock and leaves the call and note alone. Submit
 *    will not send a contact that disagrees with the radio until it is pressed a second time.
 *    Emptying the callsign again makes the window live.
 *  - Done: WRL acknowledged the contact; the fields stay as sent. New starts the next contact.
 * New always empties the typed fields and goes live; the logbook choice is kept.
 *
 * Not modal: it may stay open while the operator works the radio. MainWindow keeps one at most
 * and raises it when LOG is pressed again. Deletes itself when closed. It cannot be closed while a request is
 * running, so the reply never arrives at a dead dialog. A failed or unconfirmed submit leaves the
 * fields as typed so the operator can send again; an unconfirmed one is never retried by itself.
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

    /// Where the dialog is in a contact: following the radio, frozen at the first typed
    /// character, or done (acknowledged by WRL).
    enum class State { Live, Locked, Done };
    State state() const { return m_state; }

signals:
    /// Submit pressed in DATA-A or AFSK-A, with the mode the operator chose.
    void dataModeSubmitted(const QString &mode);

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
    // Takes a reading as the contact's values and shows it. @p resetModeChoice puts the data-mode
    // combo back on the remembered mode; otherwise the operator's pick survives (it is only set
    // when the radio has just entered a mode the operator chooses).
    void applyReading(const Reading &reading, bool resetModeChoice);
    void showTime();                        // the UTC row, with its live / locked / logged marker
    bool drifted(const Reading &now) const; // the radio left the locked band or mode

    void goLive();         // follow the radio and the clock; what New does after clearing
    void lockContact();    // first typed character: freeze the values as of now
    void onRadioChanged(); // any radio signal that can change frequency, band or mode
    void onCallEdited(const QString &text);
    void onUpdateClicked(); // locked, radio moved: take the radio's values, keep call and note
    void startNewContact(); // New: empty the typed fields, unlock them, go live
    void checkDrift();      // locked: warn when the radio left the locked band or mode
    void onSubmit();
    void onSubmitted(const Wrl::Result &result);
    void setSending(bool sending);
    void showStatus(const QString &text, const char *state);

    WrlClient *m_client = nullptr;
    QPointer<RadioState> m_radioState; // MainWindow's; followed while live, compared while locked
    QString m_rememberedDataMode;      // as MainWindow passed it, then as submitted here

    State m_state = State::Live;
    QTimer m_clock; // ticks the UTC row while live

    // The contact's values: tracked while live, frozen while locked.
    qint64 m_freqHz = 0;
    QString m_band;
    QDateTime m_utc;
    QString m_blocker;                // why nothing can be sent right now, empty when something can
    QString m_myGrid;                 // Station page grid; sent only when Wrl::isValidGrid
    QString m_radioModeText;          // the mode as the radio settles it; empty in DATA-A / AFSK-A
    bool m_operatorPicksMode = false; // DATA-A or AFSK-A: the combo is shown and its text sent
    bool m_drifted = false;           // locked, and the radio is on another band or mode
    bool m_driftConfirmed = false;    // Submit was pressed once on a drifted contact

    QLineEdit *m_callEdit = nullptr;
    QLabel *m_modeLabel = nullptr;       // the radio's mode, when it settles it
    QComboBox *m_modeCombo = nullptr;    // DATA-A / AFSK-A only
    QComboBox *m_logbookCombo = nullptr; // per contact; starts on the External Loggers choice
    QPlainTextEdit *m_noteEdit = nullptr;
    QLabel *m_freqLabel = nullptr;
    QLabel *m_utcLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_newBtn = nullptr;
    QPushButton *m_updateBtn = nullptr; // shown only while locked and the radio has moved
    QPushButton *m_submitBtn = nullptr;
    QPushButton *m_cancelBtn = nullptr;
    bool m_sending = false;
};

#endif // WRLLOGDIALOG_H
