#ifndef EXTERNALLOG_H
#define EXTERNALLOG_H

#include <QDateTime>
#include <QString>

/**
 * @brief What every external logger (World Radio League, QRZ Logbook, Cloudlog / Wavelog) shares:
 *        the contact the operator logs, the outcome of sending it, and the rules they apply alike.
 *        QtCore only, so it is unit-tested with the protocol files (tests/test_wrlprotocol.cpp).
 *
 * Exactly one service is active at a time (RadioSettings::activeExternalLogger()); QK4 keeps no
 * log, so a contact is created once and never edited or deleted.
 */
namespace ExternalLog {

enum class Service { Wrl, Qrz, Cloudlog }; // Cloudlog is Wavelog too: one API

/// As messages to the operator name it: "WRL", "QRZ", "Cloudlog/Wavelog".
QString serviceName(Service service);

/// Sent as the program id: WRL's `programId` and the ADIF PROGRAMID.
constexpr const char *kProgramId = "QK4";

/// WRL's limit on each signal report, applied to all three services.
constexpr int kRstMax = 10;

/// One contact as the operator logs it. Frequency, mode and time come from the radio and the clock.
struct Contact {
    QString call;
    QString note;
    qint64 freqHz = 0;
    QString band; // "20m": the service requires it
    QString mode;
    QString rstSent; // signal reports; an empty one is not sent
    QString rstRcvd;
    QDateTime utc;
    QString stationCall; // empty: the service uses the account's callsign
    QString myGrid;      // sent only when isValidGrid()
};

/// True for a Maidenhead locator of 2, 4, 6 or 8 characters (WRL's pattern for myGridsquare). An
/// invalid one would make WRL refuse the whole contact, so it is left out of both services' requests.
bool isValidGrid(const QString &grid);

/// Why @p contact cannot be sent (operator-readable), or an empty string when it can: no call, no
/// frequency, no band, no mode, no time. @p serviceName is shown in the band message.
QString problem(const Contact &contact, const QString &serviceName);

/// The contact as one ADIF record, ending in <EOR>. Mode, band, frequency, UTC date and time are
/// always present; the reports, station call, grid and comment only when the contact has them. Modes that
/// ADIF names as a submode (PSK31, PSK63, JS8) are sent as their ADIF mode plus SUBMODE.
QString adifRecord(const Contact &contact);

/// What happened to a contact, from the operator's side.
enum class Outcome {
    Logged,    // the service has it: created, or already there (a duplicate)
    NotSent,   // the service did not take it and a retry is safe: rate limit, or nothing left this computer
    Rejected,  // the service refused it: fix the cause, then try again
    Uncertain, // the request may have been stored: look at the service before sending again
};

struct Result {
    Outcome outcome = Outcome::Rejected;
    int status = 0;        // HTTP status, 0 when no answer arrived
    QString code;          // the service's error code, or ours (see the transport codes below)
    QString message;       // one line for the operator, never contains the key
    int retryAfterSec = 0; // 429 only, from Retry-After
    bool duplicate = false;
};

/// Codes the transport reports in place of an HTTP answer.
constexpr const char *kCodeNothingSent = "NOTHING_SENT";
constexpr const char *kCodeNoAnswer = "NO_ANSWER";

/// A service's own words are shown to the operator, so a text that carries the key never is, and
/// nothing long gets through.
constexpr int kScrubbedTextMax = 200;
QString scrubbed(const QString &text, const QString &apiKey);

/// "Not confirmed (...). The contact may be on <service>: check there before sending it again."
QString uncertainText(const QString &serviceName, const QString &because);

/// A POST that got no HTTP answer. @p sent says whether any of it could have left this computer:
/// a refused connection, an unknown host or a failed TLS handshake did not (NotSent); a timeout or
/// a dropped connection may have (Uncertain).
Result resultFromTransportFailure(const QString &serviceName, bool sent, const QString &detail);

} // namespace ExternalLog

#endif // EXTERNALLOG_H
