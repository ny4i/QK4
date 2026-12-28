#include <QtTest/QtTest>

#include "network/cloudlogprotocol.h"

#include <QJsonDocument>
#include <QJsonObject>

using namespace ExternalLog;

namespace {

const QString kKey = QStringLiteral("wl-FAKE-KEY-0123456789abcdef");

Contact sampleContact() {
    Contact c;
    c.call = "w1aw";
    c.note = "caf\u00e9 stop";
    c.freqHz = 14074000;
    c.band = "20m";
    c.mode = "FT8";
    c.utc = QDateTime(QDate(2026, 8, 5), QTime(14, 35, 12), Qt::UTC);
    c.stationCall = "K1ABC";
    c.myGrid = "FN31";
    return c;
}

} // namespace

class TestCloudlogProtocol : public QObject {
    Q_OBJECT

private slots:
    // --- the address -------------------------------------------------------------------------
    void siteLinkIsTheHostAlone() {
        QCOMPARE(Cloudlog::siteUrl(" https://log.example.com/index.php/api/v2/ "), QUrl("https://log.example.com/"));
        QCOMPARE(Cloudlog::siteUrl("https://log.example.com"), QUrl("https://log.example.com/"));
        QCOMPARE(Cloudlog::siteUrl("http://192.0.2.5:8086/log/"), QUrl("http://192.0.2.5:8086/"));
        for (const char *bad :
             {"", "log.example.com", "file:///etc/hosts", "javascript:alert(1)", "https://user:secret@log.example.com"})
            QVERIFY2(Cloudlog::siteUrl(bad).isEmpty(), bad);
    }

    void addressesAreCheckedBeforeAnythingIsSent_data() {
        QTest::addColumn<QString>("address");
        QTest::addColumn<bool>("allowHttp");
        QTest::addColumn<bool>("usable");
        QTest::newRow("https") << "https://log.example.com" << false << true;
        QTest::newRow("path, port and slashes") << " https://log.example.com:8443/index.php/ " << false << true;
        QTest::newRow("http refused") << "http://192.168.1.5" << false << false;
        QTest::newRow("http allowed") << "http://192.168.1.5" << true << true;
        QTest::newRow("empty") << "  " << true << false;
        QTest::newRow("no scheme") << "log.example.com" << true << false;
        QTest::newRow("no scheme, port") << "log.example.com:8080" << true << false;
        QTest::newRow("another scheme") << "ftp://log.example.com" << true << false;
        QTest::newRow("no host") << "https://" << true << false;
        QTest::newRow("query") << "https://log.example.com/?a=b" << true << false;
        QTest::newRow("user name") << "https://me:pw@log.example.com" << true << false;
    }
    void addressesAreCheckedBeforeAnythingIsSent() {
        QFETCH(QString, address);
        QFETCH(bool, allowHttp);
        QFETCH(bool, usable);
        QCOMPARE(Cloudlog::addressProblem(address, allowHttp).isEmpty(), usable);
    }

    void requestAddressesKeepThePathAndDropTheSlashes() {
        QCOMPARE(Cloudlog::qsoUrl("https://h.test///").toEncoded(), QByteArray("https://h.test/api/qso"));
        QCOMPARE(Cloudlog::qsoUrl(" https://h.test/index.php/ ").toEncoded(),
                 QByteArray("https://h.test/index.php/api/qso"));
        // As the servers' documentation shows it. A path that only resembles it is kept.
        for (const char *pasted :
             {"https://h.test/index.php/api", "https://h.test/index.php/api/v2", "https://h.test/index.php/api/v2/"})
            QCOMPARE(Cloudlog::qsoUrl(pasted).toEncoded(), QByteArray("https://h.test/index.php/api/qso"));
        QCOMPARE(Cloudlog::qsoUrl("https://h.test/myapi").toEncoded(), QByteArray("https://h.test/myapi/api/qso"));
        QCOMPARE(Cloudlog::stationInfoUrl("https://h.test/", "a/b c?d").toEncoded(),
                 QByteArray("https://h.test/api/station_info/a%2Fb%20c%3Fd"));
    }

    void aRefusedV2TokenIsNamedAsOne() {
        const QByteArray body("{\"status\":\"failed\",\"reason\":\"missing or invalid api key\"}");
        QVector<Cloudlog::Station> stations;
        QString message;
        QVERIFY(!Cloudlog::decodeStations(401, body, "wl2_abc", &stations, &message));
        QVERIFY(message.contains("v1 key"));
        QVERIFY(!message.contains("wl2_abc"));
        QVERIFY(Cloudlog::decodeQsoReply(401, body, "", "wl2_abc").message.contains("v1 key"));
        QVERIFY(!Cloudlog::decodeStations(401, body, "wl123", &stations, &message));
        QVERIFY(!message.contains("v1 key"));
    }

    // --- what is sent ------------------------------------------------------------------------
    void theBodyCarriesTheContactButNotOurCallOrGrid() {
        const QJsonObject body = QJsonDocument::fromJson(Cloudlog::qsoBody(kKey, "7", sampleContact())).object();
        QCOMPARE(body.value("key").toString(), kKey);
        QCOMPARE(body.value("station_profile_id").toString(), QString("7"));
        QCOMPARE(body.value("type").toString(), QString("adif"));
        const QString adif = body.value("string").toString();
        QVERIFY(adif.contains("<CALL:4>W1AW"));
        QVERIFY(adif.contains("<TIME_ON:6>143512"));
        QVERIFY(adif.contains("<FREQ:9>14.074000"));
        // Either server refuses the contact when these differ from the station location's.
        QVERIFY(!adif.contains("STATION_CALLSIGN"));
        QVERIFY(!adif.contains("MY_GRIDSQUARE"));
        // Last: its length is in bytes, and a reader that counts characters runs past the accent.
        QVERIFY(adif.endsWith("<COMMENT:10>caf\u00e9 stop<EOR>"));
    }

    // --- what comes back ---------------------------------------------------------------------
    void answersAreClassified_data() {
        QTest::addColumn<int>("status");
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<int>("outcome");
        QTest::addColumn<QString>("code");
        const int logged = int(Outcome::Logged), notSent = int(Outcome::NotSent), rejected = int(Outcome::Rejected),
                  uncertain = int(Outcome::Uncertain);
        const auto row = [](const char *name, int status, const char *body, int outcome, const char *code) {
            QTest::newRow(name) << status << QByteArray(body) << outcome << QString(code);
        };
        row("Cloudlog took it", 201, R"({"status":"created","imported_count":1,"messages":[]})", logged, "");
        row("Wavelog took it", 201, R"({"status":"created","adif_count":1,"adif_errors":0,"messages":[""]})", logged,
            "");
        row("Cloudlog duplicate", 201,
            R"({"status":"created","imported_count":0,"messages":["Callsign: W1AW Band: 20m  Duplicate<br>"]})", logged,
            "DUPLICATE");
        row("Wavelog duplicate", 400,
            R"({"status":"abort","adif_count":1,"adif_errors":1,"messages":["","W1AW Duplicate for NY4I<br>"]})",
            logged, "DUPLICATE");
        row("Cloudlog refused", 201, R"({"status":"created","imported_count":0,"messages":["Wrong station"]})",
            rejected, "IMPORT_REJECTED");
        row("Wavelog refused", 400, R"({"status":"abort","adif_count":1,"adif_errors":1,"messages":["invalid CALL"]})",
            rejected, "IMPORT_REJECTED");
        row("Wavelog skipped it", 201, R"({"status":"created","adif_count":0,"adif_errors":0})", rejected,
            "IMPORT_REJECTED");
        row("no count", 201, R"({"status":"created"})", uncertain, "INVALID_RESPONSE");
        row("two taken", 201, R"({"status":"created","imported_count":2})", uncertain, "INVALID_RESPONSE");
        row("201 not JSON", 201, "<html>", uncertain, "INVALID_RESPONSE");
        row("200 empty", 200, "", uncertain, "INVALID_RESPONSE");
        row("200 login page", 200, "<html>login</html>", uncertain, "INVALID_RESPONSE");
        row("200 failed", 200, R"({"status":"failed","reason":"wrong JSON"})", rejected, "REQUEST_REFUSED");
        row("400 other", 400, "<html>", rejected, "HTTP_400");
        row("Cloudlog key", 401, "{\"reason\":\"missing api key or insufficient rights (rw required)\"}", rejected,
            "AUTH");
        row("Wavelog key", 401, R"({"reason":"missing or wrong api key"})", rejected, "AUTH");
        row("401 no body", 401, "", rejected, "AUTH");
        row("station", 401, R"({"reason":"station id does not belong to the API key owner."})", rejected,
            "STATION_NOT_OWNED");
        row("empty call", 401, R"({"reason":"QSO Call is empty."})", rejected, "UNAUTHORIZED");
        row("read-only key", 403, R"({"reason":"API key does not have write permissions"})", rejected, "AUTH");
        row("wrong address", 404, "<html>", rejected, "HTTP_404");
        row("redirect", 301, "", rejected, "REDIRECT");
        row("303 was handled", 303, "", uncertain, "HTTP_303");
        row("rate limit", 429, "", notSent, "RATE_LIMITED");
        row("server error", 500, "", uncertain, "HTTP_500");
    }
    void answersAreClassified() {
        QFETCH(int, status);
        QFETCH(QByteArray, body);
        QFETCH(int, outcome);
        QFETCH(QString, code);
        const Result result = Cloudlog::decodeQsoReply(status, body, QByteArray(), kKey);
        QCOMPARE(int(result.outcome), outcome);
        QCOMPARE(result.code, code);
        QCOMPARE(result.duplicate, code == "DUPLICATE");
        QCOMPARE(result.status, status);
        QVERIFY(!result.message.isEmpty());
    }

    void theServersWordsAreShownWithoutMarkupOrTheKey() {
        const Result refused = Cloudlog::decodeQsoReply(
            400, R"({"status":"abort","messages":["","Invalid <b>CALL</b><br>"]})", QByteArray(), kKey);
        QVERIFY(refused.message.endsWith(": Invalid CALL"));
        const QByteArray echo = "{\"status\":\"abort\",\"messages\":[\"bad " + kKey.toUtf8() + "\"]}";
        QVERIFY(!Cloudlog::decodeQsoReply(400, echo, QByteArray(), kKey).message.contains(kKey));
        QCOMPARE(Cloudlog::decodeQsoReply(429, "", "17", kKey).retryAfterSec, 17);
    }

    // --- the station list --------------------------------------------------------------------
    void stationsAreReadFromEitherServer() {
        QVector<Cloudlog::Station> stations;
        QString message;
        const QByteArray body =
            R"([{"station_id":"2","station_profile_name":"Home","station_callsign":"NY4I","station_active":null},)"
            R"({"station_id":3,"station_profile_name":null,"station_callsign":"NY4I/P","x":{}},)"
            R"({"station_id":4},{"station_id":"abc"},{"station_profile_name":"no id"},"junk",42])";
        QVERIFY(Cloudlog::decodeStations(200, body, kKey, &stations, &message));
        QCOMPARE(stations.size(), 3);
        QCOMPARE(stations[0].id, QString("2"));
        QCOMPARE(stations[0].label(), QString("Home (NY4I)"));
        QCOMPARE(stations[1].id, QString("3"));
        QCOMPARE(stations[1].label(), QString("NY4I/P"));
        QCOMPARE(stations[2].label(), QString("Station 4"));
    }

    void aFailedStationListSaysWhy() {
        QVector<Cloudlog::Station> stations;
        QString message;
        const auto says = [&](int status, const QByteArray &body, const char *words) {
            message.clear();
            return !Cloudlog::decodeStations(status, body, kKey, &stations, &message) && stations.isEmpty() &&
                   message.contains(QLatin1String(words));
        };
        QVERIFY(says(200, "[]", "no station location"));
        QVERIFY(says(200, "<html>", "not a station list"));
        QVERIFY(says(200, "{}", "not a station list"));
        QVERIFY(says(401, "", "API key"));
        QVERIFY(says(404, "", "/index.php"));
        QVERIFY(says(302, "", "redirects"));
        QVERIFY(says(500, "", "HTTP 500"));
    }
};

QTEST_MAIN(TestCloudlogProtocol)
#include "test_cloudlogprotocol.moc"
