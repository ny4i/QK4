#ifndef CLOUDLOGPROTOCOL_H
#define CLOUDLOGPROTOCOL_H

#include "network/externallog.h"

#include <QByteArray>
#include <QString>
#include <QUrl>
#include <QVector>

/**
 * @brief Cloudlog / Wavelog API, the pure half: what QK4 sends and how it reads the answer. No
 *        sockets, no widgets, QtCore only (tests/test_cloudlogprotocol.cpp). CloudlogClient does the
 *        transport.
 *
 * Wavelog is a fork of Cloudlog and both serve the same two calls, on a server the operator runs:
 *
 *   POST <address>/api/qso                  {"key","station_profile_id","type":"adif","string":<ADIF>}
 *   GET  <address>/api/station_info/<key>   the station locations the key's owner has
 *
 * The key travels in the body or in the path, never in a header, so plain http:// exposes it.
 * Reference: TR4W's uCloudlogClient.pas, checked against both servers' Api.php and
 * Logbook_model.php (2026-12-27).
 */
namespace Cloudlog {

/// A station location (station profile): the server files each contact under one of these.
struct Station {
    QString id;
    QString name;
    QString call;

    /// "Home (NY4I)", or what there is of it.
    QString label() const;
};

/// Why @p address cannot be used (operator-readable), or an empty string when it can. It needs a
/// scheme; http:// is refused unless @p allowHttp.
QString addressProblem(const QString &address, bool allowHttp);

/// The request addresses. Blanks, trailing slashes and a trailing /api or /api/v2 on @p address are
/// dropped; any other path is kept, so an instance served through index.php is entered as
/// https://host/index.php. These are the v1 calls: Cloudlog has no v2, and Wavelog keeps v1.
QUrl qsoUrl(const QString &address);
QUrl stationInfoUrl(const QString &address, const QString &apiKey);

/// The site itself, for the operator's browser: the host (and port) of @p address, without any path.
/// Empty when the address cannot be used. Plain http:// is fine here, since no key is sent.
QUrl siteUrl(const QString &address);

/// The JSON body of a new contact. The station call and grid are left out on purpose: both servers
/// take them from the station location, and refuse the contact if ours differ from it (Cloudlog the
/// call, Wavelog the call or the grid).
QByteArray qsoBody(const QString &apiKey, const QString &stationId, const ExternalLog::Contact &contact);

/// The answer to POST /api/qso, from the HTTP status and body.
///  201 with one record taken (imported_count, or adif_count and no adif_errors) -> Logged
///  201 with none taken, or 400 "abort": naming a duplicate                      -> Logged (duplicate)
///                                       for any other reason                    -> Rejected
///  200 "failed"; 401; 403; a redirect; any other 4xx                            -> Rejected
///  429                                                                          -> NotSent
///  303, 5xx, anything unreadable                                                -> Uncertain
/// A 201 alone proves nothing: Cloudlog answers 201 to a contact it refused.
/// @p apiKey is scrubbed from every text that reaches the operator.
ExternalLog::Result decodeQsoReply(int status, const QByteArray &body, const QByteArray &retryAfter,
                                   const QString &apiKey);

/// The answer to GET /api/station_info. True when it was a list with at least one station, which is
/// then in @p stations; @p message says so, or why not.
bool decodeStations(int status, const QByteArray &body, const QString &apiKey, QVector<Station> *stations,
                    QString *message);

} // namespace Cloudlog

#endif // CLOUDLOGPROTOCOL_H
