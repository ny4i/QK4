#ifndef CLOUDLOGCLIENT_H
#define CLOUDLOGCLIENT_H

#include "network/cloudlogprotocol.h"
#include "network/externallogclient.h"

#include <QVector>

/**
 * @brief The transport for the Cloudlog / Wavelog API on the operator's own server. Everything it
 *        decides lives in Cloudlog:: (cloudlogprotocol.h).
 *
 * One request at a time (busy(), submitted() are in ExternalLogClient). Two jobs: validate() lists
 * the station locations, which only an accepted key can get, and submit() creates one contact.
 * Nothing is queued or retried. Certificates are always checked. The key is passed to each call,
 * never stored here or logged; the station_info address carries it, so no address is logged either.
 */
class CloudlogClient : public ExternalLogClient {
    Q_OBJECT

public:
    /// Where and as whom: the External Loggers settings.
    struct Server {
        QString address;
        bool allowHttp = false;
        QString apiKey;
    };

    explicit CloudlogClient(QObject *parent = nullptr);

    /// GET /api/station_info. Emits validated() once.
    void validate(const Server &server);

    /// POST /api/qso. Emits submitted() once, also when nothing can be sent.
    void submit(const Server &server, const QString &stationId, const ExternalLog::Contact &contact);

signals:
    void validated(bool ok, const QString &message, const QVector<Cloudlog::Station> &stations);

private:
    static QNetworkRequest makeRequest(const QUrl &url);
    /// What went wrong when no HTTP answer came, never with the key in it.
    QString transportError(const QNetworkReply *reply) const;

    void onStationsFinished();
    void onQsoFinished();

    // Held only while one request runs.
    QString m_apiKey;
    bool m_bytesLeft = false; // some of the contact went out
};

#endif // CLOUDLOGCLIENT_H
