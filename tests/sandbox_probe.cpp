#include "platform/DesktopBridge.h"
#include "core/HistoryStore.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QDebug>

// Run only from the isolated signed probe bundle. Never reads the real history.
int main(int argc,char** argv) {
    QApplication app(argc,argv);
    app.setOrganizationName("AITools");app.setApplicationName("AIClipboard");
    const auto directory=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if(!directory.contains("/Containers/tools.ai.clipboard.sandboxprobe/Data/")) {
        qCritical()<<"FAIL: not using the isolated sandbox container"<<directory;return 1;
    }
    QFile forbidden(qEnvironmentVariable("CLIPMIND_SANDBOX_SENTINEL"));
    if(forbidden.fileName().isEmpty() || forbidden.open(QIODevice::ReadOnly)) {
        qCritical("FAIL: expected external fixture access to be denied");return 1;
    }
    QTemporaryDir temporary;
    HistoryStore history(temporary.path()+"/probe.sqlite");
    if(!temporary.isValid() || !history.isOpen()) {qCritical("FAIL: container storage");return 1;}
    DesktopBridge bridge;
    if(!bridge.setShortcut("Ctrl+Alt+Shift+F12")) {qCritical()<<bridge.lastError();return 1;}
    qInfo()<<"PASS: isolated container, external file denied, SQLite opened, native hotkey registered";
    qInfo()<<"Direct paste preflight:"<<bridge.canPaste()<<bridge.lastError();
    QProcess worker;
    worker.start(QCoreApplication::applicationDirPath()+"/ClipMindLocalInference",QStringList{});
    if(!worker.waitForStarted(5000)) {qCritical()<<worker.errorString();return 1;}
    worker.write("invalid-json\n");worker.closeWriteChannel();
    if(!worker.waitForFinished(15000)) {worker.kill();worker.waitForFinished();qCritical("FAIL: helper timed out");return 1;}
    const auto response=QJsonDocument::fromJson(worker.readAllStandardOutput()).object();
    if(worker.exitStatus()!=QProcess::NormalExit || response.value("error")!="Expected a single JSON object") {
        qCritical()<<"FAIL: inherited helper protocol"<<response<<worker.readAllStandardError();return 1;
    }
    qInfo()<<"PASS: inherited local-inference helper starts and returns its real protocol error";
    const auto models=QCoreApplication::applicationDirPath()+"/../Resources/models/";
    for(const auto& role:QStringList{"embedding","generation"}) {
        const QJsonObject request=role=="embedding"
            ? QJsonObject{{"operation","embed"},{"texts",QJsonArray{"sandbox fixture"}}}
            : QJsonObject{{"operation","generate"},{"system","Answer briefly. /no_think"},{"prompt","Say hello."},{"maxTokens",64}};
        worker.start(QCoreApplication::applicationDirPath()+"/ClipMindLocalInference",{"--model",models+role+".gguf"});
        if(!worker.waitForStarted(5000)) {qCritical()<<worker.errorString();return 1;}
        worker.write(QJsonDocument(request).toJson(QJsonDocument::Compact));worker.closeWriteChannel();
        if(!worker.waitForFinished(180000)) {worker.kill();worker.waitForFinished();qCritical("FAIL: model timed out");return 1;}
        const auto result=QJsonDocument::fromJson(worker.readAllStandardOutput()).object();
        if(worker.exitStatus()!=QProcess::NormalExit || worker.exitCode()!=0 ||
           (role=="embedding" ? result.value("embeddings").toArray().first().toArray().size()!=1024
                              : result.value("text").toString().trimmed().isEmpty())) {
            qCritical()<<"FAIL: model"<<role<<result.value("error");return 1;
        }
        qInfo()<<"PASS: sandbox model inference"<<role;
    }
    qInfo()<<"NOT TESTED: physical hotkey delivery, target-app paste, persistent file grants, external MCP client";
    return 0;
}
