#include "network/wrlclient.h"

#include "logging/logcategories.h"

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

namespace {

const QString kBaseUrl = QStringLiteral("https://api.worldradioleague.com/v1");
constexpr int kTransferTimeoutMs = 10000;
// A logbook list is paged at 100. No account has 2000; a server that never stops paging must not
// keep the Validate button spinning.
constexpr int kMaxLogbookPages = 20;

// A failure that happened before any of the request could have reached WRL, so a retry cannot
// double-post. Everything else (timeout, dropped connection) may have arrived.
bool nothingSent(QNetworkReply::NetworkError error) {
    switch (error) {
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::SslHandshakeFailedError:
    case QNetworkReply::ProxyConnectionRefusedError:
    case QNetworkReply::ProxyNotFoundError:
        return true;
    default:
        return false;
    }
}

} // namespace

WrlClient::WrlClient(QObject *parent) : QObject(parent), m_network(this) {}

QNetworkRequest WrlClient::makeRequest(const QString &path) const {
    QNetworkRequest request{QUrl(kBaseUrl + path)};
    request.setRawHeader("Authorization", "Bearer " + m_apiKey.toUtf8());
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("QK4"));
    request.setRawHeader("Accept", "application/json");
    // A credential-bearing request is never followed to another place.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(kTransferTimeoutMs);
    return request;
}

QNetworkReply *WrlClient::get(const QString &path) {
    return m_network.get(makeRequest(path));
}

QNetworkReply *WrlClient::post(const QString &path, const QByteArray &body) {
    return m_network.post(makeRequest(path), body);
}

void WrlClient::validate(const QString &apiKey) {
    if (busy()) {
        emit validated(false, QStringLiteral("Another WRL request is still running."), {});
        return;
    }
    if (apiKey.trimmed().isEmpty()) {
        emit validated(false, QStringLiteral("Enter the API key first."), {});
        return;
    }
    m_apiKey = apiKey.trimmed();
    m_books.clear();
    m_pages = 0;
    m_reply = get(QStringLiteral("/me"));
    connect(m_reply, &QNetworkReply::finished, this, &WrlClient::onMeFinished);
}

void WrlClient::fetchLogbookPage(const QString &cursor) {
    QString path = QStringLiteral("/logbooks?limit=100");
    if (!cursor.isEmpty())
        path += QStringLiteral("&cursor=") + QString::fromLatin1(QUrl::toPercentEncoding(cursor));
    ++m_pages;
    m_reply = get(path);
    connect(m_reply, &QNetworkReply::finished, this, &WrlClient::onLogbooksFinished);
}

void WrlClient::finishValidation(bool ok, const QString &message) {
    const QVector<Wrl::Logbook> books = ok ? m_books : QVector<Wrl::Logbook>();
    m_apiKey.clear();
    m_books.clear();
    emit validated(ok, message, books);
}

void WrlClient::onMeFinished() {
    QNetworkReply *reply = m_reply;
    m_reply.clear(); // before any signal goes out, so a handler may start the next request
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 0) {
        finishValidation(false, QStringLiteral("Could not reach WRL: %1").arg(reply->errorString()));
        return;
    }
    QString message;
    const bool ok = Wrl::decodeMe(status, reply->readAll(), m_apiKey, &message);
    qCInfo(lcWrl) << "GET /me -> HTTP" << status << (ok ? "accepted" : "refused");
    if (!ok) {
        finishValidation(false, message);
        return;
    }
    fetchLogbookPage(QString());
}

void WrlClient::onLogbooksFinished() {
    QNetworkReply *reply = m_reply;
    m_reply.clear(); // before any signal goes out, so a handler may start the next request
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 0) {
        finishValidation(false, QStringLiteral("Could not reach WRL: %1").arg(reply->errorString()));
        return;
    }
    QString message;
    QString nextCursor;
    const bool ok = Wrl::decodeLogbooks(status, reply->readAll(), m_apiKey, &m_books, &nextCursor, &message);
    qCInfo(lcWrl) << "GET /logbooks -> HTTP" << status << "logbooks so far" << m_books.size();
    if (!ok) {
        finishValidation(false, message);
        return;
    }
    if (!nextCursor.isEmpty() && m_pages < kMaxLogbookPages) {
        fetchLogbookPage(nextCursor);
        return;
    }
    finishValidation(true, QStringLiteral("API key accepted. %1 logbook(s) available.").arg(m_books.size()));
}

void WrlClient::submit(const QString &apiKey, const QString &logbookId, const Wrl::Contact &contact) {
    if (busy()) {
        Wrl::Result result;
        result.outcome = Wrl::Outcome::NotSent;
        result.message = QStringLiteral("Another WRL request is still running.");
        emit submitted(result);
        return;
    }
    QString problem;
    const QByteArray body = Wrl::contactBody(contact, logbookId, &problem);
    if (body.isEmpty()) {
        Wrl::Result result;
        result.outcome = Wrl::Outcome::NotSent;
        result.code = QStringLiteral("INVALID_CONTACT");
        result.message = problem;
        emit submitted(result);
        return;
    }
    if (apiKey.trimmed().isEmpty()) {
        Wrl::Result result;
        result.outcome = Wrl::Outcome::NotSent;
        result.code = QStringLiteral("API_KEY_REQUIRED");
        result.message = QStringLiteral("There is no WRL API key. Enter it under Options > External Loggers.");
        emit submitted(result);
        return;
    }
    m_apiKey = apiKey.trimmed();
    m_reply = post(QStringLiteral("/contacts"), body);
    connect(m_reply, &QNetworkReply::finished, this, &WrlClient::onContactFinished);
}

void WrlClient::onContactFinished() {
    QNetworkReply *reply = m_reply;
    m_reply.clear(); // before any signal goes out, so a handler may start the next request
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    Wrl::Result result;
    if (status == 0) {
        // No HTTP answer. Whether any of the request left this computer decides what we can tell
        // the operator: a duplicate is possible only if it did.
        result = Wrl::resultFromTransportFailure(!nothingSent(reply->error()), reply->errorString());
    } else {
        result = Wrl::decodeContactReply(status, reply->readAll(), reply->rawHeader("Retry-After"), m_apiKey);
    }
    qCInfo(lcWrl) << "POST /contacts -> HTTP" << status << "outcome" << static_cast<int>(result.outcome) << "code"
                  << result.code;
    m_apiKey.clear();
    emit submitted(result);
}
