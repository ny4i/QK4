#include "network/qrzprotocol.h"

#include <QUrl>

namespace Qrz {

using namespace ExternalLog;

namespace {

const QString kService = QStringLiteral("QRZ");
constexpr int kUserAgentMax = 127;

QString adifField(const char *name, const QString &value) {
    return QStringLiteral("<%1:%2>%3").arg(QLatin1String(name)).arg(value.toUtf8().size()).arg(value);
}

// True for a LOGID that is a positive decimal number.
bool isPositiveNumber(const QString &text) {
    bool ok = false;
    const qulonglong number = text.toULongLong(&ok);
    return ok && number > 0;
}

bool reasonIsDuplicate(const QString &reason) {
    // Only the word is matched, so a rewording of QRZ's sentence keeps working. But a
    // malformed-request complaint about a repeated ADIF field (observed in the wild as
    // something like "Duplicate field: COMMENT") also contains the word, and is NOT a QSO
    // QRZ already has - excluded so it reaches the operator as the real rejection reason
    // instead of a false "QRZ already has this contact" (a source review, 2026-12-14,
    // flagged the unqualified substring match as a false-positive risk; see tests below).
    if (reason.contains(QLatin1String("field"), Qt::CaseInsensitive))
        return false;
    return reason.contains(QLatin1String("duplicate"), Qt::CaseInsensitive);
}

QString reasonText(const Reply &reply, const QString &apiKey) {
    const QString reason = scrubbed(reply.reason, apiKey);
    return reason.isEmpty() ? QString() : QStringLiteral(": ") + reason;
}

const QString kAuthText = QStringLiteral(
    "QRZ did not accept the API key, or the account has no QRZ Logbook access. Check it under Options > External "
    "Loggers.");

} // namespace

QString userAgent(const QString &call, const QString &version) {
    QString agent = QStringLiteral("QK4/") + version;
    if (!call.trimmed().isEmpty())
        agent += QStringLiteral(" (") + call.trimmed() + QLatin1Char(')');
    return agent.left(kUserAgentMax);
}

QString adifRecord(const Contact &contact) {
    QString mode = contact.mode.trimmed().toUpper();
    QString submode;
    // ADIF has no PSK31 or JS8 mode: they are submodes of PSK and MFSK.
    if (mode == QLatin1String("PSK31") || mode == QLatin1String("PSK63")) {
        submode = mode;
        mode = QStringLiteral("PSK");
    } else if (mode == QLatin1String("JS8")) {
        submode = mode;
        mode = QStringLiteral("MFSK");
    }
    const QDateTime utc = contact.utc.toUTC();
    QString record = adifField("CALL", contact.call.trimmed().toUpper());
    record += adifField("QSO_DATE", utc.toString(QStringLiteral("yyyyMMdd")));
    record += adifField("TIME_ON", utc.toString(QStringLiteral("HHmmss")));
    record += adifField("BAND", contact.band);
    record += adifField("FREQ", QString::number(static_cast<double>(contact.freqHz) / 1.0e6, 'f', 6));
    record += adifField("MODE", mode);
    if (!submode.isEmpty())
        record += adifField("SUBMODE", submode);
    const QString station = contact.stationCall.trimmed().toUpper();
    if (!station.isEmpty())
        record += adifField("STATION_CALLSIGN", station);
    const QString grid = contact.myGrid.trimmed().toUpper();
    if (isValidGrid(grid))
        record += adifField("MY_GRIDSQUARE", grid);
    // A line break would end the field early in some ADIF readers; the note is one line there.
    const QString note = contact.note.trimmed().simplified();
    if (!note.isEmpty())
        record += adifField("COMMENT", note);
    record += adifField("PROGRAMID", QString::fromLatin1(kProgramId));
    return record + QStringLiteral("<EOR>");
}

QByteArray formBody(const QString &apiKey, const QString &action, const QString &adif) {
    QByteArray body = "KEY=" + QUrl::toPercentEncoding(apiKey) + "&ACTION=" + QUrl::toPercentEncoding(action);
    if (!adif.isEmpty())
        body += "&ADIF=" + QUrl::toPercentEncoding(adif);
    return body;
}

Reply parseReply(const QByteArray &body) {
    Reply reply;
    const QStringList pairs = QString::fromUtf8(body).trimmed().split(QLatin1Char('&'), Qt::SkipEmptyParts);
    for (const QString &pair : pairs) {
        const int equals = pair.indexOf(QLatin1Char('='));
        if (equals <= 0)
            continue;
        const QString name = pair.left(equals).trimmed().toUpper();
        const QString value = pair.mid(equals + 1).trimmed();
        reply.fields.insert(name, value);
        if (name == QLatin1String("RESULT")) {
            reply.result = value.toUpper();
            reply.valid = true;
        } else if (name == QLatin1String("LOGID") || name == QLatin1String("LOGIDS")) {
            // QRZ's guide shows LOGIDS in its INSERT example; a live INSERT answered LOGID. One
            // record goes out, so either way the value is that record's one id.
            reply.logId = value;
        } else if (name == QLatin1String("REASON")) {
            reply.reason = value;
        } else if (name == QLatin1String("COUNT")) {
            bool ok = false;
            const int count = value.toInt(&ok);
            if (ok)
                reply.count = count;
        }
    }
    return reply;
}

Result decodeInsertReply(int status, const QByteArray &body, const QString &apiKey) {
    Result result;
    result.status = status;
    if (status == 429) {
        result.outcome = Outcome::NotSent;
        result.code = QStringLiteral("RATE_LIMITED");
        result.message = QStringLiteral("QRZ is rate limiting. Nothing was logged; try again shortly.");
        return result;
    }
    if (status == 401 || status == 403) {
        result.code = QStringLiteral("AUTH");
        result.message = kAuthText;
        return result;
    }
    if (status >= 300 && status < 400) {
        result.code = QStringLiteral("REDIRECT");
        result.message =
            QStringLiteral("QRZ answered with a redirect, which QK4 does not follow (HTTP %1).").arg(status);
        return result;
    }
    if (status >= 400 && status < 500) {
        result.code = QStringLiteral("HTTP_%1").arg(status);
        result.message = QStringLiteral("QRZ refused the contact (HTTP %1).").arg(status);
        return result;
    }
    if (status != 200) {
        result.outcome = Outcome::Uncertain;
        result.code = QStringLiteral("HTTP_%1").arg(status);
        result.message = uncertainText(kService, QStringLiteral("QRZ answered HTTP %1").arg(status));
        return result;
    }

    const Reply reply = parseReply(body);
    if (!reply.valid) {
        result.outcome = Outcome::Uncertain;
        result.code = QStringLiteral("INVALID_RESPONSE");
        result.message = uncertainText(kService, QStringLiteral("QRZ's answer was unreadable"));
        return result;
    }
    if (reply.result == QLatin1String("OK") || reply.result == QLatin1String("REPLACE")) {
        // One record went out: the answer must name its LOGID, and a count, when given, is one.
        if (isPositiveNumber(reply.logId) && (reply.count == -1 || reply.count == 1)) {
            result.outcome = Outcome::Logged;
            result.message = QStringLiteral("Logged to QRZ.");
            return result;
        }
        result.outcome = Outcome::Uncertain;
        result.code = QStringLiteral("INVALID_RESPONSE");
        result.message = uncertainText(kService, QStringLiteral("QRZ did not name the stored contact"));
        return result;
    }
    if (reply.result == QLatin1String("AUTH")) {
        result.code = QStringLiteral("AUTH");
        result.message = kAuthText;
        return result;
    }
    if (reply.result == QLatin1String("FAIL")) {
        if (reasonIsDuplicate(reply.reason)) {
            result.outcome = Outcome::Logged;
            result.duplicate = true;
            result.code = QStringLiteral("DUPLICATE");
            result.message = QStringLiteral("QRZ already has this contact.");
            return result;
        }
        result.code = QStringLiteral("FAIL");
        result.message = QStringLiteral("QRZ refused the contact%1").arg(reasonText(reply, apiKey));
        return result;
    }
    result.outcome = Outcome::Uncertain;
    result.code = QStringLiteral("INVALID_RESPONSE");
    result.message =
        uncertainText(kService, QStringLiteral("QRZ answered RESULT=%1").arg(scrubbed(reply.result, apiKey)));
    return result;
}

bool decodeStatus(int status, const QByteArray &body, const QString &apiKey, QString *message) {
    QString text;
    bool ok = false;
    const Reply reply = parseReply(body);
    if (status == 401 || status == 403 || reply.result == QLatin1String("AUTH")) {
        text = kAuthText;
    } else if (status != 200 || !reply.valid) {
        text = QStringLiteral("QRZ gave an answer QK4 could not read (HTTP %1).").arg(status);
    } else if (reply.result == QLatin1String("OK")) {
        ok = true;
        text = QStringLiteral("API key accepted.");
    } else {
        text = QStringLiteral("QRZ refused the status request%1").arg(reasonText(reply, apiKey));
    }
    if (message)
        *message = text;
    return ok;
}

} // namespace Qrz
