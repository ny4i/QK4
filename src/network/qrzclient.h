#ifndef QRZCLIENT_H
#define QRZCLIENT_H

#include "network/externallogclient.h"
#include "network/qrzprotocol.h"

/**
 * @brief The transport for the QRZ Logbook API: HTTPS POST of a form body, the key in the body (QRZ
 *        has no header for it), no redirects, a 10 s transfer timeout. Everything it decides lives
 *        in Qrz:: (qrzprotocol.h).
 *
 * One request at a time (busy(), submitted() are in ExternalLogClient). Two jobs: validate() asks QRZ
 * for the logbook's status, which only an accepted key can get, and submit() inserts one contact.
 * Nothing is queued or retried. The key is passed to each call and never stored here or logged.
 */
class QrzClient : public ExternalLogClient {
    Q_OBJECT

public:
    explicit QrzClient(QObject *parent = nullptr);

    /// ACTION=STATUS. Emits validated() once.
    void validate(const QString &apiKey, const QString &stationCall);

    /// ACTION=INSERT. Emits submitted() once, also when the contact cannot be built (nothing is
    /// sent then).
    void submit(const QString &apiKey, const ExternalLog::Contact &contact);

signals:
    void validated(bool ok, const QString &message);

private:
    QNetworkRequest makeRequest(const QString &stationCall) const;

    void onStatusFinished();
    void onInsertFinished();

    // Held only while one request runs.
    QString m_apiKey;
};

#endif // QRZCLIENT_H
