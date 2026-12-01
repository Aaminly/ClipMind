#include <QtTest>
#include "core/HistoryModel.h"
#include "platform/DesktopBridge.h"
#include <QBuffer>
#include <QLocale>
#include "core/ClipboardFormats.h"
#include <QTextDocument>
#include <QClipboard>
#include <QTcpServer>
#include <QTcpSocket>
class PasteBridge final : public DesktopBridge {
public:
    QStringList calls;
    bool write(const Clip&,bool) override {calls<<"write";return true;}
    bool showPermissionGuide=false;
    bool canPaste(bool showGuide) override {calls<<"canPaste";showPermissionGuide=showGuide;return true;}
    bool activatePasteTarget() override {calls<<"activate";return true;}
    bool sendPaste() override {calls<<"send";return false;}
};
class ModelTests : public QObject {
 Q_OBJECT
private slots:
 void everyKindHasContentSize() {
    HistoryModel model(":memory:",nullptr);
    QVERIFY(model.createText("中A"));
    QCOMPARE(model.data(model.index(0),HistoryModel::ItemSize).toString(),QLocale().formattedDataSize(4));
    QCOMPARE(model.itemSizeText(model.idAt(0)),QLocale().formattedDataSize(4));
    Clip image;image.kind="image";image.parts={{{"image/png",QByteArray(2048,'x')}}};
    model.capture(image);
    QCOMPARE(model.data(model.index(0),HistoryModel::ItemSize).toString(),QLocale().formattedDataSize(encodeParts(image.parts).size()));
    QCOMPARE(model.itemSizeText(model.idAt(0)),QLocale().formattedDataSize(encodeParts(image.parts).size()));
 }
 void semanticSearchAppendsWithoutResetOrChangingOriginal() {
    HistoryModel model(":memory:",nullptr);
    QVERIFY(model.createText("Unauthorized: missing bearer token"));const auto related=model.idAt(0);
    const auto payload=model.selectedClip({related}).parts;
    QVERIFY(model.createText("登录失败排查"));const auto exact=model.idAt(0);
    model.setQuery("登录失败");QCOMPARE(model.rowCount(),1);
    QPersistentModelIndex selected(model.index(0));QSignalSpy reset(&model,&QAbstractItemModel::modelReset);
    const QVariantList hits{QVariantMap{{"id",related},{"title","认证失败"},{"preview","Unauthorized: missing bearer token"},{"kind","text"}},QVariantMap{{"id",exact}}};
    QVERIFY(QMetaObject::invokeMethod(&model,"appendSemanticResults",Q_ARG(QString,QString("登录失败")),Q_ARG(QString,QString()),Q_ARG(QString,QString()),Q_ARG(bool,false),Q_ARG(QVariantList,hits)));
    QCOMPARE(model.rowCount(),2);QCOMPARE(model.idAt(0),exact);QCOMPARE(model.idAt(1),related);
    QCOMPARE(reset.count(),0);QVERIFY(selected.isValid());QCOMPARE(selected.row(),0);
    QCOMPARE(model.selectedClip({related}).parts,payload);
    QSignalSpy changed(&model,&HistoryModel::contentsChanged);
    model.refreshFromSync({related},false);
    QCOMPARE(changed.count(),1);QCOMPARE(model.rowCount(),1);QCOMPARE(model.idAt(0),exact);
    model.setQuery("别的问题");
    QVERIFY(QMetaObject::invokeMethod(&model,"appendSemanticResults",Q_ARG(QString,QString("登录失败")),Q_ARG(QString,QString()),Q_ARG(QString,QString()),Q_ARG(bool,false),Q_ARG(QVariantList,hits)));
    QCOMPARE(model.rowCount(),0);
    model.setQuery("");QCOMPARE(model.idAt(0),exact);QCOMPARE(model.idAt(1),related);
 }
 void aiSelectionKeepsOrderAndRejectsMissingOrOversizedText() {
    HistoryModel model(":memory:",nullptr);
    QVERIFY(model.createText("first"));const auto first=model.idAt(0);
    QVERIFY(model.createText("second"));const auto second=model.idAt(0);
    QVariantList selected;
    QVERIFY(QMetaObject::invokeMethod(&model,"aiSources",Q_RETURN_ARG(QVariantList,selected),Q_ARG(QStringList,(QStringList{first,second}))));
    QCOMPARE(selected.size(),2);QCOMPARE(selected[0].toMap()["text"].toString(),QString("first"));
    QCOMPARE(selected[1].toMap()["id"].toString(),second);
    QVERIFY(QMetaObject::invokeMethod(&model,"aiSources",Q_RETURN_ARG(QVariantList,selected),Q_ARG(QStringList,QStringList{"missing"})));
    QVERIFY(selected.isEmpty());
    QVERIFY(model.createText(QString(128*1024+1,'x')));
    QVERIFY(QMetaObject::invokeMethod(&model,"aiSources",Q_RETURN_ARG(QVariantList,selected),Q_ARG(QStringList,QStringList{model.idAt(0)})));
    QVERIFY(selected.isEmpty());QVERIFY(!model.status().isEmpty());
 }
 void aiResultCopyPreservesOriginalRecords() {
    DesktopBridge desktop;HistoryModel model(":memory:",&desktop);
    QVERIFY(model.createText("original"));const auto id=model.idAt(0);
    bool ok=false;
    QVERIFY(QMetaObject::invokeMethod(&model,"useAiResult",Q_RETURN_ARG(bool,ok),Q_ARG(QString,QString("generated")),Q_ARG(bool,false)));
    QVERIFY(ok);QCOMPARE(model.fullText(id),QString("original"));QCOMPARE(model.rowCount(),1);
    QCOMPARE(model.status(),QString("已复制 AI 结果"));
 }
 void imageEditInvalidatesOnlyTheEditedPreview() {
    DesktopBridge desktop;HistoryModel model(":memory:",&desktop);
    QVERIFY(model.createText("untouched"));const auto other=model.idAt(0);
    QImage image(80,40,QImage::Format_RGB32);image.fill(Qt::red);QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);image.save(&buffer,"PNG");
    Clip clip;clip.kind="image";clip.parts={{{"image/png",png}}};model.capture(clip);QTRY_COMPARE(model.rowCount(),2);
    const auto id=model.idAt(0);QSignalSpy reset(&model,&QAbstractItemModel::modelReset);
    emit desktop.previewRotateRequested(id,1);
    QCOMPARE(model.idAt(0),id);QCOMPARE(model.data(model.index(0),HistoryModel::ImageVersion).toInt(),1);
    QCOMPARE(model.idAt(1),other);QCOMPARE(model.data(model.index(1),HistoryModel::ImageVersion).toInt(),0);QCOMPARE(reset.count(),0);
    QCOMPARE(clipboardPreview(model.selectedClip({id}),QSize(100,100)).size(),QSize(40,80));
 }

 void usedItemMovesToFrontWithoutReplacement() {
    HistoryModel model(":memory:",nullptr);QVERIFY(model.createText("older"));const auto id=model.idAt(0);
    QVERIFY(model.createText("newer"));QPersistentModelIndex original(model.index(1));
    const auto payload=model.selectedClip({id}).parts;QSignalSpy reset(&model,&QAbstractItemModel::modelReset);
    QVERIFY(model.moveToFront(id));QCOMPARE(model.idAt(0),id);QCOMPARE(model.rowCount(),2);
    QVERIFY(original.isValid());QCOMPARE(original.row(),0);QCOMPARE(reset.count(),0);
    QCOMPARE(model.selectedClip({id}).parts,payload);QVERIFY(!model.moveToFront("missing"));
 }

 void copyingAnOlderItemMovesItsOriginalRow() {
    DesktopBridge desktop; HistoryModel model(":memory:",&desktop);
    QVERIFY(model.createText("older")); const auto id=model.idAt(0);
    QVERIFY(model.createText("newer")); const auto newer=model.idAt(0);
    QPersistentModelIndex original(model.index(1)); QSignalSpy reset(&model,&QAbstractItemModel::modelReset);
    QVERIFY(model.copyItems({id})); QCOMPARE(model.idAt(0),id); QCOMPARE(model.rowCount(),2);
    QVERIFY(original.isValid()); QCOMPARE(original.row(),0); QCOMPARE(reset.count(),0);
    QVERIFY(model.copy(newer,true)); QCOMPARE(model.idAt(0),newer); QCOMPARE(model.rowCount(),2);
    QVERIFY(!model.copy("missing")); QCOMPARE(model.idAt(0),newer);
 }

 void failedDelayedPasteKeepsQueueAndHistoryOrder() {
    PasteBridge desktop; HistoryModel model(":memory:",&desktop);
    QVERIFY(model.createText("older"));const auto older=model.idAt(0);
    QVERIFY(model.createText("newer"));const auto newer=model.idAt(0);model.enqueue(older);
    QSignalSpy finished(&model,&HistoryModel::pasteFinished);
    QVERIFY(model.pasteNext());QCOMPARE(desktop.calls,QStringList({"canPaste","write","activate"}));
    QVERIFY(desktop.showPermissionGuide);
    QCOMPARE(model.queueCount(),1);QCOMPARE(model.idAt(0),newer);
    QTRY_COMPARE(finished.count(),1);QCOMPARE(desktop.calls.last(),QString("send"));
    QCOMPARE(finished.first().first().toBool(),false);QCOMPARE(model.queueCount(),1);QCOMPARE(model.idAt(0),newer);
 }

 void copyAndMissingRecordsSkipPastePreflight() {
    PasteBridge desktop;
    HistoryModel model(":memory:",&desktop);
    QVERIFY(model.createText("copy"));
    const auto id=model.idAt(0);
    QVERIFY(!model.paste("missing"));
    QVERIFY(desktop.calls.isEmpty());
    QVERIFY(model.copy(id));
    QCOMPARE(desktop.calls,QStringList({"write"}));
    QVERIFY(!desktop.showPermissionGuide);
    desktop.calls.clear();
    model.applyPreferences({{"destination","clipboard"}});
    QVERIFY(model.paste(id));
    QCOMPARE(desktop.calls,QStringList({"write"}));
    QVERIFY(!desktop.showPermissionGuide);
 }

 void refreshingAndCapturingKeepExistingRowsAlive() {
    QTemporaryDir dir;
    for(const auto& path:{QString(":memory:"),dir.filePath("stable.sqlite")}) {
        HistoryModel model(path,nullptr); QVERIFY(model.createText("first"));
        QTRY_VERIFY(!model.loading()); QTRY_COMPARE(model.rowCount(),1);
        QPersistentModelIndex first(model.index(0)); const auto id=first.data(HistoryModel::Id);
        QSignalSpy reset(&model,&QAbstractItemModel::modelReset);
        model.refresh(); QTRY_VERIFY(!model.loading());
        QCOMPARE(reset.count(),0); QVERIFY(first.isValid()); QCOMPARE(first.data(HistoryModel::Id),id);
        Clip clip;clip.kind="image";clip.parts={{{"image/png","new image payload"}}};model.capture(clip);
        QTRY_COMPARE(model.rowCount(),2);QCOMPARE(reset.count(),0);
        QVERIFY(first.isValid());QCOMPARE(first.row(),1);QCOMPARE(first.data(HistoryModel::Id),id);
        const auto original=model.selectedClip({id.toString()}); model.capture(original);
        QTRY_VERIFY(!model.loading() && model.pendingCaptures()==0);
        QCOMPARE(reset.count(),0);QCOMPARE(first.data(HistoryModel::Id),id);
        QCOMPARE(model.rowCount(),2); QCOMPARE(model.idAt(0),id.toString()); QCOMPARE(first.row(),0);
    }
 }

 void linkPreviewRequiresOptInAndPreservesPayload() {
    QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server,&QTcpServer::newConnection,&server,[&] {auto socket=server.nextPendingConnection(); connect(socket,&QTcpSocket::readyRead,socket,[socket] {socket->readAll(); const QByteArray body="<html><title>Example &amp; preview</title></html>"; socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: "+QByteArray::number(body.size())+"\r\nConnection: close\r\n\r\n"+body); socket->disconnectFromHost();});connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);});
    HistoryModel model(":memory:",nullptr);
    auto capture=[&](QString suffix) {Clip c; c.text=QString("http://127.0.0.1:%1/%2").arg(server.serverPort()).arg(suffix);c.title=c.text;c.kind="link";c.parts={{{"text/plain",c.text.toUtf8()}}};model.capture(c);return c.text;};
    const auto original=capture("disabled"); QTest::qWait(30); QCOMPARE(model.data(model.index(0),HistoryModel::Title).toString(),original); QVERIFY(!server.hasPendingConnections());
    model.applyPreferences({{"linkPreviews",true}});const auto url=capture("enabled");
    QTRY_COMPARE(model.data(model.index(0),HistoryModel::Title).toString(),QString("Example & preview"));
    QCOMPARE(model.fullText(model.idAt(0)),url);
 }
 void clearHistoryPreservesFavorites() {
    HistoryModel model(":memory:",nullptr);
    QVERIFY(model.createText("Keep favorite")); const auto keep=model.idAt(0); QVERIFY(model.togglePin(keep));
    QVERIFY(model.createText("Remove history"));
    QVERIFY(model.clearHistory()); QCOMPARE(model.rowCount(),1); QCOMPARE(model.idAt(0),keep);
 }

 void richSelectionSurvivesPortableMimeConversion() {
    HistoryModel model(":memory:",nullptr); QVERIFY(model.createText("one","<b>one</b>")); const auto first=model.idAt(0); QVERIFY(model.createText("two","<i>two</i>")); const auto second=model.idAt(0);
    const auto mime=portableMime(model.selectedClip({first,second}));
    QCOMPARE(mime->text(),QString("one\ntwo"));
    QTextDocument rich; rich.setHtml(mime->html()); QCOMPARE(rich.toPlainText(),QString("one\ntwo"));
    QVERIFY(mime->html().contains("font-weight:700")); QVERIFY(mime->html().contains("font-style:italic"));
 }
 void selectionPreservesAllTextInChosenOrder() {
    HistoryModel model(":memory:",nullptr); QVERIFY(model.createText("one")); const auto first=model.idAt(0); QVERIFY(model.createText("two")); const auto second=model.idAt(0);
    const auto clip=model.selectedClip({first,second});
    QCOMPARE(clip.text,QString("one\ntwo"));
    QCOMPARE(clip.parts.size(),1); QCOMPARE(clip.parts[0].value("text/plain"),QByteArray("one\ntwo"));
    QVERIFY(model.selectedClip({first,"missing"}).parts.isEmpty());
 }
 void pinMultipleItemsTogether() {
    HistoryModel model(":memory:",nullptr); QVERIFY(model.createText("first")); const auto first=model.idAt(0); QVERIFY(model.createText("second")); const auto second=model.idAt(0);
    const auto board=model.createBoard("Mouse board","#112233"); bool saved=false;
    QVERIFY(QMetaObject::invokeMethod(&model,"moveItemsToBoard",Q_RETURN_ARG(bool,saved),Q_ARG(QStringList,(QStringList{first,second})),Q_ARG(QString,board)));
    QVERIFY(saved); model.setBoardId(board); QCOMPARE(model.rowCount(),2);
 }
 void renamePreservesClipboardPayload() {
    HistoryModel model(":memory:",nullptr); QVERIFY(model.createText("original payload"));
    const auto id=model.idAt(0); bool saved=false;
    QVERIFY(QMetaObject::invokeMethod(&model,"renameItem",Q_RETURN_ARG(bool,saved),Q_ARG(QString,id),Q_ARG(QString,QString("Custom title"))));
    QVERIFY(saved); QCOMPARE(model.fullText(id),QString("original payload"));
    QCOMPARE(model.data(model.index(0),HistoryModel::Title).toString(),QString("Custom title"));
    QCOMPARE(model.idAt(0),id);
 }

 void stackCapturesInOrderAndRestoresAfterRestart() {
    QTemporaryDir dir; auto path=dir.filePath("stack.sqlite");
    {
        HistoryModel model(path,nullptr); model.setStackRecording(true);
        for(const auto& text:{QString("队列一"),QString("队列二")}) { Clip c; c.text=text; c.parts={{{"text/plain",text.toUtf8()}}}; model.capture(c); }
        QTRY_COMPARE(model.queueCount(),2);
    }
    HistoryModel reopened(path,nullptr); QCOMPARE(reopened.queueCount(),2); QVERIFY(reopened.stackRecording());
    reopened.clearQueue(); QCOMPARE(reopened.queueCount(),0);
 }

 void latestSearchWins() {
    QTemporaryDir dir; HistoryModel model(dir.filePath("search.sqlite"),nullptr);
    QVERIFY(model.createText("alpha first")); QVERIFY(model.createText("beta second"));
    QTRY_COMPARE(model.rowCount(),2);
    model.setQuery("alpha"); QVERIFY(model.idAt(0).isEmpty()); QVERIFY(model.loading()); model.setQuery("missing"); model.setQuery("beta");
    QTRY_VERIFY(!model.loading()); QCOMPARE(model.rowCount(),1); QCOMPARE(model.fullText(model.idAt(0)),QString("beta second"));
 }

 void diskCaptureIsQueuedAndSurvivesModelDestruction() {
    QTemporaryDir dir; auto path=dir.filePath("async.sqlite");
    {
        HistoryModel model(path,nullptr); Clip c; c.text="异步捕获"; c.title=c.text; c.parts={{{"text/plain",c.text.toUtf8()}}};
        model.capture(c); QCOMPARE(model.pendingCaptures(),1);
        QTRY_COMPARE(model.total(),1); QTRY_COMPARE(model.rowCount(),1);
        c.text="退出前保存"; c.parts={{{"text/plain",c.text.toUtf8()}}}; model.capture(c);
    }
    HistoryStore db(path); QCOMPARE(db.count(),2);
 }

 void richTextCreationPreservesPlainAlternative() {
    QTemporaryDir dir; const auto path=dir.filePath("history.sqlite");
    HistoryModel model(path,nullptr); QVERIFY(model.createText("粗体","<b>粗体</b>")); QTRY_COMPARE(model.rowCount(),1);
    HistoryStore db(path); const auto c=db.get(model.idAt(0));
    QCOMPARE(c.parts[0].value("text/html"),QByteArray("<b>粗体</b>"));
    QCOMPARE(c.text,QString("粗体"));
 }
 void boardsEditingAndUndo() {
    HistoryModel model(":memory:",nullptr);
    QVERIFY(model.createText("编辑前")); auto id=model.idAt(0);
    auto board=model.createBoard("工作","#ffbb44"); QVERIFY(!board.isEmpty());
    QVERIFY(model.moveToBoard(id,board)); model.setBoardId(board); QCOMPARE(model.rowCount(),1);
    QVERIFY(model.editText(id,"编辑后")); QCOMPARE(model.fullText(id),QString("编辑后"));
    QVERIFY(model.removeItem(id)); QVERIFY(model.canUndo()); QCOMPARE(model.rowCount(),0);
    QVERIFY(model.undoDelete()); QCOMPARE(model.idAt(0),id); QVERIFY(!model.canUndo());
    QVERIFY(model.deleteBoard(board)); QCOMPARE(model.boardId(),QString()); QCOMPARE(model.total(),1);
 }
 void persistentCaptureAndActions() {
    HistoryModel model(":memory:", nullptr);
    QVERIFY(model.createText("中文测试")); QCOMPARE(model.rowCount(),1);
    auto id=model.idAt(0); QCOMPARE(model.fullText(id),QString("中文测试"));
    QVERIFY(model.togglePin(id)); model.setPinnedOnly(true); QCOMPARE(model.rowCount(),1);
    model.setQuery("不存在"); QCOMPARE(model.rowCount(),0);
    model.setQuery("中文"); QCOMPARE(model.rowCount(),1);
    model.enqueue(id); model.enqueue(id); QCOMPARE(model.queueCount(),1);
    QVERIFY(model.removeItem(id)); QCOMPARE(model.queueCount(),0); QCOMPARE(model.total(),0);
 }
 void pauseAndPaging() {
    HistoryModel model(":memory:", nullptr);
    Clip c; c.text="captured"; c.title=c.text; c.parts={{{"text/plain","captured"}}};
    model.setPaused(true); model.capture(c); QCOMPARE(model.total(),0);
    model.setPaused(false); model.capture(c); QCOMPARE(model.total(),1);
    for(int i=0;i<105;i++) QVERIFY(model.createText(QString::number(i)));
    QCOMPARE(model.rowCount(),100); QVERIFY(model.canFetchMore({}));
    model.fetchMore({}); QCOMPARE(model.rowCount(),106); QVERIFY(!model.canFetchMore({}));
    QVERIFY(!model.copy(model.idAt(0))); QVERIFY(!model.paste(model.idAt(0)));
 }
};
QTEST_GUILESS_MAIN(ModelTests)
#include "model_tests.moc"
