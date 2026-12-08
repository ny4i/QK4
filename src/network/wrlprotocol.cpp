#include "network/wrlprotocol.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace Wrl {

namespace {

constexpr int kScrubbedTextMax = 200;

// WRL's own words are shown to the operator, so a value that carries the key never is, and nothing
// long gets through.
QString scrubbed(const QString &text, const QString &apiKey) {
    if (!apiKey.isEmpty() && text.contains(apiKey))
        return QString();
    return text.left(kScrubbedTextMax);
}

// {data, meta, error}. Valid only when the body is a JSON object with those members.
struct Envelope {
    bool valid = false;
    QJsonValue data;
    QJsonObject meta;
    QString errorCode;
    QString errorMessage;
    QString errorField;
};

Envelope parseEnvelope(const QByteArray &body, const QString &apiKey) {
    Envelope envelope;
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return envelope;
    const QJsonObject root = doc.object();
    if (!root.contains(QStringLiteral("data")) || !root.contains(QStringLiteral("error")))
        return envelope;
    envelope.valid = true;
    envelope.data = root.value(QStringLiteral("data"));
    envelope.meta = root.value(QStringLiteral("meta")).toObject();
    const QJsonObject error = root.value(QStringLiteral("error")).toObject();
    envelope.errorCode = scrubbed(error.value(QStringLiteral("code")).toString(), apiKey);
    envelope.errorMessage = scrubbed(error.value(QStringLiteral("message")).toString(), apiKey);
    envelope.errorField = scrubbed(error.value(QStringLiteral("field")).toString(), apiKey);
    return envelope;
}

// What the operator reads for a refusal, chosen by WRL's code ("Branch on this, not on message").
// Only VALIDATION_ERROR quotes WRL's own words: they name the field to fix.
QString rejectionText(int status, const Envelope &envelope) {
    const QString &code = envelope.errorCode;
    if (code == QLatin1String("MISSING_CREDENTIALS") || code == QLatin1String("INVALID_KEY"))
        return QStringLiteral("WRL did not accept the API key. Check it under Options > External Loggers.");
    if (code == QLatin1String("KEY_REVOKED"))
        return QStringLiteral("This API key was revoked on WRL. Make a new one under Options > External Loggers.");
    if (code == QLatin1String("MEMBERSHIP_REQUIRED"))
        return QStringLiteral("The WRL account needs a membership to use the Developer API.");
    if (code == QLatin1String("INSUFFICIENT_SCOPE"))
        return QStringLiteral("This API key is not allowed to write contacts.");
    if (code == QLatin1String("IP_NOT_ALLOWED"))
        return QStringLiteral("WRL does not allow this computer's address for that API key.");
    if (code == QLatin1String("API_DISABLED"))
        return QStringLiteral("The Developer API is turned off for this WRL account.");
    if (code == QLatin1String("LOGBOOK_REQUIRED"))
        return QStringLiteral("WRL has no default logbook. Choose one under Options > External Loggers.");
    if (code == QLatin1String("CONFLICT"))
        return QStringLiteral("The chosen logbook is locked on WRL.");
    if (code == QLatin1String("NOT_FOUND"))
        return QStringLiteral("The chosen logbook was not found on WRL. Choose it again under Options > External "
                              "Loggers.");
    if (code == QLatin1String("PAYLOAD_TOO_LARGE"))
        return QStringLiteral("WRL says the contact is too large.");
    if (code == QLatin1String("VALIDATION_ERROR")) {
        QString text = QStringLiteral("WRL rejected the contact");
        if (!envelope.errorMessage.isEmpty())
            text += QStringLiteral(": ") + envelope.errorMessage;
        if (!envelope.errorField.isEmpty())
            text += QStringLiteral(" (") + envelope.errorField + QLatin1Char(')');
        return text;
    }
    if (!code.isEmpty())
        return QStringLiteral("WRL refused the contact (%1).").arg(code);
    return QStringLiteral("WRL refused the contact (HTTP %1).").arg(status);
}

QString uncertainText(const QString &because) {
    return QStringLiteral("Not confirmed (%1). The contact may be on WRL: check there before sending it again.")
        .arg(because);
}

} // namespace

bool isValidGrid(const QString &grid) {
    // The spec's own pattern for myGridsquare.
    static const QRegularExpression pattern(QStringLiteral("^[A-Ra-r]{2}(?:[0-9]{2}(?:[A-Xa-x]{2}(?:[0-9]{2})?)?)?$"));
    return pattern.match(grid).hasMatch();
}

QString limitNotes(const QString &text) {
    int codePoints = 0;
    int i = 0;
    while (i < text.size()) {
        if (++codePoints > kNotesMax)
            return text.left(i);
        i += (text.at(i).isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) ? 2 : 1;
    }
    return text;
}

QByteArray contactBody(const Contact &contact, const QString &logbookId, QString *error) {
    const QString call = contact.call.trimmed().toUpper();
    QString problem;
    if (call.isEmpty())
        problem = QStringLiteral("Enter the callsign.");
    else if (contact.freqHz <= 0)
        problem = QStringLiteral("The radio has not reported a frequency.");
    else if (contact.band.isEmpty())
        problem = QStringLiteral("The radio frequency is not in an amateur band WRL recognises.");
    else if (contact.mode.trimmed().isEmpty())
        problem = QStringLiteral("Choose the mode.");
    else if (!contact.utc.isValid())
        problem = QStringLiteral("There is no valid time.");
    if (!problem.isEmpty()) {
        if (error)
            *error = problem;
        return QByteArray();
    }

    QJsonObject body;
    body.insert(QStringLiteral("programId"), QString::fromLatin1(kProgramId));
    if (!logbookId.isEmpty())
        body.insert(QStringLiteral("logbookId"), logbookId);
    body.insert(QStringLiteral("call"), call);
    body.insert(QStringLiteral("timestamp"), contact.utc.toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ssZ")));
    body.insert(QStringLiteral("freq"), static_cast<double>(contact.freqHz) / 1.0e6);
    body.insert(QStringLiteral("band"), contact.band);
    body.insert(QStringLiteral("mode"), contact.mode.trimmed());
    const QString note = limitNotes(contact.note.trimmed());
    if (!note.isEmpty())
        body.insert(QStringLiteral("notes"), note);
    const QString station = contact.stationCall.trimmed().toUpper();
    if (!station.isEmpty())
        body.insert(QStringLiteral("stationCallsign"), station);
    const QString grid = contact.myGrid.trimmed();
    if (isValidGrid(grid))
        body.insert(QStringLiteral("myGridsquare"), grid);
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

Result decodeContactReply(int status, const QByteArray &body, const QByteArray &retryAfter, const QString &apiKey) {
    Result result;
    result.status = status;
    const Envelope envelope = parseEnvelope(body, apiKey);
    result.code = envelope.errorCode;

    if (status == 429) {
        result.outcome = Outcome::NotSent;
        result.code = QStringLiteral("RATE_LIMITED");
        bool ok = false;
        const int seconds = retryAfter.trimmed().toInt(&ok);
        result.retryAfterSec = ok && seconds > 0 ? seconds : 0;
        result.message = result.retryAfterSec > 0
                             ? QStringLiteral("WRL is rate limiting. Nothing was logged; try again in %1 s.")
                                   .arg(result.retryAfterSec)
                             : QStringLiteral("WRL is rate limiting. Nothing was logged; try again shortly.");
        return result;
    }
    if (status == 409 && envelope.errorCode == QLatin1String("DUPLICATE_CONTACT")) {
        result.outcome = Outcome::Logged;
        result.duplicate = true;
        result.message = QStringLiteral("WRL already has this contact.");
        return result;
    }
    if (status == 201) {
        // Created only when WRL names the stored contact. A 201 we cannot read may still be one.
        if (envelope.valid && envelope.data.isObject() &&
            !envelope.data.toObject().value(QStringLiteral("id")).toString().isEmpty()) {
            result.outcome = Outcome::Logged;
            result.message = QStringLiteral("Logged to WRL.");
            return result;
        }
        result.outcome = Outcome::Uncertain;
        result.code = QStringLiteral("INVALID_RESPONSE");
        result.message = uncertainText(QStringLiteral("WRL's answer was unreadable"));
        return result;
    }
    if (status >= 500 || status < 200 || (status >= 300 && status < 400) || (status >= 200 && status < 300)) {
        result.outcome = Outcome::Uncertain;
        if (result.code.isEmpty())
            result.code = QStringLiteral("HTTP_%1").arg(status);
        result.message = uncertainText(QStringLiteral("WRL answered HTTP %1").arg(status));
        return result;
    }
    // Any other 4xx: WRL read the request and refused it, nothing was stored.
    result.outcome = Outcome::Rejected;
    if (result.code.isEmpty())
        result.code = QStringLiteral("HTTP_%1").arg(status);
    result.message = rejectionText(status, envelope);
    return result;
}

Result resultFromTransportFailure(bool sent, const QString &detail) {
    Result result;
    if (sent) {
        result.outcome = Outcome::Uncertain;
        result.code = QString::fromLatin1(kCodeNoAnswer);
        result.message = uncertainText(QStringLiteral("no answer from WRL: %1").arg(detail));
    } else {
        result.outcome = Outcome::NotSent;
        result.code = QString::fromLatin1(kCodeNothingSent);
        result.message = QStringLiteral("Could not reach WRL (%1). Nothing was sent.").arg(detail);
    }
    return result;
}

bool decodeMe(int status, const QByteArray &body, const QString &apiKey, QString *message) {
    const Envelope envelope = parseEnvelope(body, apiKey);
    QString text;
    bool ok = false;
    if (!envelope.valid) {
        text = QStringLiteral("WRL gave an answer QK4 could not read (HTTP %1).").arg(status);
    } else if (status >= 200 && status < 300 && envelope.data.isObject()) {
        ok = true;
        text = QStringLiteral("API key accepted.");
    } else {
        text = rejectionText(status, envelope);
    }
    if (message)
        *message = text;
    return ok;
}

bool decodeLogbooks(int status, const QByteArray &body, const QString &apiKey, QVector<Logbook> *books,
                    QString *nextCursor, QString *message) {
    if (nextCursor)
        nextCursor->clear();
    const Envelope envelope = parseEnvelope(body, apiKey);
    if (!envelope.valid || !(status >= 200 && status < 300) || !envelope.data.isArray()) {
        if (message) {
            *message = envelope.valid && !(status >= 200 && status < 300)
                           ? rejectionText(status, envelope)
                           : QStringLiteral("WRL's logbook list could not be read (HTTP %1).").arg(status);
        }
        return false;
    }
    const QJsonArray items = envelope.data.toArray();
    for (const QJsonValue &item : items) {
        const QJsonObject book = item.toObject();
        const QString id = book.value(QStringLiteral("id")).toString();
        if (id.isEmpty() || book.value(QStringLiteral("isLocked")).toBool(false))
            continue; // a locked logbook refuses contacts
        books->append({id, book.value(QStringLiteral("name")).toString().left(kScrubbedTextMax)});
    }
    if (nextCursor)
        *nextCursor = envelope.meta.value(QStringLiteral("nextCursor")).toString();
    return true;
}

} // namespace Wrl
