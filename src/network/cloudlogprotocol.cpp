#include "network/cloudlogprotocol.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace Cloudlog {

using namespace ExternalLog;

namespace {

const QString kService = serviceName(Service::Cloudlog);

const QString kKeyText = QStringLiteral(
    "The server did not accept the API key. It must be a read and write key: check it under Options > External "
    "Loggers.");
const QString kV2TokenText = QStringLiteral(
    "This is a Wavelog API v2 token (wl2_). QK4 needs a v1 key: create a read and write key on the server's API page.");
const QString kNotFoundText =
    QStringLiteral("There is no Cloudlog or Wavelog API at that address (HTTP 404). Check the address; some sites need "
                   "/index.php at the end of it.");

QString redirectText(int status) {
    return QStringLiteral("The server redirects to another address, which QK4 does not follow (HTTP %1). Enter the "
                          "address exactly as the browser shows it, including https://.")
        .arg(status);
}

// Wavelog's v1 calls answer a v2 token like any wrong key, so the token is recognized here.
QString keyRefusedText(const QString &apiKey) {
    return apiKey.startsWith(QLatin1String("wl2_")) ? kV2TokenText : kKeyText;
}

// The servers' documentation shows addresses with the API path, so one pasted from there works.
QString tidied(const QString &address) {
    static const QRegularExpression tail(QStringLiteral("(/+api(/+v[0-9]+)?)?/*$"));
    QString base = address.trimmed();
    return base.remove(tail);
}

// The servers write their messages for a web page.
QString withoutMarkup(QString text) {
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    return text.replace(tag, QStringLiteral(" ")).simplified();
}

QString messagesText(const QJsonObject &root) {
    QStringList parts;
    const QJsonArray messages = root.value(QLatin1String("messages")).toArray();
    for (const QJsonValue &message : messages) {
        const QString text = withoutMarkup(message.toString());
        if (!text.isEmpty())
            parts.append(text);
    }
    return parts.join(QStringLiteral("; "));
}

QString withReason(const QString &sentence, const QString &reason, const QString &apiKey) {
    const QString shown = scrubbed(reason, apiKey);
    return shown.isEmpty() ? sentence + QLatin1Char('.') : sentence + QStringLiteral(": ") + shown;
}

void setUncertain(Result &result, const QString &code, const QString &because) {
    result.outcome = Outcome::Uncertain;
    result.code = code;
    result.message = uncertainText(kService, because);
}

// The server read the contact and did not take it.
void setNotImported(Result &result, const QString &reason, const QString &apiKey) {
    // Cloudlog says "Duplicate", Wavelog "Duplicate for <call>" in the server's language. A
    // translated one is not recognized and reads as refused, with the server's words.
    if (reason.contains(QLatin1String("duplicate"), Qt::CaseInsensitive)) {
        result.outcome = Outcome::Logged;
        result.duplicate = true;
        result.code = QStringLiteral("DUPLICATE");
        result.message = QStringLiteral("%1 already has this contact.").arg(kService);
        return;
    }
    result.outcome = Outcome::Rejected;
    result.code = QStringLiteral("IMPORT_REJECTED");
    result.message = withReason(QStringLiteral("%1 refused the contact").arg(kService), reason, apiKey);
}

// 401 covers a bad key, a read-only key (Cloudlog) and a station that is not the key owner's. The
// station text also contains "API key", so it is tested first.
void setUnauthorized(Result &result, const QString &reason, const QString &apiKey) {
    if (reason.contains(QLatin1String("does not belong"), Qt::CaseInsensitive)) {
        result.code = QStringLiteral("STATION_NOT_OWNED");
        result.message = QStringLiteral("The station location does not belong to the API key's owner. Validate and "
                                        "choose it again under Options > External Loggers.");
    } else if (reason.isEmpty() || reason.contains(QLatin1String("api key"), Qt::CaseInsensitive)) {
        result.code = QStringLiteral("AUTH");
        result.message = keyRefusedText(apiKey);
    } else {
        result.code = QStringLiteral("UNAUTHORIZED");
        result.message = withReason(QStringLiteral("%1 refused the contact").arg(kService), reason, apiKey);
    }
}

} // namespace

QString Station::label() const {
    if (name.isEmpty())
        return call.isEmpty() ? QStringLiteral("Station %1").arg(id) : call;
    return call.isEmpty() ? name : QStringLiteral("%1 (%2)").arg(name, call);
}

QString addressProblem(const QString &address, bool allowHttp) {
    const QString base = tidied(address);
    if (base.isEmpty())
        return QStringLiteral("Enter the server address first.");
    const QUrl url(base, QUrl::StrictMode);
    const bool https = url.scheme() == QLatin1String("https");
    const bool http = url.scheme() == QLatin1String("http");
    if (!url.isValid() || url.host().isEmpty() || !(https || http))
        return QStringLiteral("The server address must look like https://log.example.com.");
    if (url.hasQuery() || url.hasFragment() || !url.userInfo().isEmpty())
        return QStringLiteral("The server address must not contain a user name, \"?\" or \"#\".");
    if (http && !allowHttp)
        return QStringLiteral("The address is http://, which sends the API key unencrypted. Use https://, or tick "
                              "\"Allow unencrypted http\" for a server on your own network.");
    return QString();
}

QUrl siteUrl(const QString &address) {
    if (!addressProblem(address, true).isEmpty())
        return QUrl();
    QUrl url(tidied(address), QUrl::StrictMode);
    url.setPath(QStringLiteral("/"));
    return url;
}

QUrl qsoUrl(const QString &address) {
    return QUrl(tidied(address) + QStringLiteral("/api/qso"), QUrl::StrictMode);
}

QUrl stationInfoUrl(const QString &address, const QString &apiKey) {
    // Encoded as one segment, so a key can never add to the path.
    return QUrl(tidied(address) + QStringLiteral("/api/station_info/") +
                    QString::fromLatin1(QUrl::toPercentEncoding(apiKey)),
                QUrl::StrictMode);
}

QByteArray qsoBody(const QString &apiKey, const QString &stationId, const Contact &contact) {
    Contact sent = contact;
    sent.stationCall.clear();
    sent.myGrid.clear();
    const QJsonObject body{{QStringLiteral("key"), apiKey},
                           {QStringLiteral("station_profile_id"), stationId},
                           {QStringLiteral("type"), QStringLiteral("adif")},
                           {QStringLiteral("string"), adifRecord(sent)}};
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

Result decodeQsoReply(int status, const QByteArray &body, const QByteArray &retryAfter, const QString &apiKey) {
    Result result; // Rejected unless a branch says otherwise
    result.status = status;
    const QString httpCode = QStringLiteral("HTTP_%1").arg(status);

    if (status == 429) {
        result.outcome = Outcome::NotSent;
        result.code = QStringLiteral("RATE_LIMITED");
        result.retryAfterSec = retryAfter.trimmed().toInt();
        result.message =
            result.retryAfterSec > 0
                ? QStringLiteral("The server is rate limiting. Nothing was logged; try again in %1 seconds.")
                      .arg(result.retryAfterSec)
                : QStringLiteral("The server is rate limiting. Nothing was logged; try again shortly.");
        return result;
    }
    if (status >= 300 && status < 400 && status != 303) { // 303: handled, and the result is elsewhere
        result.code = QStringLiteral("REDIRECT");
        result.message = redirectText(status);
        return result;
    }

    const QJsonDocument document = QJsonDocument::fromJson(body);
    const QJsonObject root = document.object(); // empty when the body is not a JSON object
    const QString state = root.value(QLatin1String("status")).toString();
    const QString reason = withoutMarkup(root.value(QLatin1String("reason")).toString());

    if (status == 401) {
        setUnauthorized(result, reason, apiKey);
        return result;
    }
    if (status == 403) {
        result.code = QStringLiteral("AUTH");
        result.message = keyRefusedText(apiKey);
        return result;
    }
    if (status == 400 && state == QLatin1String("abort")) {
        setNotImported(result, messagesText(root), apiKey);
        return result;
    }
    if (status >= 400 && status < 500) {
        result.code = httpCode;
        result.message = status == 404
                             ? kNotFoundText
                             : withReason(QStringLiteral("%1 refused the contact (HTTP %2)").arg(kService).arg(status),
                                          reason, apiKey);
        return result;
    }
    if (status != 200 && status != 201) {
        setUncertain(result, httpCode, QStringLiteral("the server answered HTTP %1").arg(status));
        return result;
    }
    if (state == QLatin1String("failed")) { // HTTP 200: the server could not read the request
        result.code = QStringLiteral("REQUEST_REFUSED");
        result.message = withReason(QStringLiteral("%1 refused the request").arg(kService), reason, apiKey);
        return result;
    }

    if (status == 201 && state == QLatin1String("created")) {
        // One record went out; the count says whether it was taken.
        const QJsonValue imported = root.value(QLatin1String("imported_count")); // Cloudlog
        const QJsonValue parsed = root.value(QLatin1String("adif_count"));       // Wavelog, with adif_errors
        const QJsonValue errors = root.value(QLatin1String("adif_errors"));
        const bool wavelog = parsed.isDouble() && errors.isDouble();
        const int taken = imported.isDouble() ? imported.toInt(-1) : wavelog ? parsed.toInt(-1) : -1;
        const bool refused = taken == 0 || (!imported.isDouble() && wavelog && errors.toInt() > 0);
        if (refused) {
            setNotImported(result, messagesText(root), apiKey);
            return result;
        }
        if (taken == 1) {
            result.outcome = Outcome::Logged;
            result.message = QStringLiteral("Logged to %1.").arg(kService);
            return result;
        }
    }
    setUncertain(result, QStringLiteral("INVALID_RESPONSE"), QStringLiteral("the server's answer was unreadable"));
    return result;
}

bool decodeStations(int status, const QByteArray &body, const QString &apiKey, QVector<Station> *stations,
                    QString *message) {
    stations->clear();
    if (status == 401 || status == 403) {
        *message = keyRefusedText(apiKey);
        return false;
    }
    if (status >= 300 && status < 400) {
        *message = redirectText(status);
        return false;
    }
    if (status == 404) {
        *message = kNotFoundText;
        return false;
    }
    if (status != 200) {
        *message = QStringLiteral("The server answered HTTP %1.").arg(status);
        return false;
    }
    const QJsonDocument document = QJsonDocument::fromJson(body);
    if (!document.isArray()) {
        *message = QStringLiteral("The server's answer is not a station list. Check the address; some sites need "
                                  "/index.php at the end of it.");
        return false;
    }
    static const QRegularExpression digits(QStringLiteral("^[0-9]+$"));
    const QJsonArray list = document.array();
    for (const QJsonValue &value : list) {
        const QJsonObject item = value.toObject();
        Station station;
        // A string from some servers and a number from others.
        station.id = item.value(QLatin1String("station_id")).toVariant().toString().trimmed();
        if (!digits.match(station.id).hasMatch())
            continue;
        station.name = scrubbed(item.value(QLatin1String("station_profile_name")).toString().trimmed(), apiKey);
        station.call = scrubbed(item.value(QLatin1String("station_callsign")).toString().trimmed(), apiKey);
        stations->append(station);
    }
    if (stations->isEmpty()) {
        *message = QStringLiteral("The API key was accepted, but its account has no station location. Create one on "
                                  "the server first.");
        return false;
    }
    *message = QStringLiteral("API key accepted. %1 station location(s) available.").arg(stations->size());
    return true;
}

} // namespace Cloudlog
