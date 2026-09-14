#include <QtTest>
#include <QScopeGuard>
#include <QFile>
#include <QTcpServer>
#include <QTcpSocket>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include "core/AiClient.h"
#include "platform/AiCredentials.h"
class AiTests : public QObject {
    Q_OBJECT
private slots:
    void requestAndSavedInstructions() {
        QTemporaryDir dir; QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost));
        AiClient ai(dir.filePath("ai.json"));
        QVERIFY(ai.saveConfiguration(QString("http://127.0.0.1:%1/v1").arg(server.serverPort()),"local-model",""));
        QVERIFY(ai.saveInstruction("开发需求","整理成开发需求，保留限制条件。"));
        AiClient loaded(dir.filePath("ai.json"));
        QCOMPARE(loaded.instructions().size(),1); QCOMPARE(loaded.model(),QString("local-model"));
        QVariantList sources{QVariantMap{{"id","first"},{"text","第一条"}},QVariantMap{{"id","second"},{"text","第二条"}}};
        QVERIFY(ai.generate(sources,"合并")); QVERIFY(ai.busy());
        QVERIFY(!ai.generate(sources,"重复"));
        QTRY_VERIFY(server.hasPendingConnections()); auto* socket=server.nextPendingConnection();
        QByteArray request; QTRY_VERIFY_WITH_TIMEOUT((request+=socket->readAll()).contains("第二条"),3000);
        QVERIFY(request.startsWith("POST /v1/chat/completions HTTP/1.1"));
        const auto json=QJsonDocument::fromJson(request.mid(request.indexOf("\r\n\r\n")+4)).object();
        QCOMPARE(json["model"].toString(),QString("local-model")); QVERIFY(!json["stream"].toBool());
        const auto messages=json["messages"].toArray(); QCOMPARE(messages.size(),3);
        QCOMPARE(messages[1].toObject()["content"].toString(),QString("合并"));
        const auto data=QJsonDocument::fromJson(messages[2].toObject()["content"].toString().toUtf8()).array();
        QCOMPARE(data[0].toObject()["text"].toString(),QString("第一条"));
        QCOMPARE(data[1].toObject()["text"].toString(),QString("第二条"));
        QByteArray body=R"({"choices":[{"message":{"content":"usable result"},"finish_reason":"stop"}]})";
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "+QByteArray::number(body.size())+"\r\nConnection: close\r\n\r\n"+body); socket->flush();
        QTRY_VERIFY(!ai.busy()); QCOMPARE(ai.result(),QString("usable result")); QVERIFY(ai.error().isEmpty());
        QVERIFY(loaded.removeInstruction(loaded.instructions()[0].toMap()["id"].toString()));
        AiClient empty(dir.filePath("ai.json")); QVERIFY(empty.instructions().isEmpty());
    }
    void cancellationAndFailures_data() {
        QTest::addColumn<QByteArray>("response");
        QTest::newRow("cancel")<<QByteArray();
        QTest::newRow("http-error")<<QByteArray("HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\n\r\n");
        QTest::newRow("bad-json")<<QByteArray("HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\nbad");
        QTest::newRow("redirect")<<QByteArray("HTTP/1.1 302 Found\r\nLocation: https://example.com\r\nContent-Length: 0\r\n\r\n");
        QByteArray truncated=R"({"choices":[{"message":{"content":"partial"},"finish_reason":"length"}]})";
        QTest::newRow("incomplete")<<QByteArray("HTTP/1.1 200 OK\r\nContent-Length: "+QByteArray::number(truncated.size())+"\r\n\r\n"+truncated);
        QTest::newRow("too-large")<<QByteArray("HTTP/1.1 200 OK\r\nContent-Length: 3000000\r\n\r\n");
        QTest::newRow("chunked-too-large")<<QByteArray("HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n"+QByteArray(2*1024*1024+1,'x'));
    }
    void cancellationAndFailures() {
        QFETCH(QByteArray,response); QTemporaryDir dir; QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost));
        AiClient ai(dir.filePath("ai.json"));
        QVERIFY(ai.saveConfiguration(QString("http://127.0.0.1:%1/v1/chat/completions").arg(server.serverPort()),"m",""));
        QVERIFY(ai.generate({QVariantMap{{"text","test"}}},"summarize"));
        QTRY_VERIFY(server.hasPendingConnections()); auto* socket=server.nextPendingConnection();
        if(response.isEmpty()) ai.cancel(); else {socket->write(response);socket->flush();}
        QTRY_VERIFY(!ai.busy()); QVERIFY(ai.result().isEmpty()); QVERIFY(!ai.error().isEmpty());
        QTest::qWait(20); QVERIFY(!server.hasPendingConnections());
    }
    void savedInstructionsAlwaysReload() {
        QTemporaryDir dir;AiClient ai(dir.filePath("ai.json"));
        QVERIFY(ai.saveConfiguration("https://example.com/v1","model",""));
        for(int i=0;i<100;++i) if(!ai.saveInstruction(QString::number(i),QString(8192,QChar(1)))) break;
        AiClient loaded(dir.filePath("ai.json"));
        QCOMPARE(loaded.instructions().size(),ai.instructions().size());
        QCOMPARE(loaded.endpoint(),QString("https://example.com/v1"));
    }
    void credentialsStayOutOfConfiguration() {
        QTemporaryDir dir;AiClient ai(dir.filePath("ai.json"));
        const QString key="clipmind-test-only-credential";
        QVERIFY(ai.saveConfiguration("https://example.com/v1","model",key));
        auto cleanup=qScopeGuard([&] {ai.cancel();ai.clearKey();});
        QVERIFY(ai.hasKey());QFile file(dir.filePath("ai.json"));QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes=file.readAll();QVERIFY(!bytes.contains(key.toUtf8()));
        const auto id=QJsonDocument::fromJson(bytes).object()["credential"].toString();
        QString restored;QVERIFY(AiCredentials::read(id,&restored));QCOMPARE(restored,key);
        QVERIFY(!ai.saveConfiguration("https://other.example/v1","model",""));
        QCOMPARE(ai.endpoint(),QString("https://example.com/v1"));
        QVERIFY(ai.clearKey());QVERIFY(!ai.hasKey());
    }
    void validationDoesNotSendOrOverwrite() {
        QTemporaryDir dir; AiClient ai(dir.filePath("ai.json"));
        QVERIFY(ai.saveConfiguration("https://example.com/v1","m",""));
        for(const auto& url:QStringList{"http://example.com/v1","file:///tmp/test","https://u:p@example.com","https://example.com/?key=secret"})
            QVERIFY(!ai.saveConfiguration(url,"m",""));
        QCOMPARE(ai.endpoint(),QString("https://example.com/v1"));
        QVERIFY(!ai.generate({},"summarize"));
        QVERIFY(!ai.generate({QVariantMap{{"text",QString(128*1024+1,'x')}}},"summarize"));
        QVERIFY(!ai.saveInstruction("","instruction")); QVERIFY(!ai.busy());
    }
};
QTEST_GUILESS_MAIN(AiTests)
#include "ai_tests.moc"
