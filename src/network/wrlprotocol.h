#ifndef WRLPROTOCOL_H
#define WRLPROTOCOL_H

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QVector>

/**
 * @brief World Radio League Developer API (v1.1.0), the pure half: what QK4 sends and how it reads
 *        the answer. No sockets, no widgets, QtCore only, so every rule here is unit-tested
 *        (tests/test_wrlprotocol.cpp). WrlClient does the transport.
 *
 * Spec: https://api.worldradioleague.com/v1/openapi.json. QK4 only creates contacts: it keeps no
 * log, so there is nothing to edit or delete later.
 */
namespace Wrl {

/// Sent as `programId`, which the API requires on every contact (the ADIF PROGRAMID).
constexpr const char *kProgramId = "QK4";

/// The API's own limit on `notes`, counted in characters (code points), not UTF-16 units.
constexpr int kNotesMax = 2000;

/// One contact as the operator logs it. Frequency, mode and time come from the radio and the clock.
struct Contact {
    QString call;
    QString note;
    qint64 freqHz = 0;
    QString band; // "20m": WRL requires it and trusts the frequency over it
    QString mode;
    QDateTime utc;
    QString stationCall; // empty: WRL uses the account's callsign
    QString myGrid;      // sent as myGridsquare only when isValidGrid()
};

/// True for a Maidenhead locator WRL accepts: 2, 4, 6 or 8 characters (spec pattern for
/// myGridsquare). An invalid one would make WRL refuse the whole contact, so it is left out instead.
bool isValidGrid(const QString &grid);

/// Cuts @p text to at most kNotesMax code points, never between the halves of a surrogate pair.
QString limitNotes(const QString &text);

/// The JSON body of POST /contacts. Optional fields that are empty are left out: WRL rejects
/// unknown fields and its schema has no null for them. Returns an empty array and sets @p error
/// (operator-readable) when the contact cannot be sent: no call, no frequency, no band, no mode.
/// @p logbookId empty means the account's default logbook.
QByteArray contactBody(const Contact &contact, const QString &logbookId, QString *error);

/// What happened to a contact, from the operator's side.
enum class Outcome {
    Logged,    // WRL has it: created, or already there (DUPLICATE_CONTACT)
    NotSent,   // WRL did not take it and a retry is safe: rate limit, or nothing left this computer
    Rejected,  // WRL refused it: fix the cause, then try again
    Uncertain, // the request may have been stored: look on WRL before sending again
};

struct Result {
    Outcome outcome = Outcome::Rejected;
    int status = 0;        // HTTP status, 0 when no answer arrived
    QString code;          // WRL's error.code, or ours (see transportCodes below)
    QString message;       // one line for the operator, never contains the key
    int retryAfterSec = 0; // 429 only, from Retry-After
    bool duplicate = false;
};

/// Codes the transport reports in place of an HTTP answer (the client passes them to
/// resultFromTransportFailure).
constexpr const char *kCodeNothingSent = "NOTHING_SENT";
constexpr const char *kCodeNoAnswer = "NO_ANSWER";

/// The answer to POST /contacts, from the HTTP status, body and Retry-After header.
///  201 with data.id          -> Logged
///  409 DUPLICATE_CONTACT     -> Logged (duplicate): WRL already holds it
///  429                       -> NotSent, with Retry-After
///  201 without data.id, unreadable 2xx, 3xx, 5xx -> Uncertain
///  any other 4xx             -> Rejected, with WRL's error.code
/// @p apiKey is scrubbed from every text that reaches the operator.
Result decodeContactReply(int status, const QByteArray &body, const QByteArray &retryAfter, const QString &apiKey);

/// A POST that got no HTTP answer. @p sent says whether any of it could have left this computer:
/// a refused connection, an unknown host or a failed TLS handshake did not (NotSent); a timeout or
/// a dropped connection may have (Uncertain).
Result resultFromTransportFailure(bool sent, const QString &detail);

struct Logbook {
    QString id;
    QString name;
};

/// Validate step 1: GET /me. Ok when the key was accepted; @p message says why not otherwise.
/// A body that is not WRL's envelope is not accepted.
bool decodeMe(int status, const QByteArray &body, const QString &apiKey, QString *message);

/// Validate step 2: one page of GET /logbooks, appended to @p books (locked logbooks skipped).
/// @p nextCursor is empty on the last page. False with @p message when the page is unusable.
bool decodeLogbooks(int status, const QByteArray &body, const QString &apiKey, QVector<Logbook> *books,
                    QString *nextCursor, QString *message);

} // namespace Wrl

#endif // WRLPROTOCOL_H
