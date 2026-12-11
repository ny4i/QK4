#ifndef EXTERNALLOGCLIENT_H
#define EXTERNALLOGCLIENT_H

#include "network/externallog.h"

#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>

class QLoggingCategory;
class QTimer;

/**
 * @brief What WrlClient and QrzClient share: one request at a time on the main thread, the
 *        submitted() signal, and the debug stall probe that shows the request never holds the main
 *        thread (where CAT replies are parsed). Keys are passed to each call and never stored here.
 */
class ExternalLogClient : public QObject {
    Q_OBJECT

public:
    bool busy() const { return !m_reply.isNull(); }

signals:
    /// Emitted once per submit(), also when nothing could be sent.
    void submitted(const ExternalLog::Result &result);

protected:
    using Category = const QLoggingCategory &(*)();
    ExternalLogClient(Category category, QObject *parent);

    /// A failure that happened before any of the request could have reached the service, so a retry
    /// cannot double-post. Everything else (timeout, dropped connection) may have arrived.
    static bool nothingSent(QNetworkReply::NetworkError error);

    /// Hand the request to Qt, log how long that took on the main thread (if DNS or the TLS
    /// handshake ever ran here instead of on Qt's network thread, this is where it would show), and
    /// remember the reply as the one in flight.
    QNetworkReply *get(const QNetworkRequest &request);
    QNetworkReply *post(const QNetworkRequest &request, const QByteArray &body);

    /// Takes the reply that finished and clears it before any signal goes out, so a handler may
    /// start the next request.
    QNetworkReply *takeReply();

    void startStallProbe();
    void finishStallProbe(const char *what);

    /// The transfer timeout and redirect rule every service request uses: a credential-bearing
    /// request is never followed to another place.
    static void applyCommonRules(QNetworkRequest &request);

private:
    void onStallProbe();

    Category m_category;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QTimer *m_stallProbe = nullptr;
    QElapsedTimer m_roundTrip;
    QElapsedTimer m_sinceProbe;
    qint64 m_worstLagMs = 0;
};

#endif // EXTERNALLOGCLIENT_H
