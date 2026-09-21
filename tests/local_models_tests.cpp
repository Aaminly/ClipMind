#include <QtTest>
#include <QTcpServer>
#include <QTcpSocket>
#include <QCryptographicHash>
#include <QJsonObject>
#include <QFile>
#include "core/LocalModels.h"

class LocalModelsTests: public QObject {
    Q_OBJECT
    QJsonArray specs(quint16 port,const QByteArray& bytes) {
        QJsonArray result;
        for(const auto& role:{"generation","embedding"}) result.append(QJsonObject{
            {"role",role},{"bytes",bytes.size()},
            {"sha256",QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())},
            {"downloadUrl",QString("http://127.0.0.1:%1/%2").arg(port).arg(role)}});
        return result;
    }
private slots:
    void realModelScopeDownload() {
        const auto directory=qEnvironmentVariable("CLIPMIND_DOWNLOAD_SMOKE_DIR");
        if(directory.isEmpty()) QSKIP("Set CLIPMIND_DOWNLOAD_SMOKE_DIR to verify real domestic downloads");
        LocalModels models(directory);int last=-5;
        connect(&models,&LocalModels::changed,this,[&] {if(models.progress()>=last+5) {last=models.progress();qInfo()<<"Download"<<last<<"%"<<models.status();}});
        QVERIFY(models.start());QTRY_VERIFY_WITH_TIMEOUT(!models.busy(),900000);
        QVERIFY2(models.ready(),qPrintable(models.error()));QCOMPARE(models.progress(),100);
    }
    void explicitDownloadReportsCombinedProgressAndReusesVerifiedFiles() {
        QTemporaryDir dir;QTcpServer server;QVERIFY(server.listen(QHostAddress::LocalHost));
        const QByteArray data(65536,'x');const auto manifest=specs(server.serverPort(),data);
        LocalModels models(dir.path(),manifest);
        QVERIFY(!models.ready());QTest::qWait(30);QVERIFY(!server.hasPendingConnections());
        QVERIFY(models.start());QVERIFY(models.busy());QVERIFY(!models.start());
        for(int i=0;i<2;i++) {
            QTRY_VERIFY(server.hasPendingConnections());auto* socket=server.nextPendingConnection();
            QTRY_VERIFY(socket->bytesAvailable()>0);socket->readAll();
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: 65536\r\nConnection: close\r\n\r\n"+data.left(32768));socket->flush();
            QTRY_VERIFY(models.progress()>i*50);QVERIFY(models.progress()<100);
            QVERIFY(!models.ready());QVERIFY(!QFile::exists(models.filePath(i?"embedding":"generation")));
            socket->write(data.mid(32768));socket->disconnectFromHost();
        }
        QTRY_VERIFY(models.ready());QVERIFY(!models.busy());QCOMPARE(models.progress(),100);
        for(const auto& role:{"generation","embedding"}) {QFile f(models.filePath(role));QVERIFY(f.open(QIODevice::ReadOnly));QCOMPARE(f.readAll(),data);}
        LocalModels reopened(dir.path(),manifest);QVERIFY(reopened.ready());
        QVERIFY(reopened.start());QTest::qWait(30);QVERIFY(!server.hasPendingConnections());
    }
    void corruptDownloadAndCancellationNeverEnableAi() {
        QTemporaryDir dir;QTcpServer server;QVERIFY(server.listen(QHostAddress::LocalHost));
        LocalModels models(dir.path(),specs(server.serverPort(),QByteArray(100,'x')));
        QVERIFY(models.start());QTRY_VERIFY(server.hasPendingConnections());auto* socket=server.nextPendingConnection();
        QTRY_VERIFY(socket->bytesAvailable()>0);socket->readAll();
        socket->write("HTTP/1.1 200 OK\r\nContent-Length: 100\r\nConnection: close\r\n\r\n"+QByteArray(100,'y'));socket->disconnectFromHost();
        QTRY_VERIFY(!models.busy());QVERIFY(!models.ready());QVERIFY(models.error().contains("校验"));
        QVERIFY(!QFile::exists(models.filePath("generation")));QVERIFY(models.progress()<100);
        QVERIFY(models.start());QTRY_VERIFY(server.hasPendingConnections());socket=server.nextPendingConnection();
        QTRY_VERIFY(socket->bytesAvailable()>0);socket->readAll();
        socket->write("HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\n"+QByteArray(20,'x'));socket->flush();
        QTRY_VERIFY(models.progress()>0);models.cancel();QVERIFY(!models.busy());QVERIFY(!models.ready());
        QVERIFY(QDir(dir.path()).entryList(QDir::Files|QDir::Hidden).isEmpty());
    }
    void httpErrorAndOversizedResponsesAreRejected() {
        for(bool oversized:{false,true}) {
            QTemporaryDir dir;QTcpServer server;QVERIFY(server.listen(QHostAddress::LocalHost));
            LocalModels models(dir.path(),specs(server.serverPort(),QByteArray(100,'x')));
            QVERIFY(models.start());QTRY_VERIFY(server.hasPendingConnections());auto* socket=server.nextPendingConnection();
            QTRY_VERIFY(socket->bytesAvailable()>0);socket->readAll();
            socket->write(oversized?QByteArray("HTTP/1.1 200 OK\r\nContent-Length: 101\r\n\r\n")+QByteArray(101,'x'):QByteArray("HTTP/1.1 503 Unavailable\r\nContent-Length: 0\r\n\r\n"));socket->disconnectFromHost();
            QTRY_VERIFY(!models.busy());QVERIFY(!models.ready());QVERIFY(!models.error().isEmpty());
            QVERIFY(!QFile::exists(models.filePath("generation")));
        }
    }
    void shippedManifestUsesPinnedDomesticSources() {
        const auto manifest=LocalModels::bundledModels();QCOMPARE(manifest.size(),2);
        qint64 total=0;
        for(const auto& item:manifest) {
            const auto spec=item.toObject();const QUrl url(spec["downloadUrl"].toString());
            QCOMPARE(url.scheme(),QString("https"));QCOMPARE(url.host(),QString("modelscope.cn"));
            QVERIFY(url.query().contains("Revision="));QCOMPARE(spec["sha256"].toString().size(),64);
            total+=spec["bytes"].toInteger();
        }
        QCOMPARE(total,qint64(2473576608));
    }
};
QTEST_GUILESS_MAIN(LocalModelsTests)
#include "local_models_tests.moc"
