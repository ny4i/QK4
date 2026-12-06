#ifndef WRLLOGDIALOG_H
#define WRLLOGDIALOG_H

#include "network/wrlprotocol.h"

#include <QDateTime>
#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class RadioState;
class WrlClient;

/**
 * @brief "Log to WRL" dialog, opened by the bottom bar's Log... button. The operator types a
 *        callsign and a note; the frequency, band, mode and UTC time are read from the radio and the
 *        clock when the dialog opens and shown, so what is sent is what is on screen. Submit sends
 *        one contact. Once WRL acknowledges it that is the end of it: nothing is kept locally.
 *
 * Shown modal with show(), deletes itself when closed. It cannot be closed while a request is
 * running, so the reply never arrives at a dead dialog. A failed or unconfirmed submit leaves the
 * fields as typed so the operator can send again; an unconfirmed one is never retried by itself.
 */
class WrlLogDialog : public QDialog {
    Q_OBJECT

public:
    explicit WrlLogDialog(RadioState *radioState, QWidget *parent = nullptr);

public slots:
    void reject() override; // Esc and the window's close button land here; ignored while sending

private:
    void onSubmit();
    void onSubmitted(const Wrl::Result &result);
    void setSending(bool sending);
    void showStatus(const QString &text, const char *state);

    WrlClient *m_client = nullptr;

    // Snapshot taken when the dialog opens (the radio may be retuned while the operator types).
    qint64 m_freqHz = 0;
    QString m_band;
    QDateTime m_utc;
    QString m_blocker; // why nothing can be sent right now, empty when something can

    QLineEdit *m_callEdit = nullptr;
    QComboBox *m_modeCombo = nullptr;
    QPlainTextEdit *m_noteEdit = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_submitBtn = nullptr;
    QPushButton *m_cancelBtn = nullptr;
    bool m_sending = false;
};

#endif // WRLLOGDIALOG_H
