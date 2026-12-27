#include "network/externallog.h"

#include <QRegularExpression>

namespace ExternalLog {

namespace {

QString adifField(const char *name, const QString &value) {
    return QStringLiteral("<%1:%2>%3").arg(QLatin1String(name)).arg(value.toUtf8().size()).arg(value);
}

} // namespace

QString serviceName(Service service) {
    switch (service) {
    case Service::Wrl:
        return QStringLiteral("WRL");
    case Service::Qrz:
        return QStringLiteral("QRZ");
    case Service::Cloudlog:
        return QStringLiteral("Cloudlog/Wavelog");
    }
    return QString();
}

bool isValidGrid(const QString &grid) {
    // The spec's own pattern for myGridsquare.
    static const QRegularExpression pattern(QStringLiteral("^[A-Ra-r]{2}(?:[0-9]{2}(?:[A-Xa-x]{2}(?:[0-9]{2})?)?)?$"));
    return pattern.match(grid).hasMatch();
}

QString problem(const Contact &contact, const QString &serviceName) {
    if (contact.call.trimmed().isEmpty())
        return QStringLiteral("Enter the callsign.");
    if (contact.freqHz <= 0)
        return QStringLiteral("The radio has not reported a frequency.");
    if (contact.band.isEmpty())
        return QStringLiteral("The radio frequency is not in an amateur band %1 recognises.").arg(serviceName);
    if (contact.mode.trimmed().isEmpty())
        return QStringLiteral("Choose the mode.");
    if (!contact.utc.isValid())
        return QStringLiteral("There is no valid time.");
    return QString();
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
    const QString rstSent = contact.rstSent.trimmed();
    if (!rstSent.isEmpty())
        record += adifField("RST_SENT", rstSent);
    const QString rstRcvd = contact.rstRcvd.trimmed();
    if (!rstRcvd.isEmpty())
        record += adifField("RST_RCVD", rstRcvd);
    const QString station = contact.stationCall.trimmed().toUpper();
    if (!station.isEmpty())
        record += adifField("STATION_CALLSIGN", station);
    const QString grid = contact.myGrid.trimmed().toUpper();
    if (isValidGrid(grid))
        record += adifField("MY_GRIDSQUARE", grid);
    record += adifField("PROGRAMID", QString::fromLatin1(kProgramId));
    // A line break would end the field early in some ADIF readers; the note is one line there.
    // Last, because lengths are in bytes and Cloudlog's reader counts characters: a note with an
    // accent would make it read on into the next field.
    const QString note = contact.note.trimmed().simplified();
    if (!note.isEmpty())
        record += adifField("COMMENT", note);
    return record + QStringLiteral("<EOR>");
}

QString scrubbed(const QString &text, const QString &apiKey) {
    if (!apiKey.isEmpty() && text.contains(apiKey))
        return QString();
    return text.left(kScrubbedTextMax);
}

QString uncertainText(const QString &serviceName, const QString &because) {
    return QStringLiteral("Not confirmed (%1). The contact may be on %2: check there before sending it again.")
        .arg(because, serviceName);
}

Result resultFromTransportFailure(const QString &serviceName, bool sent, const QString &detail) {
    Result result;
    if (sent) {
        result.outcome = Outcome::Uncertain;
        result.code = QString::fromLatin1(kCodeNoAnswer);
        result.message = uncertainText(serviceName, QStringLiteral("no answer from %1: %2").arg(serviceName, detail));
    } else {
        result.outcome = Outcome::NotSent;
        result.code = QString::fromLatin1(kCodeNothingSent);
        result.message = QStringLiteral("Could not reach %1 (%2). Nothing was sent.").arg(serviceName, detail);
    }
    return result;
}

} // namespace ExternalLog
