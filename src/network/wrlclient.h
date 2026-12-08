#ifndef WRLCLIENT_H
#define WRLCLIENT_H

#include "network/wrlprotocol.h"

#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QVector>

class QNetworkReply;
class QTimer;

/**
 * @brief The transport for the World Radio League Developer API: HTTPS, bearer key, no redirects,
 *        a 10 s transfer timeout. Everything it decides lives in Wrl:: (wrlprotocol.h).
 *
 * Main-thread object, one request at a time (busy()). Two jobs: validate() checks a key and lists
 * the account's logbooks, submit() creates one contact. Nothing is queued or retried: the operator
 * reads the outcome and presses Submit again if they want to. The key is passed to each call and
 * never stored here or logged.
 */
class WrlClient : public QObject {
    Q_OBJECT

public:
    explicit WrlClient(QObject *parent = nullptr);

    bool busy() const { return !m_reply.isNull(); }

    /// GET /me, then every page of GET /logbooks. Emits validated() once.
    void validate(const QString &apiKey);

    /// POST /contacts. An empty @p logbookId means the account's default logbook. Emits submitted()
    /// once, also when the contact cannot be built (nothing is sent then).
    void submit(const QString &apiKey, const QString &logbookId, const Wrl::Contact &contact);

signals:
    void validated(bool ok, const QString &message, const QVector<Wrl::Logbook> &logbooks);
    void submitted(const Wrl::Result &result);

private:
    QNetworkReply *post(const QString &path, const QByteArray &body);
    QNetworkReply *get(const QString &path);
    QNetworkRequest makeRequest(const QString &path) const;

    void onMeFinished();
    void onLogbooksFinished();
    void onContactFinished();
    void fetchLogbookPage(const QString &cursor);
    void finishValidation(bool ok, const QString &message);

    // Proof that WRL does not hold up the main thread (where CAT replies are parsed and commands
    // start). Only with qk4.wrl debug on: a 10 ms timer runs while a request is in flight and the
    // worst lateness it sees is logged with the round trip. Off, it costs one isDebugEnabled() check.
    void startStallProbe();
    void finishStallProbe(const char *what);
    void onStallProbe();

    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QTimer *m_stallProbe = nullptr;
    QElapsedTimer m_roundTrip;
    QElapsedTimer m_sinceProbe;
    qint64 m_worstLagMs = 0;
    // Held only while one request runs; cleared in finishValidation / onContactFinished.
    QString m_apiKey;
    QVector<Wrl::Logbook> m_books;
    int m_pages = 0;
};

#endif // WRLCLIENT_H
