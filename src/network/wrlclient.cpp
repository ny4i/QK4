#include "network/wrlclient.h"

#include "logging/logcategories.h"

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

namespace {

const QString kBaseUrl = QStringLiteral("https://api.worldradioleague.com/v1");
const QString kService = QStringLiteral("WRL");
// A logbook list is paged at 100. No account has 2000; a server that never stops paging must not
// keep the Validate button spinning.
constexpr int kMaxLogbookPages = 20;

} // namespace

WrlClient::WrlClient(QObject *parent) : ExternalLogClient(&lcWrl, parent) {}

QNetworkRequest WrlClient::makeRequest(const QString &path) const {
    QNetworkRequest request{QUrl(kBaseUrl + path)};
    request.setRawHeader("Authorization", "Bearer " + m_apiKey.toUtf8());
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("QK4"));
    request.setRawHeader("Accept", "application/json");
    applyCommonRules(request);
    return request;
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
    startStallProbe();
    QNetworkReply *reply = get(makeRequest(QStringLiteral("/me")));
    connect(reply, &QNetworkReply::finished, this, &WrlClient::onMeFinished);
}

void WrlClient::fetchLogbookPage(const QString &cursor) {
    QString path = QStringLiteral("/logbooks?limit=100");
    if (!cursor.isEmpty())
        path += QStringLiteral("&cursor=") + QString::fromLatin1(QUrl::toPercentEncoding(cursor));
    ++m_pages;
    QNetworkReply *reply = get(makeRequest(path));
    connect(reply, &QNetworkReply::finished, this, &WrlClient::onLogbooksFinished);
}

void WrlClient::finishValidation(bool ok, const QString &message) {
    finishStallProbe("Validate");
    const QVector<Wrl::Logbook> books = ok ? m_books : QVector<Wrl::Logbook>();
    m_apiKey.clear();
    m_books.clear();
    emit validated(ok, message, books);
}

void WrlClient::onMeFinished() {
    QNetworkReply *reply = takeReply();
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
    QNetworkReply *reply = takeReply();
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

void WrlClient::submit(const QString &apiKey, const QString &logbookId, const ExternalLog::Contact &contact) {
    if (busy()) {
        ExternalLog::Result result;
        result.outcome = ExternalLog::Outcome::NotSent;
        result.message = QStringLiteral("Another WRL request is still running.");
        emit submitted(result);
        return;
    }
    QString problem;
    const QByteArray body = Wrl::contactBody(contact, logbookId, &problem);
    if (body.isEmpty()) {
        ExternalLog::Result result;
        result.outcome = ExternalLog::Outcome::NotSent;
        result.code = QStringLiteral("INVALID_CONTACT");
        result.message = problem;
        emit submitted(result);
        return;
    }
    if (apiKey.trimmed().isEmpty()) {
        ExternalLog::Result result;
        result.outcome = ExternalLog::Outcome::NotSent;
        result.code = QStringLiteral("API_KEY_REQUIRED");
        result.message = QStringLiteral("There is no WRL API key. Enter it under Options > External Loggers.");
        emit submitted(result);
        return;
    }
    m_apiKey = apiKey.trimmed();
    startStallProbe();
    QNetworkReply *reply = post(makeRequest(QStringLiteral("/contacts")), body);
    connect(reply, &QNetworkReply::finished, this, &WrlClient::onContactFinished);
}

void WrlClient::onContactFinished() {
    QNetworkReply *reply = takeReply();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    ExternalLog::Result result;
    if (status == 0) {
        // No HTTP answer. Whether any of the request left this computer decides what we can tell
        // the operator: a duplicate is possible only if it did.
        result = ExternalLog::resultFromTransportFailure(kService, !nothingSent(reply->error()), reply->errorString());
    } else {
        result = Wrl::decodeContactReply(status, reply->readAll(), reply->rawHeader("Retry-After"), m_apiKey);
    }
    qCInfo(lcWrl) << "POST /contacts -> HTTP" << status << "outcome" << static_cast<int>(result.outcome) << "code"
                  << result.code;
    m_apiKey.clear();
    finishStallProbe("Submit");
    emit submitted(result);
}
