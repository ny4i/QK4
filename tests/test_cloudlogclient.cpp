// CloudlogClient against a scripted HTTP server on localhost: what really goes over the wire, and what
// the operator is told when the server is missing, silent or redirecting. Nothing leaves this machine.

#include "network/cloudlogclient.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <functional>

using ExternalLog::Outcome;
using ExternalLog::Result;

namespace {

const QString kKey = QStringLiteral("FAKE/KEY 0123");

// Answers each connection's one request with the scripted bytes, then closes; empty bytes just close.
class ScriptedServer : public QTcpServer {
public:
    QByteArray answer;
    QByteArray request;
    int requests = 0;

    ScriptedServer() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *socket = nextPendingConnection();
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                const QByteArray got = socket->property("got").toByteArray() + socket->readAll();
                socket->setProperty("got", got);
                const qsizetype end = got.indexOf("\r\n\r\n");
                if (end < 0 || got.size() < end + 4 + contentLength(got.left(end)))
                    return;
                request = got;
                ++requests;
                socket->write(answer);
                socket->disconnectFromHost();
            });
        });
    }
    void script(const QByteArray &statusLine, const QByteArray &body, const QByteArray &headers = QByteArray()) {
        answer = "HTTP/1.1 " + statusLine + "\r\n" + headers + "Content-Length: " + QByteArray::number(body.size()) +
                 "\r\nConnection: close\r\n\r\n" + body;
    }
    CloudlogClient::Server at(const QString &path = QString()) const {
        return {QStringLiteral("http://127.0.0.1:%1%2").arg(serverPort()).arg(path), true, kKey};
    }

private:
    static qsizetype contentLength(const QByteArray &head) {
        for (const QByteArray &line : head.split('\n'))
            if (line.toLower().startsWith("content-length:"))
                return line.mid(15).trimmed().toLongLong();
        return 0;
    }
};

ExternalLog::Contact contact() {
    ExternalLog::Contact c;
    c.call = "W1AW";
    c.freqHz = 14074000;
    c.band = "20m";
    c.mode = "FT8";
    c.utc = QDateTime(QDate(2026, 8, 5), QTime(14, 35, 12), Qt::UTC);
    c.stationCall = "K1ABC";
    return c;
}

Result submitted(CloudlogClient &client, const std::function<void()> &start) {
    QSignalSpy spy(&client, &ExternalLogClient::submitted);
    start();
    if (spy.isEmpty() && !spy.wait(5000))
        return {Outcome::Rejected, -1, "TEST_NO_SIGNAL", "submitted() never came", 0, false};
    return spy.first().first().value<Result>();
}

} // namespace

class TestCloudlogClient : public QObject {
    Q_OBJECT

private slots:
    void aContactIsPostedWithTheKeyOnlyInTheBody() {
        ScriptedServer server;
        server.script("201 Created", R"({"status":"created","imported_count":1,"messages":[]})");
        CloudlogClient client;
        const Result result =
            submitted(client, [&] { client.submit(server.at("/index.php/"), QStringLiteral("7"), contact()); });
        QCOMPARE(result.outcome, Outcome::Logged);
        QCOMPARE(server.requests, 1);
        const qsizetype end = server.request.indexOf("\r\n\r\n");
        const QByteArray head = server.request.left(end);
        QVERIFY(head.startsWith("POST /index.php/api/qso HTTP/1.1"));
        QVERIFY(head.toLower().contains("content-type: application/json"));
        QVERIFY(!head.toLower().contains("authorization"));
        QVERIFY(!head.contains("FAKE"));
        const QJsonObject body = QJsonDocument::fromJson(server.request.mid(end + 4)).object();
        QCOMPARE(body.value("key").toString(), kKey);
        QCOMPARE(body.value("station_profile_id").toString(), QString("7"));
        QVERIFY(body.value("string").toString().startsWith("<CALL:4>W1AW"));
        QVERIFY(!client.busy());
    }

    void validateReadsTheStationList() {
        ScriptedServer server;
        server.script("200 OK", R"([{"station_id":"2","station_profile_name":"Home","station_callsign":"NY4I"}])");
        CloudlogClient client;
        QSignalSpy spy(&client, &CloudlogClient::validated);
        client.validate(server.at());
        QVERIFY(spy.wait(5000));
        QCOMPARE(spy.first().at(0).toBool(), true);
        QCOMPARE(spy.first().at(2).value<QVector<Cloudlog::Station>>().size(), 1);
        QVERIFY(server.request.startsWith("GET /api/station_info/FAKE%2FKEY%200123 HTTP/1.1"));
    }

    void anErrorBodyIsReadToo() {
        ScriptedServer server;
        server.script("401 Unauthorized",
                      R"({"status":"failed","reason":"station id does not belong to the API key owner."})");
        CloudlogClient client;
        const Result result = submitted(client, [&] { client.submit(server.at(), "7", contact()); });
        QCOMPARE(result.code, QString("STATION_NOT_OWNED"));
    }

    void aRedirectIsNotFollowed() {
        ScriptedServer elsewhere;
        elsewhere.script("201 Created", R"({"status":"created","imported_count":1})");
        ScriptedServer server;
        server.script("307 Temporary Redirect", "",
                      "Location: http://127.0.0.1:" + QByteArray::number(elsewhere.serverPort()) + "/api/qso\r\n");
        CloudlogClient client;
        const Result result = submitted(client, [&] { client.submit(server.at(), "7", contact()); });
        QCOMPARE(result.code, QString("REDIRECT"));
        QCOMPARE(elsewhere.requests, 0); // the key went nowhere else
    }

    void aMissingServerMeansNothingWasSent() {
        ScriptedServer server;
        const CloudlogClient::Server gone = server.at();
        server.close();
        CloudlogClient client;
        const Result result = submitted(client, [&] { client.submit(gone, "7", contact()); });
        QVERIFY2(result.outcome == Outcome::NotSent, qPrintable(result.message));
        QCOMPARE(result.code, QString(ExternalLog::kCodeNothingSent));
    }

    void aConnectionDroppedAfterThePostIsUncertain() {
        ScriptedServer server; // no script: reads the request and closes
        CloudlogClient client;
        const Result result = submitted(client, [&] { client.submit(server.at(), "7", contact()); });
        QCOMPARE(result.outcome, Outcome::Uncertain);
        QCOMPARE(server.requests, 1); // and Qt did not send it again by itself
    }

    void whatCannotBeSentNeverReachesTheServer() {
        ScriptedServer server;
        server.script("201 Created", R"({"status":"created","imported_count":1})");
        CloudlogClient client;
        CloudlogClient::Server plain = server.at();
        plain.allowHttp = false;
        QCOMPARE(submitted(client, [&] { client.submit(plain, "7", contact()); }).code, QString("INVALID_ADDRESS"));
        CloudlogClient::Server noKey = server.at();
        noKey.apiKey.clear();
        QCOMPARE(submitted(client, [&] { client.submit(noKey, "7", contact()); }).code, QString("API_KEY_REQUIRED"));
        QCOMPARE(submitted(client, [&] { client.submit(server.at(), "", contact()); }).code,
                 QString("STATION_REQUIRED"));
        ExternalLog::Contact empty = contact();
        empty.call.clear();
        QCOMPARE(submitted(client, [&] { client.submit(server.at(), "7", empty); }).code, QString("INVALID_CONTACT"));
        QCOMPARE(server.requests, 0);
    }
};

QTEST_MAIN(TestCloudlogClient)
#include "test_cloudlogclient.moc"
