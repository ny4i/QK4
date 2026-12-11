#include "network/externallog.h"

#include <QRegularExpression>

namespace ExternalLog {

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
