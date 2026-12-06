#ifndef EXTERNALLOGGERSPAGE_H
#define EXTERNALLOGGERSPAGE_H

#include "network/wrlprotocol.h"

#include <QVector>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class WrlClient;

/**
 * @brief OptionsDialog "External Loggers" tab. Today one logger: World Radio League. Holds the
 *        enable switch, the API key, a Validate button (checks the key and lists the account's
 *        logbooks) and the logbook choice. Everything is saved as it is edited, like the Station
 *        page. The contact itself is sent from the bottom bar's Log... button (WrlLogDialog).
 */
class ExternalLoggersPage : public QWidget {
    Q_OBJECT

public:
    explicit ExternalLoggersPage(QWidget *parent = nullptr);

private:
    void commitApiKey();
    void onValidateClicked();
    void onValidated(bool ok, const QString &message, const QVector<Wrl::Logbook> &logbooks);
    void showLogbooks(const QVector<Wrl::Logbook> &logbooks);
    void setStatus(const QString &text, const char *state);

    WrlClient *m_client = nullptr;
    QCheckBox *m_enabledCheck = nullptr;
    QLineEdit *m_apiKeyEdit = nullptr;
    QPushButton *m_validateBtn = nullptr;
    QLabel *m_statusLabel = nullptr;
    QComboBox *m_logbookCombo = nullptr;
};

#endif // EXTERNALLOGGERSPAGE_H
