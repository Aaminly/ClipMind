#include <QtTest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include "core/McpServer.h"
#include "core/AppSettings.h"
#include "core/HistoryStore.h"
static QJsonObject rpc(QString method,QJsonObject params={}) {
    params["_meta"]=QJsonObject{{"io.modelcontextprotocol/protocolVersion","2026-07-28"},{"io.modelcontextprotocol/clientInfo",QJsonObject{{"name","test"},{"version","1"}}},{"io.modelcontextprotocol/clientCapabilities",QJsonObject{}}};
    return {{"jsonrpc","2.0"},{"id",7},{"method",method},{"params",params}};
}
class McpTests:public QObject {
 Q_OBJECT
private slots:
 void optionalClientInfoAndEncodedResponseLimit() {
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini")); QVERIFY(settings.setValue("mcpAccess","read"));
    McpServer server(dir.path()); auto request=rpc("tools/list"); auto params=request["params"].toObject(); auto meta=params["_meta"].toObject();
    meta.remove("io.modelcontextprotocol/clientInfo"); params["_meta"]=meta; request["params"]=params;
    QVERIFY(server.request(request).contains("result"));
    HistoryStore db(dir.filePath("history.sqlite")); Clip clip; clip.text=QString(600000,'x'); clip.parts={{{"text/plain",clip.text.toUtf8()}}};
    const auto id=db.save(clip); QVERIFY(!id.isEmpty());
    const auto response=server.request(rpc("tools/call",{{"name","clipboard_get_text"},{"arguments",QJsonObject{{"id",id}}}}));
    QVERIFY(QJsonDocument(response).toJson(QJsonDocument::Compact).size()<=1024*1024);
    QVERIFY(response.contains("error"));
 }
 void stdioFramesSurviveMalformedAndOversizedRequests() {
    QTemporaryDir dir; QProcess child;
    child.start(QCoreApplication::applicationFilePath(),{"--stdio",dir.path()}); QVERIFY(child.waitForStarted());
    child.write("{broken}\n"); child.write(QByteArray(1024*1024+10,'x')+'\n');
    child.write(QJsonDocument(rpc("server/discover")).toJson(QJsonDocument::Compact)+'\n'); child.closeWriteChannel();
    QVERIFY(child.waitForFinished()); QCOMPARE(child.exitCode(),0);
    const auto lines=child.readAllStandardOutput().trimmed().split('\n'); QCOMPARE(lines.size(),3);
    QCOMPARE(QJsonDocument::fromJson(lines[0]).object().value("error").toObject().value("code").toInt(),-32700);
    QVERIFY(QJsonDocument::fromJson(lines[1]).object().contains("error"));
    QCOMPARE(QJsonDocument::fromJson(lines[2]).object().value("id").toInt(),7);
 }
 void disabledByDefaultAndRevocationIsImmediate() {
    QTemporaryDir dir; McpServer server(dir.path());
    QVERIFY(server.request(rpc("tools/list")).contains("error"));
    AppSettings settings(dir.filePath("settings.ini")); QVERIFY(settings.setValue("mcpAccess","read"));
    QCOMPARE(server.request(rpc("tools/list")).value("result").toObject().value("tools").toArray().size(),3);
    QVERIFY(settings.setValue("mcpAccess","disabled")); QVERIFY(server.request(rpc("tools/list")).contains("error"));
 }
 void textWritesRequireSeparatePermissionAndValidateInputs() {
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini")); QVERIFY(settings.setValue("mcpAccess","read"));
    McpServer server(dir.path()); auto call=rpc("tools/call",{{"name","clipboard_create_text"},{"arguments",QJsonObject{{"text","中文 MCP"}}}});
    QVERIFY(server.request(call).contains("error"));
    QVERIFY(settings.setValue("mcpAccess","write"));
    auto result=server.request(call).value("result").toObject(); QVERIFY(!result.value("isError").toBool(true));
    auto id=result.value("structuredContent").toObject().value("id").toString(); QVERIFY(!id.isEmpty());
    HistoryStore db(dir.filePath("history.sqlite")); QCOMPARE(db.get(id).text,QString("中文 MCP"));
    auto bad=rpc("tools/call",{{"name","clipboard_create_text"},{"arguments",QJsonObject{{"text",42}}}});
    QVERIFY(server.request(bad).value("result").toObject().value("isError").toBool()); QCOMPARE(db.count(),1);
    auto search=server.request(rpc("tools/call",{{"name","clipboard_search"},{"arguments",QJsonObject{{"query","中文"}}}}));
    QCOMPARE(search.value("result").toObject().value("structuredContent").toObject().value("items").toArray().size(),1);
    QFile audit(dir.filePath("mcp-audit.jsonl")); QVERIFY(audit.open(QIODevice::ReadOnly)); auto bytes=audit.readAll();
    QVERIFY(bytes.contains("clipboard_create_text")); QVERIFY(!bytes.contains(QString("中文 MCP").toUtf8()));
 }
 void protocolVersionsAndNotifications() {
    QTemporaryDir dir; McpServer server(dir.path());
    QCOMPARE(server.request(rpc("server/discover")).value("result").toObject().value("resultType").toString(),QString("complete"));
    QVERIFY(server.request({{"jsonrpc","2.0"},{"method","notifications/initialized"}}).isEmpty());
    auto legacy=server.request({{"jsonrpc","2.0"},{"id",1},{"method","initialize"},{"params",QJsonObject{{"protocolVersion","2025-11-25"}}}});
    QCOMPARE(legacy.value("result").toObject().value("protocolVersion").toString(),QString("2025-11-25"));
    QVERIFY(server.request({{"jsonrpc","wrong"},{"id",1},{"method","tools/list"}}).contains("error"));
 }
};
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    if(app.arguments().size()==3 && app.arguments()[1]=="--stdio") return runMcp(app.arguments()[2]);
    McpTests tests; return QTest::qExec(&tests,argc,argv);
}
#include "mcp_tests.moc"
