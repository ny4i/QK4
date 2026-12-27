#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimeZone>
#include <QtTest/QtTest>

#include "network/wrlprotocol.h"

using namespace ExternalLog;
using namespace Wrl;

namespace {

Contact sampleContact() {
    Contact c;
    c.call = " w1aw ";
    c.note = " POTA activator ";
    c.freqHz = 14074000;
    c.band = "20m";
    c.mode = "FT8";
    c.utc = QDateTime(QDate(2026, 8, 5), QTime(14, 35, 12), Qt::UTC);
    return c;
}

QJsonObject bodyOf(const Contact &c, const QString &logbook = QString()) {
    QString error;
    const QByteArray body = contactBody(c, logbook, &error);
    return QJsonDocument::fromJson(body).object();
}

QByteArray envelope(const QString &data, const QString &error = "null") {
    return QStringLiteral("{\"data\":%1,\"meta\":null,\"error\":%2}").arg(data, error).toUtf8();
}

QByteArray errorEnvelope(const QString &code, const QString &message = "m", const QString &field = QString()) {
    QString error = QStringLiteral("{\"code\":\"%1\",\"message\":\"%2\"").arg(code, message);
    if (!field.isEmpty())
        error += QStringLiteral(",\"field\":\"%1\"").arg(field);
    error += '}';
    return envelope("null", error);
}

} // namespace

class WrlProtocolTests : public QObject {
    Q_OBJECT

private slots:
    // --- contactBody -------------------------------------------------------------------------
    void bodyCarriesTheRequiredFields() {
        const QJsonObject body = bodyOf(sampleContact());
        QCOMPARE(body.value("programId").toString(), QString("QK4"));
        QCOMPARE(body.value("call").toString(), QString("W1AW")); // trimmed, upper case
        QCOMPARE(body.value("timestamp").toString(), QString("2026-08-05T14:35:12Z"));
        QVERIFY(body.value("freq").isDouble());
        QCOMPARE(body.value("freq").toDouble(), 14.074); // MHz, a number
        QCOMPARE(body.value("band").toString(), QString("20m"));
        QCOMPARE(body.value("mode").toString(), QString("FT8"));
        QCOMPARE(body.value("notes").toString(), QString("POTA activator"));
    }

    void bodyLeavesOutWhatIsEmpty() {
        // WRL rejects unknown fields and has no null for these, so an empty one must not be sent.
        Contact c = sampleContact();
        c.note.clear();
        const QJsonObject body = bodyOf(c);
        for (const char *key : {"notes", "stationCallsign", "operator", "logbookId", "name", "rstSent", "rstRcvd"})
            QVERIFY2(!body.contains(key), key);
        for (auto it = body.begin(); it != body.end(); ++it)
            QVERIFY2(!it.value().isNull(), qPrintable(it.key()));
    }

    void bodyCarriesTheReportsAsText() {
        Contact c = sampleContact();
        c.rstSent = "599";
        c.rstRcvd = " -12 ";
        QCOMPARE(bodyOf(c).value("rstSent"), QJsonValue("599"));
        QCOMPARE(bodyOf(c).value("rstRcvd"), QJsonValue("-12"));
    }

    void bodyNamesTheLogbookAndStationOnlyWhenGiven() {
        Contact c = sampleContact();
        c.stationCall = " k5xyz ";
        const QJsonObject body = bodyOf(c, "0b9f7a6e-1111-4222-8333-444455556666");
        QCOMPARE(body.value("logbookId").toString(), QString("0b9f7a6e-1111-4222-8333-444455556666"));
        QCOMPARE(body.value("stationCallsign").toString(), QString("K5XYZ"));
    }

    void gridFollowsWrlsPattern_data() {
        QTest::addColumn<QString>("grid");
        QTest::addColumn<bool>("valid");
        QTest::newRow("2") << "FN" << true;
        QTest::newRow("4") << "EM12" << true;
        QTest::newRow("6 lower") << "FN31pr" << true;
        QTest::newRow("8") << "FN31pr45" << true;
        QTest::newRow("empty") << "" << false;
        QTest::newRow("3") << "EM1" << false;
        QTest::newRow("field past R") << "SZ12" << false;
        QTest::newRow("subsquare past X") << "FN31py" << false;
        QTest::newRow("trailing text") << "EM12 home" << false;
    }
    void gridFollowsWrlsPattern() {
        QFETCH(QString, grid);
        QFETCH(bool, valid);
        QCOMPARE(isValidGrid(grid), valid);
    }

    void bodySendsMyGridOnlyWhenValid() {
        Contact c = sampleContact();
        c.myGrid = " EM12kx ";
        QCOMPARE(bodyOf(c).value("myGridsquare").toString(), QString("EM12kx"));
        c.myGrid = "EM1";
        QVERIFY(!bodyOf(c).contains("myGridsquare")); // left out, the contact still goes
        QVERIFY(!bodyOf(c).value("call").toString().isEmpty());
    }

    void bodyTimeIsUtcWhateverTheZone() {
        Contact c = sampleContact();
        c.utc = QDateTime(QDate(2026, 8, 5), QTime(16, 35, 12), QTimeZone::fromSecondsAheadOfUtc(2 * 3600));
        QCOMPARE(bodyOf(c).value("timestamp").toString(), QString("2026-08-05T14:35:12Z"));
    }

    void bodyRefusesWhatWrlWouldRefuse_data() {
        QTest::addColumn<int>("what");
        QTest::addColumn<QString>("message");
        QTest::newRow("no call") << 0 << "Enter the callsign.";
        QTest::newRow("blank call") << 1 << "Enter the callsign.";
        QTest::newRow("no frequency") << 2 << "The radio has not reported a frequency.";
        QTest::newRow("no band") << 3 << "The radio frequency is not in an amateur band WRL recognises.";
        QTest::newRow("no mode") << 4 << "Choose the mode.";
        QTest::newRow("no time") << 5 << "There is no valid time.";
    }
    void bodyRefusesWhatWrlWouldRefuse() {
        QFETCH(int, what);
        QFETCH(QString, message);
        Contact c = sampleContact();
        switch (what) {
        case 0:
            c.call.clear();
            break;
        case 1:
            c.call = "   ";
            break;
        case 2:
            c.freqHz = 0;
            break;
        case 3:
            c.band.clear();
            break;
        case 4:
            c.mode = " ";
            break;
        case 5:
            c.utc = QDateTime();
            break;
        }
        QString error;
        QVERIFY(contactBody(c, QString(), &error).isEmpty());
        QCOMPARE(error, message);
    }

    void notesAreCutAtWrlsLimit() {
        QCOMPARE(limitNotes(QString(kNotesMax, 'a')).size(), kNotesMax);
        QCOMPARE(limitNotes(QString(kNotesMax + 50, 'a')).size(), kNotesMax);
        QCOMPARE(limitNotes("short"), QString("short"));
    }

    void notesCountCodePointsAndNeverSplitAPair() {
        // 1999 letters then a surrogate pair (one code point, two UTF-16 units): fits exactly.
        const QString pair = QString::fromUcs4(U"\U0001F4FB");
        QString fits = QString(kNotesMax - 1, 'a') + pair;
        QCOMPARE(limitNotes(fits), fits);
        // One more code point: the cut falls after the pair, whole.
        QString over = fits + "b";
        QCOMPARE(limitNotes(over), fits);
        // 2000 letters then a pair: the pair is the 2001st code point and goes whole.
        QCOMPARE(limitNotes(QString(kNotesMax, 'a') + pair), QString(kNotesMax, 'a'));
        // 1999 letters and two pairs: the second pair is code point 2001, so it goes whole and
        // the result never ends on a lone high surrogate.
        QCOMPARE(limitNotes(QString(kNotesMax - 1, 'a') + pair + pair), QString(kNotesMax - 1, 'a') + pair);
    }

    void bodyCapsTheNote() {
        Contact c = sampleContact();
        c.note = QString(kNotesMax + 500, 'x');
        QCOMPARE(bodyOf(c).value("notes").toString().size(), kNotesMax);
    }

    // --- decodeContactReply ------------------------------------------------------------------
    void createdIsLogged() {
        const Result r =
            decodeContactReply(201, envelope("{\"id\":\"0b9f7a6e-1111-4222-8333-444455556666\"}"), {}, "k");
        QCOMPARE(r.outcome, Outcome::Logged);
        QVERIFY(!r.duplicate);
    }

    void createdWithoutAnIdIsUncertain() {
        // A 201 that does not name the stored contact may still have stored it.
        QCOMPARE(decodeContactReply(201, envelope("{}"), {}, "k").outcome, Outcome::Uncertain);
        QCOMPARE(decodeContactReply(201, "not json", {}, "k").outcome, Outcome::Uncertain);
        QCOMPARE(decodeContactReply(201, QByteArray(), {}, "k").outcome, Outcome::Uncertain);
    }

    void duplicateIsLoggedNotAnError() {
        const Result r = decodeContactReply(409, errorEnvelope("DUPLICATE_CONTACT"), {}, "k");
        QCOMPARE(r.outcome, Outcome::Logged);
        QVERIFY(r.duplicate);
    }

    void aLockedLogbookIsARejection() {
        const Result r = decodeContactReply(409, errorEnvelope("CONFLICT"), {}, "k");
        QCOMPARE(r.outcome, Outcome::Rejected);
        QVERIFY(r.message.contains("locked"));
    }

    void rateLimitIsSafeToRetryAndSaysWhen() {
        const Result r = decodeContactReply(429, errorEnvelope("RATE_LIMITED"), "30", "k");
        QCOMPARE(r.outcome, Outcome::NotSent);
        QCOMPARE(r.retryAfterSec, 30);
        QVERIFY(r.message.contains("30 s"));
        QCOMPARE(decodeContactReply(429, QByteArray(), QByteArray(), "k").retryAfterSec, 0);
        QCOMPARE(decodeContactReply(429, QByteArray(), "soon", "k").retryAfterSec, 0);
    }

    void serverErrorsAndStrangeAnswersAreUncertain() {
        QCOMPARE(decodeContactReply(500, errorEnvelope("INTERNAL_ERROR"), {}, "k").outcome, Outcome::Uncertain);
        QCOMPARE(decodeContactReply(503, QByteArray(), {}, "k").outcome, Outcome::Uncertain);
        QCOMPARE(decodeContactReply(302, QByteArray(), {}, "k").outcome, Outcome::Uncertain);
        QCOMPARE(decodeContactReply(200, QByteArray(), {}, "k").outcome, Outcome::Uncertain);
    }

    void aRefusalNamesTheCauseInPlainWords() {
        const Result key = decodeContactReply(401, errorEnvelope("INVALID_KEY"), {}, "k");
        QCOMPARE(key.outcome, Outcome::Rejected);
        QCOMPARE(key.code, QString("INVALID_KEY"));
        QVERIFY(key.message.contains("API key"));

        const Result bad =
            decodeContactReply(422, errorEnvelope("VALIDATION_ERROR", "band is not recognised", "band"), {}, "k");
        QCOMPARE(bad.outcome, Outcome::Rejected);
        QVERIFY(bad.message.contains("band is not recognised"));
        QVERIFY(bad.message.contains("(band)"));

        QVERIFY(decodeContactReply(422, errorEnvelope("LOGBOOK_REQUIRED"), {}, "k").message.contains("logbook"));
        QVERIFY(decodeContactReply(404, errorEnvelope("NOT_FOUND"), {}, "k").message.contains("logbook"));
        // An unknown code is still shown, by code.
        QVERIFY(decodeContactReply(418, errorEnvelope("TEAPOT"), {}, "k").message.contains("TEAPOT"));
        // No envelope at all: the status is all there is.
        QVERIFY(decodeContactReply(400, "<html>", {}, "k").message.contains("HTTP 400"));
    }

    void theKeyNeverReachesTheOperator() {
        const QString key = "wrl_live_SECRETSECRET";
        const Result r =
            decodeContactReply(422, errorEnvelope("VALIDATION_ERROR", "bad value " + key, "field " + key), {}, key);
        QVERIFY(!r.message.contains(key));
        QVERIFY(!r.code.contains(key));
        const Result codeLeak = decodeContactReply(400, errorEnvelope("X_" + key), {}, key);
        QVERIFY(!codeLeak.code.contains(key));
        QVERIFY(!codeLeak.message.contains(key));
    }

    // --- transport ---------------------------------------------------------------------------
    void aRequestThatNeverLeftIsSafeToRepeat() {
        const Result r = resultFromTransportFailure("WRL", false, "Connection refused");
        QCOMPARE(r.outcome, Outcome::NotSent);
        QVERIFY(r.message.contains("Nothing was sent"));
    }

    void aRequestThatMayHaveLeftIsUncertain() {
        const Result r = resultFromTransportFailure("WRL", true, "Operation timed out");
        QCOMPARE(r.outcome, Outcome::Uncertain);
        QVERIFY(r.message.contains("check there before sending it again"));
    }

    // --- validate ----------------------------------------------------------------------------
    void meAcceptsAKeyWrlAnswered() {
        QString message;
        QVERIFY(decodeMe(200, envelope("{\"uid\":\"u\"}"), "k", &message));
        QVERIFY(message.contains("accepted"));
    }

    void meRefusesABadKeyAndAnUnreadableAnswer() {
        QString message;
        QVERIFY(!decodeMe(401, errorEnvelope("INVALID_KEY"), "k", &message));
        QVERIFY(message.contains("API key"));
        QVERIFY(!decodeMe(200, "<html>", "k", &message));
        QVERIFY(message.contains("could not read"));
    }

    void logbooksSkipLockedOnesAndFollowTheCursor() {
        const QByteArray body =
            QStringLiteral("{\"data\":[{\"id\":\"a\",\"name\":\"Main\"},"
                           "{\"id\":\"b\",\"name\":\"Old\",\"isLocked\":true},"
                           "{\"id\":\"c\",\"name\":\"Contest\",\"isLocked\":false},{\"name\":\"no id\"}],"
                           "\"meta\":{\"nextCursor\":\"abc/def\"},\"error\":null}")
                .toUtf8();
        QVector<Logbook> books;
        QString next, message;
        QVERIFY(decodeLogbooks(200, body, "k", &books, &next, &message));
        QCOMPARE(books.size(), 2);
        QCOMPARE(books.at(0).id, QString("a"));
        QCOMPARE(books.at(1).name, QString("Contest"));
        QCOMPARE(next, QString("abc/def"));
    }

    void lastLogbookPageHasNoCursor() {
        QVector<Logbook> books;
        QString next = "stale", message;
        QVERIFY(decodeLogbooks(200, envelope("[{\"id\":\"a\",\"name\":\"Main\"}]"), "k", &books, &next, &message));
        QVERIFY(next.isEmpty());
    }

    void logbooksFailCleanly() {
        QVector<Logbook> books;
        QString next, message;
        QVERIFY(!decodeLogbooks(401, errorEnvelope("KEY_REVOKED"), "k", &books, &next, &message));
        QVERIFY(message.contains("revoked"));
        QVERIFY(!decodeLogbooks(200, envelope("{}"), "k", &books, &next, &message));
        QVERIFY(!decodeLogbooks(200, "nope", "k", &books, &next, &message));
        QVERIFY(books.isEmpty());
    }
};

QTEST_GUILESS_MAIN(WrlProtocolTests)
#include "test_wrlprotocol.moc"
