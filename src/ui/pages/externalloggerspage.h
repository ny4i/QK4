#ifndef EXTERNALLOGGERSPAGE_H
#define EXTERNALLOGGERSPAGE_H

#include "network/cloudlogprotocol.h"
#include "network/externallog.h"
#include "network/wrlprotocol.h"

#include <QVector>
#include <QWidget>

class CloudlogClient;
class QCheckBox;
class QrzClient;
class QVBoxLayout;
class QWidget;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class WrlClient;

/**
 * @brief OptionsDialog "External Loggers" tab: World Radio League, QRZ Logbook, Cloudlog / Wavelog.
 *        The buttons at the top pick the one active logger and show its settings: the enable switch,
 *        the API key, a Validate button and, where the service has them, the server address and the
 *        logbook or station choice. Everything is saved as it is edited, like the Station page. The
 *        contact itself is sent from the bottom bar's LOG key (LogDialog).
 */
class ExternalLoggersPage : public QWidget {
    Q_OBJECT

public:
    explicit ExternalLoggersPage(QWidget *parent = nullptr);

    /// Fills @p combo with "Account default" (data: empty id) and @p logbooks, and selects
    /// @p selectedId. A selected logbook missing from @p logbooks (never listed by a Validate yet)
    /// is added under @p selectedName, so the box always shows what will be used. Shared with
    /// LogDialog, which offers the same choice per contact.
    static void fillLogbookCombo(QComboBox *combo, QVector<Wrl::Logbook> logbooks, const QString &selectedId,
                                 const QString &selectedName);

private:
    void commitApiKey();
    void showLogger(ExternalLog::Service service); // its frame, and only its frame
    void showSiteLink(ExternalLog::Service service);
    void buildQrzFrame(QVBoxLayout *layout);
    void buildCloudlogFrame(QVBoxLayout *layout);
    void commitCloudlogServer(); // address and key
    void onCloudlogValidateClicked();
    void onCloudlogValidated(bool ok, const QString &message, const QVector<Cloudlog::Station> &stations);
    void showCloudlogStations(QVector<Cloudlog::Station> stations);
    void setCloudlogChecking(bool checking);
    void commitQrzKey();
    void onQrzValidateClicked();
    void onValidateClicked();
    void onValidated(bool ok, const QString &message, const QVector<Wrl::Logbook> &logbooks);
    void showLogbooks(const QVector<Wrl::Logbook> &logbooks);
    static void setStatus(QLabel *label, const QString &text, const char *state);

    WrlClient *m_client = nullptr;
    QrzClient *m_qrzClient = nullptr;
    CloudlogClient *m_cloudlogClient = nullptr;
    QLabel *m_siteLink = nullptr; // the active logger's web site, at the foot of the page
    QWidget *m_wrlFrame = nullptr;
    QWidget *m_qrzFrame = nullptr;
    QWidget *m_cloudlogFrame = nullptr;
    QCheckBox *m_cloudlogEnabledCheck = nullptr;
    QLineEdit *m_cloudlogAddressEdit = nullptr;
    QCheckBox *m_cloudlogHttpCheck = nullptr;
    QLineEdit *m_cloudlogKeyEdit = nullptr;
    QPushButton *m_cloudlogValidateBtn = nullptr;
    QLabel *m_cloudlogStatusLabel = nullptr;
    QComboBox *m_cloudlogStationCombo = nullptr;
    QCheckBox *m_qrzEnabledCheck = nullptr;
    QLineEdit *m_qrzKeyEdit = nullptr;
    QPushButton *m_qrzValidateBtn = nullptr;
    QLabel *m_qrzStatusLabel = nullptr;
    QCheckBox *m_enabledCheck = nullptr;
    QLineEdit *m_apiKeyEdit = nullptr;
    QPushButton *m_validateBtn = nullptr;
    QLabel *m_statusLabel = nullptr;
    QComboBox *m_logbookCombo = nullptr;
};

#endif // EXTERNALLOGGERSPAGE_H
