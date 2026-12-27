#include <QtTest/QtTest>

#include "network/qrzprotocol.h"

using namespace ExternalLog;

namespace {

Contact sampleContact() {
    Contact c;
    c.call = " w1aw ";
    c.note = " POTA\nactivator ";
    c.freqHz = 14074000;
    c.band = "20m";
    c.mode = "FT8";
    c.utc = QDateTime(QDate(2026, 8, 5), QTime(14, 35, 12), Qt::UTC);
    c.stationCall = "k1abc";
    c.myGrid = "fn31";
    return c;
}

} // namespace

class TestQrzProtocol : public QObject {
    Q_OBJECT

private slots:
    // --- what is sent ------------------------------------------------------------------------
    void adifCarriesTheContact() {
        const QString adif = adifRecord(sampleContact());
        QVERIFY(adif.contains("<CALL:4>W1AW"));
        QVERIFY(adif.contains("<QSO_DATE:8>20260805"));
        QVERIFY(adif.contains("<TIME_ON:6>143512"));
        QVERIFY(adif.contains("<BAND:3>20m"));
        QVERIFY(adif.contains("<FREQ:9>14.074000"));
        QVERIFY(adif.contains("<MODE:3>FT8"));
        QVERIFY(adif.contains("<STATION_CALLSIGN:5>K1ABC"));
        QVERIFY(adif.contains("<MY_GRIDSQUARE:4>FN31"));
        QVERIFY(adif.contains("<COMMENT:14>POTA activator"));
        QVERIFY(adif.endsWith("<EOR>"));
    }

    void adifCarriesEachReportOnlyWhenGiven() {
        Contact c = sampleContact();
        QVERIFY(!adifRecord(c).contains("RST_"));
        c.rstSent = "599";
        QVERIFY(adifRecord(c).contains("<RST_SENT:3>599"));
        QVERIFY(!adifRecord(c).contains("RST_RCVD"));
        c.rstRcvd = "57";
        QVERIFY(adifRecord(c).contains("<RST_RCVD:2>57"));
    }

    void adifLeavesOutAnInvalidGridAndAnEmptyNote() {
        Contact c = sampleContact();
        c.myGrid = "not a grid";
        c.note.clear();
        const QString adif = adifRecord(c);
        QVERIFY(!adif.contains("MY_GRIDSQUARE"));
        QVERIFY(!adif.contains("COMMENT"));
    }

    void adifMovesPskAndJs8ToTheirParentMode() {
        Contact c = sampleContact();
        c.mode = "js8";
        QVERIFY(adifRecord(c).contains("<MODE:4>MFSK"));
        QVERIFY(adifRecord(c).contains("<SUBMODE:3>JS8"));
        c.mode = "PSK31";
        QVERIFY(adifRecord(c).contains("<MODE:3>PSK"));
        QVERIFY(adifRecord(c).contains("<SUBMODE:5>PSK31"));
    }

    void theKeyAndAdifAreFormEncoded() {
        const QByteArray body = Qrz::formBody("a b&c", "INSERT", "<CALL:4>W1AW<EOR>");
        QVERIFY(body.startsWith("KEY=a%20b%26c&ACTION=INSERT&ADIF="));
        QVERIFY(!body.contains("<"));
        QVERIFY(!Qrz::formBody("k", "STATUS").contains("ADIF"));
    }

    void theUserAgentNamesQk4AndTheCallAndStaysShort() {
        QCOMPARE(Qrz::userAgent("K1ABC", "1.2.3"), QString("QK4/1.2.3 (K1ABC)"));
        QCOMPARE(Qrz::userAgent("", "1.2.3"), QString("QK4/1.2.3"));
        QVERIFY(Qrz::userAgent(QString(300, 'X'), "1").size() <= 127);
    }

    // --- what comes back ---------------------------------------------------------------------
    void parseReadsNameValuePairs() {
        const Qrz::Reply r = Qrz::parseReply("RESULT=OK&LOGID=42&COUNT=1");
        QVERIFY(r.valid);
        QCOMPARE(r.result, QString("OK"));
        QCOMPARE(r.logId, QString("42"));
        QCOMPARE(r.count, 1);
        QVERIFY(!Qrz::parseReply("<html>").valid);
        QVERIFY(!Qrz::parseReply(QByteArray()).valid);
    }

    void okWithALogIdIsLogged() {
        QCOMPARE(Qrz::decodeInsertReply(200, "RESULT=OK&LOGID=42&COUNT=1", "k").outcome, Outcome::Logged);
        QCOMPARE(Qrz::decodeInsertReply(200, "RESULT=REPLACE&LOGID=42", "k").outcome, Outcome::Logged);
    }

    void theGuidesLogidsSpellingIsAcceptedToo() {
        QCOMPARE(Qrz::decodeInsertReply(200, "RESULT=OK&LOGIDS=130877825&COUNT=1", "k").outcome, Outcome::Logged);
        QCOMPARE(Qrz::parseReply("RESULT=OK&LOGIDS=42").logId, QString("42"));
    }

    void okWithoutALogIdOrWithAWrongCountIsUncertain() {
        QCOMPARE(Qrz::decodeInsertReply(200, "RESULT=OK", "k").outcome, Outcome::Uncertain);
        QCOMPARE(Qrz::decodeInsertReply(200, "RESULT=OK&LOGID=42&COUNT=2", "k").outcome, Outcome::Uncertain);
        QCOMPARE(Qrz::decodeInsertReply(200, "RESULT=OK&LOGID=abc", "k").outcome, Outcome::Uncertain);
    }

    void aDuplicateFailIsLoggedAsADuplicate() {
        const Result r =
            Qrz::decodeInsertReply(200, "RESULT=FAIL&REASON=Unable to add QSO to database: duplicate", "k");
        QCOMPARE(r.outcome, Outcome::Logged);
        QVERIFY(r.duplicate);
    }

    void anyOtherFailIsRejectedWithQrzsReason() {
        const Result r = Qrz::decodeInsertReply(200, "RESULT=FAIL&REASON=wrong band", "k");
        QCOMPARE(r.outcome, Outcome::Rejected);
        QVERIFY(r.message.contains("wrong band"));
    }

    // A malformed-request complaint about a repeated ADIF field also contains the word
    // "duplicate", but is not a QSO QRZ already has - mistaking it for one would hide a real
    // rejection (a malformed upload) behind a false "already logged" message.
    void aDuplicateFieldErrorIsNotMistakenForAnAlreadyLoggedContact() {
        const Result r = Qrz::decodeInsertReply(200, "RESULT=FAIL&REASON=Duplicate field: COMMENT", "k");
        QCOMPARE(r.outcome, Outcome::Rejected);
        QVERIFY(!r.duplicate);
        QVERIFY(r.message.contains("Duplicate field: COMMENT"));
    }

    void authIsRejectedWithAKeyHint() {
        QCOMPARE(Qrz::decodeInsertReply(200, "RESULT=AUTH", "k").outcome, Outcome::Rejected);
        QCOMPARE(Qrz::decodeInsertReply(403, QByteArray(), "k").outcome, Outcome::Rejected);
    }

    void aKeyEchoedInTheReasonIsNeverShown() {
        const Result r = Qrz::decodeInsertReply(200, "RESULT=FAIL&REASON=bad key SECRETKEY", "SECRETKEY");
        QVERIFY(!r.message.contains("SECRETKEY"));
    }

    void serverTroubleIsUncertainAndRateLimitIsSafeToRepeat() {
        QCOMPARE(Qrz::decodeInsertReply(500, QByteArray(), "k").outcome, Outcome::Uncertain);
        QCOMPARE(Qrz::decodeInsertReply(200, "garbage", "k").outcome, Outcome::Uncertain);
        QCOMPARE(Qrz::decodeInsertReply(200, "RESULT=MAYBE", "k").outcome, Outcome::Uncertain);
        QCOMPARE(Qrz::decodeInsertReply(302, QByteArray(), "k").outcome, Outcome::Rejected);
        QCOMPARE(Qrz::decodeInsertReply(429, QByteArray(), "k").outcome, Outcome::NotSent);
    }

    // --- validate ----------------------------------------------------------------------------
    void statusAcceptsOnlyOk() {
        QString message;
        QVERIFY(Qrz::decodeStatus(200, "RESULT=OK&COUNT=10", "k", &message));
        QVERIFY(message.contains("accepted"));
        QVERIFY(!Qrz::decodeStatus(200, "RESULT=AUTH", "k", &message));
        QVERIFY(!Qrz::decodeStatus(200, "RESULT=FAIL&REASON=nope", "k", &message));
        QVERIFY(message.contains("nope"));
        QVERIFY(!Qrz::decodeStatus(500, QByteArray(), "k", &message));
    }

    // --- the shared half, as QRZ uses it -----------------------------------------------------
    void aRequestThatNeverLeftIsSafeToRepeat() {
        const Result r = resultFromTransportFailure("QRZ", false, "Connection refused");
        QCOMPARE(r.outcome, Outcome::NotSent);
        QVERIFY(r.message.contains("QRZ"));
    }

    void aRequestThatMayHaveLeftIsUncertain() {
        QCOMPARE(resultFromTransportFailure("QRZ", true, "timed out").outcome, Outcome::Uncertain);
    }
};

QTEST_APPLESS_MAIN(TestQrzProtocol)
#include "test_qrzprotocol.moc"
