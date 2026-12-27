#include "network/qrzclient.h"

#include "logging/logcategories.h"

#include <QCoreApplication>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

namespace {
const QString kService = QStringLiteral("QRZ");
} // namespace

QrzClient::QrzClient(QObject *parent) : ExternalLogClient(&lcQrz, parent) {}

QNetworkRequest QrzClient::makeRequest(const QString &stationCall) const {
    QNetworkRequest request{QUrl(QString::fromLatin1(Qrz::kUrl))};
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      Qrz::userAgent(stationCall, QCoreApplication::applicationVersion()));
    applyCommonRules(request);
    return request;
}

void QrzClient::validate(const QString &apiKey, const QString &stationCall) {
    if (busy()) {
        emit validated(false, QStringLiteral("Another QRZ request is still running."));
        return;
    }
    if (apiKey.trimmed().isEmpty()) {
        emit validated(false, QStringLiteral("Enter the API key first."));
        return;
    }
    m_apiKey = apiKey.trimmed();
    startStallProbe();
    QNetworkReply *reply = post(makeRequest(stationCall), Qrz::formBody(m_apiKey, QStringLiteral("STATUS")));
    connect(reply, &QNetworkReply::finished, this, &QrzClient::onStatusFinished);
}

void QrzClient::onStatusFinished() {
    QNetworkReply *reply = takeReply();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    bool ok = false;
    QString message;
    if (status == 0) {
        message = QStringLiteral("Could not reach QRZ: %1").arg(reply->errorString());
    } else {
        ok = Qrz::decodeStatus(status, reply->readAll(), m_apiKey, &message);
    }
    qCInfo(lcQrz) << "STATUS -> HTTP" << status << (ok ? "accepted" : "refused");
    m_apiKey.clear();
    finishStallProbe("Validate");
    emit validated(ok, message);
}

void QrzClient::submit(const QString &apiKey, const ExternalLog::Contact &contact) {
    ExternalLog::Result refusal;
    refusal.outcome = ExternalLog::Outcome::NotSent;
    if (busy()) {
        refusal.message = QStringLiteral("Another QRZ request is still running.");
        emit submitted(refusal);
        return;
    }
    const QString problem = ExternalLog::problem(contact, kService);
    if (!problem.isEmpty()) {
        refusal.code = QStringLiteral("INVALID_CONTACT");
        refusal.message = problem;
        emit submitted(refusal);
        return;
    }
    if (apiKey.trimmed().isEmpty()) {
        refusal.code = QStringLiteral("API_KEY_REQUIRED");
        refusal.message = QStringLiteral("There is no QRZ API key. Enter it under Options > External Loggers.");
        emit submitted(refusal);
        return;
    }
    m_apiKey = apiKey.trimmed();
    startStallProbe();
    QNetworkReply *reply = post(makeRequest(contact.stationCall),
                                Qrz::formBody(m_apiKey, QStringLiteral("INSERT"), ExternalLog::adifRecord(contact)));
    connect(reply, &QNetworkReply::finished, this, &QrzClient::onInsertFinished);
}

void QrzClient::onInsertFinished() {
    QNetworkReply *reply = takeReply();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    ExternalLog::Result result;
    if (status == 0) {
        result = ExternalLog::resultFromTransportFailure(kService, !nothingSent(reply->error()), reply->errorString());
    } else {
        result = Qrz::decodeInsertReply(status, reply->readAll(), m_apiKey);
    }
    qCInfo(lcQrz) << "INSERT -> HTTP" << status << "outcome" << static_cast<int>(result.outcome) << "code"
                  << result.code;
    m_apiKey.clear();
    finishStallProbe("Submit");
    emit submitted(result);
}
