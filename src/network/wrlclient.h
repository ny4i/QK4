#ifndef WRLCLIENT_H
#define WRLCLIENT_H

#include "network/externallogclient.h"
#include "network/wrlprotocol.h"

#include <QVector>

/**
 * @brief The transport for the World Radio League Developer API: HTTPS, bearer key, no redirects,
 *        a 10 s transfer timeout. Everything it decides lives in Wrl:: (wrlprotocol.h).
 *
 * One request at a time (busy(), submitted() are in ExternalLogClient). Two jobs: validate() checks a key and lists
 * the account's logbooks, submit() creates one contact. Nothing is queued or retried: the operator
 * reads the outcome and presses Submit again if they want to. The key is passed to each call and
 * never stored here or logged.
 */
class WrlClient : public ExternalLogClient {
    Q_OBJECT

public:
    explicit WrlClient(QObject *parent = nullptr);

    /// GET /me, then every page of GET /logbooks. Emits validated() once.
    void validate(const QString &apiKey);

    /// POST /contacts. An empty @p logbookId means the account's default logbook. Emits submitted()
    /// once, also when the contact cannot be built (nothing is sent then).
    void submit(const QString &apiKey, const QString &logbookId, const ExternalLog::Contact &contact);

signals:
    void validated(bool ok, const QString &message, const QVector<Wrl::Logbook> &logbooks);

private:
    QNetworkRequest makeRequest(const QString &path) const;

    void onMeFinished();
    void onLogbooksFinished();
    void onContactFinished();
    void fetchLogbookPage(const QString &cursor);
    void finishValidation(bool ok, const QString &message);

    // Held only while one request runs; cleared in finishValidation / onContactFinished.
    QString m_apiKey;
    QVector<Wrl::Logbook> m_books;
    int m_pages = 0;
};

#endif // WRLCLIENT_H
