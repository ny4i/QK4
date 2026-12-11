#ifndef QRZPROTOCOL_H
#define QRZPROTOCOL_H

#include "network/externallog.h"

#include <QByteArray>
#include <QMap>
#include <QString>

/**
 * @brief QRZ Logbook API, the pure half: what QK4 sends and how it reads the answer. No sockets,
 *        no widgets, QtCore only, so every rule here is unit-tested (tests/test_qrzprotocol.cpp).
 *        QrzClient does the transport.
 *
 * One endpoint, `POST https://logbook.qrz.com/api`, a form body `KEY=<api key>&ACTION=INSERT&ADIF=
 * <one QSO as ADIF>` (or `ACTION=STATUS`), and an answer that is form-style text, not JSON:
 *
 *   RESULT=OK&LOGID=130877825&COUNT=1     inserted (LOGIDS in the guide's example: both are read)
 *   RESULT=REPLACE&LOGID=...&COUNT=1      replaced
 *   RESULT=FAIL&REASON=...                refused (a duplicate, a bad call)
 *   RESULT=AUTH&REASON=...                the key is wrong, or the account has no QRZ logbook access
 *
 * An API key belongs to one logbook (one per callsign), so there is no logbook to choose. QK4 only
 * inserts: it keeps no log, so it never learns a LOGID it would need to edit or delete.
 * Reference: TR4W's uQRZLogbookClient.pas.
 */
namespace Qrz {

constexpr const char *kUrl = "https://logbook.qrz.com/api";

/// "QK4/<version> (<call>)", cut to 127 characters as QRZ asks.
QString userAgent(const QString &call, const QString &version);

/// The contact as one ADIF record, ending in <EOR>. Mode, band, frequency, UTC date and time are
/// always present; the station call, grid and comment only when the contact has them. Modes that
/// ADIF names as a submode (PSK31, PSK63, JS8) are sent as their ADIF mode plus SUBMODE.
QString adifRecord(const ExternalLog::Contact &contact);

/// The form body: KEY, ACTION and, when @p adif is not empty, ADIF, percent-encoded.
QByteArray formBody(const QString &apiKey, const QString &action, const QString &adif = QString());

/// What a QRZ answer said. `valid` is false when no RESULT= was found. Names are upper-cased.
struct Reply {
    bool valid = false;
    QString result; // upper-cased: OK, REPLACE, FAIL, AUTH
    QString logId;
    QString reason;
    int count = -1; // -1 when absent or not a number
    QMap<QString, QString> fields;
};
Reply parseReply(const QByteArray &body);

/// The answer to ACTION=INSERT, from the HTTP status and body.
///  OK or REPLACE with a numeric LOGID (and COUNT 1 when given) -> Logged
///  FAIL naming a duplicate                                     -> Logged (duplicate)
///  FAIL, any other reason; AUTH; 401/403; any other 4xx        -> Rejected
///  429                                                         -> NotSent
///  5xx, an HTTP 200 that carries no RESULT, anything unreadable -> Uncertain
/// @p apiKey is scrubbed from every text that reaches the operator.
ExternalLog::Result decodeInsertReply(int status, const QByteArray &body, const QString &apiKey);

/// The answer to ACTION=STATUS. True when the key was accepted; @p message says so, or why not.
bool decodeStatus(int status, const QByteArray &body, const QString &apiKey, QString *message);

} // namespace Qrz

#endif // QRZPROTOCOL_H
