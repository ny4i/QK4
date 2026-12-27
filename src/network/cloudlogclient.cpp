#include "network/cloudlogclient.h"

#include "logging/logcategories.h"

#include <QNetworkReply>
#include <QNetworkRequest>

namespace {
const QString kService = ExternalLog::serviceName(ExternalLog::Service::Cloudlog);
// Longer than the shared rule: this is often a small computer at home, and an import does lookups.
constexpr int kServerTimeoutMs = 20000;
} // namespace

CloudlogClient::CloudlogClient(QObject *parent) : ExternalLogClient(&lcCloudlog, parent) {}

QNetworkRequest CloudlogClient::makeRequest(const QUrl &url) {
    QNetworkRequest request{url};
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("QK4"));
    request.setRawHeader("Accept", "application/json");
    applyCommonRules(request);
    request.setTransferTimeout(kServerTimeoutMs);
    return request;
}

QString CloudlogClient::transportError(const QNetworkReply *reply) const {
    // Qt's text can name the address, and station_info's address carries the key, encoded.
    const QString text = reply->errorString();
    if (text.contains(QString::fromLatin1(QUrl::toPercentEncoding(m_apiKey))))
        return QStringLiteral("network error");
    const QString shown = ExternalLog::scrubbed(text, m_apiKey);
    return shown.isEmpty() ? QStringLiteral("network error") : shown;
}

void CloudlogClient::validate(const Server &server) {
    if (busy()) {
        emit validated(false, QStringLiteral("Another request is still running."), {});
        return;
    }
    const QString problem = Cloudlog::addressProblem(server.address, server.allowHttp);
    if (!problem.isEmpty()) {
        emit validated(false, problem, {});
        return;
    }
    if (server.apiKey.trimmed().isEmpty()) {
        emit validated(false, QStringLiteral("Enter the API key first."), {});
        return;
    }
    m_apiKey = server.apiKey.trimmed();
    startStallProbe();
    QNetworkReply *reply = get(makeRequest(Cloudlog::stationInfoUrl(server.address, m_apiKey)));
    connect(reply, &QNetworkReply::finished, this, &CloudlogClient::onStationsFinished);
}

void CloudlogClient::onStationsFinished() {
    QNetworkReply *reply = takeReply();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    bool ok = false;
    QString message;
    QVector<Cloudlog::Station> stations;
    if (status == 0)
        message = QStringLiteral("Could not reach the server: %1").arg(transportError(reply));
    else
        ok = Cloudlog::decodeStations(status, reply->readAll(), m_apiKey, &stations, &message);
    qCInfo(lcCloudlog) << "station_info -> HTTP" << status << (ok ? "accepted" : "refused") << "stations"
                       << stations.size();
    m_apiKey.clear();
    finishStallProbe("Validate");
    emit validated(ok, message, stations);
}

void CloudlogClient::submit(const Server &server, const QString &stationId, const ExternalLog::Contact &contact) {
    const auto refuse = [this](const QString &code, const QString &message) {
        ExternalLog::Result refusal;
        refusal.outcome = ExternalLog::Outcome::NotSent;
        refusal.code = code;
        refusal.message = message;
        emit submitted(refusal);
    };
    if (busy()) {
        refuse(QString(), QStringLiteral("Another request is still running."));
        return;
    }
    const QString problem = ExternalLog::problem(contact, kService);
    if (!problem.isEmpty()) {
        refuse(QStringLiteral("INVALID_CONTACT"), problem);
        return;
    }
    const QString addressProblem = Cloudlog::addressProblem(server.address, server.allowHttp);
    if (!addressProblem.isEmpty()) {
        refuse(QStringLiteral("INVALID_ADDRESS"), addressProblem);
        return;
    }
    if (server.apiKey.trimmed().isEmpty()) {
        refuse(QStringLiteral("API_KEY_REQUIRED"),
               QStringLiteral("There is no %1 API key. Enter it under Options > External Loggers.").arg(kService));
        return;
    }
    if (stationId.isEmpty()) {
        refuse(QStringLiteral("STATION_REQUIRED"),
               QStringLiteral("No station location is chosen. Choose it under Options > External Loggers."));
        return;
    }
    m_apiKey = server.apiKey.trimmed();
    startStallProbe();
    QNetworkRequest request = makeRequest(Cloudlog::qsoUrl(server.address));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    QNetworkReply *reply = post(request, Cloudlog::qsoBody(m_apiKey, stationId, contact));
    m_bytesLeft = false;
    connect(reply, &QNetworkReply::uploadProgress, this, [this](qint64 sent, qint64) {
        if (sent > 0)
            m_bytesLeft = true;
    });
    connect(reply, &QNetworkReply::finished, this, &CloudlogClient::onQsoFinished);
}

void CloudlogClient::onQsoFinished() {
    QNetworkReply *reply = takeReply();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    // WHY the second test: Qt 6.10 reports a refused plain-http POST as UnknownNetworkError, not
    // ConnectionRefusedError, so a server that is simply off would read as "may have been logged".
    const bool unsent =
        nothingSent(reply->error()) || (reply->error() == QNetworkReply::UnknownNetworkError && !m_bytesLeft);
    ExternalLog::Result result;
    if (status == 0)
        result = ExternalLog::resultFromTransportFailure(kService, !unsent, transportError(reply));
    else
        result = Cloudlog::decodeQsoReply(status, reply->readAll(), reply->rawHeader("Retry-After"), m_apiKey);
    qCInfo(lcCloudlog) << "qso -> HTTP" << status << "outcome" << static_cast<int>(result.outcome) << "code"
                       << result.code;
    m_apiKey.clear();
    finishStallProbe("Submit");
    emit submitted(result);
}
