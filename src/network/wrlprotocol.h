#ifndef WRLPROTOCOL_H
#define WRLPROTOCOL_H

#include "network/externallog.h"

#include <QByteArray>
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

/// The API's own limit on `notes`, counted in characters (code points), not UTF-16 units.
constexpr int kNotesMax = 2000;

/// Cuts @p text to at most kNotesMax code points, never between the halves of a surrogate pair.
QString limitNotes(const QString &text);

/// The JSON body of POST /contacts. Optional fields that are empty are left out: WRL rejects
/// unknown fields and its schema has no null for them. Returns an empty array and sets @p error
/// (operator-readable) when the contact cannot be sent: no call, no frequency, no band, no mode.
/// @p logbookId empty means the account's default logbook.
QByteArray contactBody(const ExternalLog::Contact &contact, const QString &logbookId, QString *error);

/// The answer to POST /contacts, from the HTTP status, body and Retry-After header.
///  201 with data.id          -> Logged
///  409 DUPLICATE_CONTACT     -> Logged (duplicate): WRL already holds it
///  429                       -> NotSent, with Retry-After
///  201 without data.id, unreadable 2xx, 3xx, 5xx -> Uncertain
///  any other 4xx             -> Rejected, with WRL's error.code
/// @p apiKey is scrubbed from every text that reaches the operator.
ExternalLog::Result decodeContactReply(int status, const QByteArray &body, const QByteArray &retryAfter,
                                       const QString &apiKey);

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
