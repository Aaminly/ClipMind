#include <QtTest>
#include "core/AppSettings.h"
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QImage>
#include <QBuffer>
#include <QSqlQuery>
#include "core/Clip.h"
#include "core/ClipboardFormats.h"
#include "core/StackQueue.h"
#include "core/HistoryStore.h"

static Clip textClip(QString text, qint64 time = 1000) {
    Clip c; c.text = text; c.title = text; c.source = "Test"; c.sourceId = "test.fixture";
    c.created = time; c.kind = classifyText(text);
    c.parts = {ClipPart{{"text/plain", text.toUtf8()}}}; return c;
}
class CoreTests : public QObject {
    Q_OBJECT
private slots:
    void previewKeepsOriginalDimensionsAndDoesNotUpscale() {
        QImage original(80,40,QImage::Format_ARGB32);original.fill(Qt::red);QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);original.save(&buffer,"PNG");
        Clip clip;clip.kind="image";clip.parts={{{"image/png",png}}};QSize size;
        QCOMPARE(clipboardPreview(clip,QSize(4096,4096),&size).size(),original.size());QCOMPARE(size,original.size());
    }
    void rotateImageIsTransactionalAndKeepsIdentity() {
        HistoryStore store(":memory:");QImage image(80,40,QImage::Format_ARGB32);image.fill(Qt::red);QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);image.save(&buffer,"PNG");
        Clip c;c.kind="image";c.source="Test";c.parts={{{"image/png",png}}};auto id=store.save(c);store.setPinned(id,true);
        QVERIFY(store.rotateImage(id,1));QCOMPARE(store.get(id).id,id);QVERIFY(store.get(id).pinned);QCOMPARE(store.count(),1);
        QCOMPARE(clipboardPreview(store.get(id),QSize(100,100)).size(),QSize(40,80));
        const auto before=store.get(id).parts;QVERIFY(store.rotateImage(id,0));QCOMPARE(store.get(id).parts,before);
        QVERIFY(!store.rotateImage("missing",1));
    }

    void imageFilePreviewUsesPixelsAndKeepsFilePayload() {
        QTemporaryDir dir; const auto path=dir.filePath("图片 test.PNG");
        QImage original(800,400,QImage::Format_RGB32); original.fill(Qt::red); QVERIFY(original.save(path,"PNG"));
        for(const auto& type:{QString("public.file-url"),QString("text/uri-list")}) {
            Clip clip; clip.kind="file"; clip.parts={{{type,QUrl::fromLocalFile(path).toEncoded()}}};
            const auto before=clip.parts; auto preview=clipboardPreview(clip,QSize(200,200));
            QCOMPARE(preview.size(),QSize(200,100)); QCOMPARE(preview.pixelColor(0,0),QColor(Qt::red)); QCOMPARE(clip.parts,before);
        }
        Clip remote; remote.kind="file"; remote.parts={{{"text/uri-list","https://example.com/image.png"}}}; QVERIFY(clipboardPreview(remote,QSize(200,200)).isNull());
        Clip reference; reference.kind="file"; reference.text=QUrl::fromLocalFile(path).toString();
        reference.parts={{{"public.file-url","file:///.file/id=6571367.11015918"}}};
        const auto payload=reference.parts;
        QCOMPARE(clipboardPreview(reference,QSize(200,200)).size(),QSize(200,100));
        QCOMPARE(reference.parts,payload);
    }

    void privacyFiltersAreIndependentAndKeepExcludedAppsProtected() {
        QVERIFY(!captureAllowed({"org.nspasteboard.ConcealedType"},"test",{},true,false));
        QVERIFY(captureAllowed({"org.nspasteboard.ConcealedType"},"test",{},false,true));
        QVERIFY(!captureAllowed({"org.nspasteboard.TransientType"},"test",{},false,true));
        QVERIFY(captureAllowed({"org.nspasteboard.TransientType"},"test",{},true,false));
        QVERIFY(!captureAllowed({"text/plain"},"test",{"test"},false,false));
        QVERIFY(!captureAllowed({"text/plain"},"com.apple.Passwords",{},false,false));
    }
    void deletingQueueHeadCannotBlockNextItemOrReappearOnUndo() {
        HistoryStore db(":memory:"); auto a=db.save(textClip("a"),true),b=db.save(textClip("b"),true);
        QVERIFY(!db.setDeleted({a,"missing"},true)); QCOMPARE(db.queueItems(),QStringList({a,b}));
        QVERIFY(db.setDeleted({a},true)); QCOMPARE(db.queueItems(),QStringList({b}));
        QVERIFY(db.queueAction("consume",b));
        QVERIFY(db.setDeleted({a},false)); QVERIFY(db.queueItems().isEmpty());
        QVERIFY(db.queueAction("add",a)); QVERIFY(db.queueAction("add",b));
        QVERIFY(db.remove(a)); QVERIFY(db.queueAction("consume",b));
    }
    void oversizedBackupIsNotReportedAsExportable() {
        HistoryStore store(":memory:"); Clip c; c.kind="data"; c.parts={{{"application/octet-stream",QByteArray(40*1024*1024,'x')}}};
        for(int i=0;i<5;++i) {c.parts[0]["application/octet-stream"][0]=char('a'+i); QVERIFY(!store.save(c).isEmpty());}
        QVERIFY(store.exportArchive().isEmpty()); QVERIFY(store.error().contains("256 MiB"));
    }

    void newestLookupUsesIndexWithoutSortingWholeHistory() {
        QTemporaryDir dir; auto path=dir.filePath("plan.sqlite"); HistoryStore store(path);
        const auto connection=QString("plan-check");
        {
            auto db=QSqlDatabase::addDatabase("QSQLITE",connection); db.setDatabaseName(path); QVERIFY(db.open());
            QSqlQuery q(db); QVERIFY(q.exec("EXPLAIN QUERY PLAN SELECT id,hash FROM clips WHERE deleted=0 ORDER BY created DESC,rowid DESC LIMIT 1"));
            QString plan; while(q.next()) plan+=q.value(3).toString();
            QVERIFY2(!plan.contains("TEMP B-TREE"),qPrintable(plan));
            QVERIFY(q.exec("EXPLAIN QUERY PLAN SELECT id FROM clips WHERE deleted=0 AND hash=x'01' ORDER BY created DESC,rowid DESC LIMIT 1"));
            plan.clear(); while(q.next()) plan+=q.value(3).toString();
            QVERIFY2(plan.contains("SEARCH clips USING INDEX clips_hash_time") && !plan.contains("TEMP B-TREE"),qPrintable(plan));
        }
        QSqlDatabase::removeDatabase(connection);
    }

    void unsupportedMultiItemMimeNeverSilentlyDropsItems() {
        Clip c; c.parts={{{"image/png","one"}},{{"image/png","two"}}};
        QVERIFY(!portableMime(c));
        c.parts={{{"text/plain","one"},{"public.rtf","{\\rtf1 one}"}},{{"text/plain","two"},{"public.rtf","{\\rtf1 two}"}}};
        QVERIFY(!portableMime(c));
        c.parts={{{"text/plain","note"}},{{"text/plain","/tmp/report.pdf"},{"text/uri-list","file:///tmp/report.pdf"}}};
        QVERIFY(!portableMime(c));
        c.parts={{{"public.utf8-plain-text","one"}},{{"text/plain","two"}}};
        auto mime=portableMime(c); QVERIFY(mime); QCOMPARE(mime->text(),QString("one\ntwo"));
    }
    void macRepresentationsConvertToPortableMime() {
        Clip c; c.text="中文"; c.parts={{{"public.utf8-plain-text",c.text.toUtf8()},{"public.html","<b>中文</b>"},{"com.example.private","raw"}}};
        auto mime=portableMime(c); QCOMPARE(mime->text(),c.text); QCOMPARE(mime->html(),QString("<b>中文</b>")); QCOMPARE(mime->data("com.example.private"),QByteArray("raw"));
        c.parts={{{"public.file-url","file:///tmp/a%20b.txt"}},{{"public.file-url","file:///tmp/c.txt"}}};
        mime=portableMime(c); QCOMPARE(mime->urls().size(),2); QCOMPARE(mime->urls()[0].toLocalFile(),QString("/tmp/a b.txt"));
        auto restored=fromMime(*mime); QCOMPARE(restored.kind,QString("file")); QVERIFY(!restored.parts.isEmpty());
    }

    void batchDeleteIsAtomicAndBoardOrderIsStable() {
        HistoryStore db(":memory:"); auto first=db.save(textClip("first")),second=db.save(textClip("second"));
        QVERIFY(!db.setDeleted({first,"missing"},true)); QCOMPARE(db.count(),2);
        QVERIFY(db.setDeleted({first,second},true)); QCOMPARE(db.count(),0);
        QVERIFY(db.setDeleted({first,second},false)); QCOMPARE(db.count(),2);
        auto a=db.createBoard("A","#aabbcc"),b=db.createBoard("B","#bbccdd");
        QVERIFY(db.reorderBoards({b,a})); QCOMPARE(db.boards()[0].toMap().value("id").toString(),b);
        QVERIFY(!db.reorderBoards({a})); QVERIFY(!db.reorderBoards({a,a}));
    }

    void richEditorKeepsFormattingWithoutLoadingResources() {
        auto html=safeTextHtml("<p><b>中文 &amp; &lt;tag&gt;</b><i>italic</i><img src='https://example.invalid/track.png'></p>");
        QVERIFY(html.contains("font-weight:700")); QVERIFY(html.contains("font-style:italic"));
        QVERIFY(html.contains("&lt;tag&gt;")); QVERIFY(!html.contains("example.invalid")); QVERIFY(!html.contains("<img"));
    }

    void settingsPersistAndRejectInvalidValues() {
        QTemporaryDir dir; const auto path=dir.filePath("settings.ini");
        { AppSettings settings(path);
          QCOMPARE(settings.values().value("theme").toString(),QString("system"));
          QVERIFY(settings.setValue("theme","dark"));
          QVERIFY(settings.setValue("keepDays",30));
          QVERIFY(!settings.setValue("keepDays",-1));
          QVERIFY(!settings.setValue("theme","unknown"));
          QVERIFY(!settings.setValue("capturePaused","false"));
          QVERIFY(!settings.setValue("unknown",true)); }
        AppSettings reopened(path); QCOMPARE(reopened.values().value("theme").toString(),QString("dark"));
        QCOMPARE(reopened.values().value("keepDays").toInt(),30);
    }

    void pinboardsHaveSingleMembershipAndSurviveReopen() {
        QTemporaryDir dir; QString clipId, boardB;
        { HistoryStore db(dir.filePath("history.sqlite"));
          auto a=db.createBoard("工作","#ffb638"); boardB=db.createBoard("灵感","#4c9aff");
          QVERIFY(!a.isEmpty()); QVERIFY(!boardB.isEmpty()); QVERIFY(db.createBoard("  ","invalid").isEmpty());
          clipId=db.save(textClip("收藏内容")); QVERIFY(db.moveToBoard(clipId,a)); QVERIFY(db.moveToBoard(clipId,boardB));
          QCOMPARE(db.search({},false,0,100,a).size(),0); QCOMPARE(db.search({},false,0,100,boardB).size(),1);
          QCOMPARE(db.search().size(),1); QVERIFY(db.get(clipId).pinned);
        }
        HistoryStore db(dir.filePath("history.sqlite")); QCOMPARE(db.get(clipId).boardId,boardB);
        QVERIFY(db.renameBoard(boardB,"灵感库","#00aa88"));
        QVERIFY(db.deleteBoard(boardB)); QVERIFY(db.get(clipId).boardId.isEmpty()); QVERIFY(!db.get(clipId).pinned);
        QCOMPARE(db.count(),1);
    }
    void deleteCanBeUndoneAndEditingPreservesIdentity() {
        QTemporaryDir dir; QString id;
        { HistoryStore db(dir.filePath("history.sqlite")); id=db.save(textClip("原始"));
          QVERIFY(db.setPinned(id,true)); QVERIFY(db.updateText(id,"已编辑","<b>已编辑</b>"));
          QCOMPARE(db.get(id).text,QString("已编辑")); QVERIFY(db.get(id).pinned);
          QCOMPARE(db.get(id).parts[0].value("text/html"),QByteArray("<b>已编辑</b>"));
          QVERIFY(db.remove(id)); QCOMPARE(db.count(),0); QVERIFY(db.get(id).id.isEmpty());
        }
        HistoryStore db(dir.filePath("history.sqlite")); QVERIFY(db.restore(id)); QCOMPARE(db.get(id).text,QString("已编辑"));
        QVERIFY(!db.restore("missing")); QVERIFY(!db.updateText(id,""));
    }
    void portableArchiveRestoresBoardsAndRejectsInvalidDataAtomically() {
        HistoryStore from(":memory:"); auto id=from.save(textClip("中文归档😀"));
        auto board=from.createBoard("素材","#778899"); QVERIFY(from.moveToBoard(id,board));
        auto archive=from.exportArchive(); QVERIFY(!archive.isEmpty());
        HistoryStore to(":memory:"); QCOMPARE(to.importArchive(archive),1);
        QCOMPARE(to.get(id).parts,from.get(id).parts); QCOMPARE(to.get(id).boardId,board);
        QCOMPARE(to.importArchive(archive),0); QCOMPARE(to.count(),1);
        QVERIFY(to.importArchive("{broken")<0); QCOMPARE(to.count(),1);
        QVERIFY(to.importArchive(archive.left(archive.size()/2))<0); QCOMPARE(to.count(),1);
    }

    void queueConsumesOnlyConfirmedHead() {
        StackQueue queue; queue.add("A"); queue.add("B"); queue.add("A"); queue.add("");
        QCOMPARE(queue.size(), 2); QCOMPARE(queue.next(), QString("A"));
        queue.consume("B"); QCOMPARE(queue.size(), 2);
        queue.reverse(); QCOMPARE(queue.next(), QString("B"));
        queue.consume("B"); QCOMPARE(queue.next(), QString("A"));
        queue.remove("A"); QVERIFY(queue.next().isEmpty());
        queue.consume(""); queue.add("C"); queue.clear(); QCOMPARE(queue.size(), 0);
    }

    // Fails if the payload loses representation types, binary bytes or item ordering.
    void clipboardImageCodecsRoundTrip() {
        QImage image(24,24,QImage::Format_RGB32); image.fill(QColor("#7155d9"));
        for(const auto* format : {"PNG","TIFF"}) {
            QByteArray bytes; QBuffer buffer(&bytes); QVERIFY(buffer.open(QIODevice::WriteOnly));
            QVERIFY2(image.save(&buffer,format),format);
            auto restored=QImage::fromData(bytes);
            QCOMPARE(restored.size(),image.size()); QCOMPARE(restored.pixelColor(3,3),image.pixelColor(3,3));
        }
    }
    void representationRoundTrip() {
        QVector<ClipPart> parts = {{{"text/plain", "hello"}, {"text/html", "<b>hello</b>"}},
                                 {{"image/png", QByteArray::fromHex("0089ff0100")}}};
        QCOMPARE(decodeParts(encodeParts(parts)), parts);
        QVERIFY(decodeParts("broken").isEmpty());
        QVERIFY(decodeParts(encodeParts(parts).left(12)).isEmpty());
    }
    // Fails if confidential, temporary or excluded-app data can be captured.
    void rejectsInvalidRepresentationStructure() {
        QVERIFY(decodeParts(encodeParts({{{"", "invalid type"}}})).isEmpty());
        QVector<ClipPart> tooMany(1025, ClipPart{{"text/plain","x"}});
        QVERIFY(decodeParts(encodeParts(tooMany)).isEmpty());
    }
    void privacyPolicy() {
        QVERIFY(!captureAllowed({"public.utf8-plain-text", "org.nspasteboard.ConcealedType"}, "browser"));
        QVERIFY(!captureAllowed({"org.nspasteboard.TransientType"}, "editor"));
        QVERIFY(!captureAllowed({"text/plain"}, "com.apple.Passwords"));
        QVERIFY(!captureAllowed({"text/plain"}, "private.app", {"private.app"}));
        QVERIFY(captureAllowed({"text/plain"}, "editor"));
    }
    // Prevents OTPs and short CSS notation from being misclassified as color swatches.
    void textClassification() {
        QCOMPARE(classifyText("#A1B2C3"), QString("color"));
        QCOMPARE(classifyText("a1b2c3"), QString("color"));
        QCOMPARE(classifyText("235442"), QString("text"));
        QCOMPARE(classifyText("#FFF"), QString("text"));
        QCOMPARE(classifyText("https://example.com/a"), QString("link"));
    }
    void persistsAfterReopen() {
        QTemporaryDir dir; QString id;
        { HistoryStore db(dir.filePath("history.sqlite")); QVERIFY2(db.isOpen(), qPrintable(db.error()));
          auto c = textClip("中文\n😀"); c.parts[0]["text/html"] = "<b>Chinese</b>";
          id = db.save(c); QVERIFY(!id.isEmpty()); }
        HistoryStore db(dir.filePath("history.sqlite"));
        QCOMPARE(db.get(id).text, QString("中文\n😀"));
        QCOMPARE(db.get(id).parts[0].value("text/html"), QByteArray("<b>Chinese</b>"));
    }
    void searchesLiteralChineseAndPaging() {
        HistoryStore db(":memory:");
        db.save(textClip("桌面剪贴板", 10)); db.save(textClip("Windows clipboard", 20));
        db.save(textClip("100%_done", 30)); db.save(textClip("100abdone", 40));
        auto chinese = db.search("剪贴"); QCOMPARE(chinese.size(), 1);
        QCOMPARE(chinese[0].text, QString("桌面剪贴板"));
        QCOMPARE(db.search("CLIPBOARD").size(), 1);
        QCOMPARE(db.search("%_").size(), 1);
        auto page = db.search({}, false, 1, 1); QCOMPARE(page.size(), 1);
        QCOMPARE(page[0].text, QString("100%_done"));
        QVERIFY(page[0].parts.isEmpty()); // Lists must not hydrate full payloads.
    }
    void repeatedContentMovesOriginalToFront() {
        HistoryStore db(":memory:"); auto a = db.save(textClip("A", 10));
        QCOMPARE(db.save(textClip("A", 20)), a); QCOMPARE(db.count(), 1);
        const auto board=db.createBoard("Keep","#123456"); QVERIFY(db.moveToBoard(a,board));
        QVERIFY(db.queueAction("add",a)); const auto payload=db.get(a).parts;
        const auto b=db.save(textClip("B", 30));
        auto again=textClip("A",30); again.source="Another app"; again.sourceId="other.app";
        QCOMPARE(db.save(again,true),a); QCOMPARE(db.count(),2);
        QCOMPARE(db.search()[0].id,a); QCOMPARE(db.search()[1].id,b);
        QCOMPARE(db.get(a).parts,payload); QCOMPARE(db.get(a).boardId,board); QVERIFY(db.get(a).pinned);
        QCOMPARE(db.queueItems(),QStringList{a});
        const auto newest=db.save(textClip("C",30)); QCOMPARE(db.search().first().id,newest);
        QVERIFY(db.remove(a)); const auto replacement=db.save(again);
        QVERIFY(!replacement.isEmpty()); QVERIFY(replacement!=a); QCOMPARE(db.count(),3);
    }
    void legacyDuplicatesDisplayOnceWithoutLosingReferences() {
        HistoryStore db(":memory:"), legacy(":memory:");
        const auto first=db.save(textClip("same",10)); const auto second=legacy.save(textClip("same",20));
        const auto board=db.createBoard("Original","#123456"); QVERIFY(db.moveToBoard(first,board));
        QVERIFY(db.queueAction("add",first)); QVERIFY(db.renameItem(first,"custom title"));
        QCOMPARE(db.importArchive(legacy.exportArchive()),1);
        const auto other=db.save(textClip("other",30));
        QCOMPARE(db.search().size(),2); QCOMPARE(db.count(),2);
        QCOMPARE(db.search({},false,1,1).first().id,second); QVERIFY(db.search({},false,2,1).isEmpty());
        QCOMPARE(db.search({},true).first().id,first); QCOMPARE(db.search({},false,0,100,board).first().id,first);
        QCOMPARE(db.search("custom title").first().id,first); QCOMPARE(db.queueItems(),QStringList{first});
        QVERIFY(db.moveToFront(first)); QCOMPARE(db.search().first().id,first); QCOMPARE(db.search().last().id,other);
        QCOMPARE(db.get(first).parts,db.get(second).parts); QVERIFY(!db.get(second).id.isEmpty());
    }
    void pinSurvivesRetention() {
        HistoryStore db(":memory:"); auto keep = db.save(textClip("Keep", 10));
        db.save(textClip("Expire", 20)); db.save(textClip("Recent", 100));
        QVERIFY(db.setPinned(keep, true)); QCOMPARE(db.expireBefore(50), 1);
        QCOMPARE(db.count(), 2); QCOMPARE(db.search({}, true).size(), 1);
        QCOMPARE(db.get(keep).text, QString("Keep"));
    }
    void invalidInputsAndDelete() {
        HistoryStore db(":memory:"); QVERIFY(db.save(Clip{}).isEmpty());
        auto id = db.save(textClip("test")); QVERIFY(db.remove(id));
        QVERIFY(db.get(id).id.isEmpty()); QCOMPARE(db.count(), 0);
        QVERIFY(!db.setPinned("missing", true));
        HistoryStore invalid("/nonexistent-parent/denied/history.sqlite");
        QVERIFY(!invalid.isOpen()); QVERIFY(!invalid.error().isEmpty());
    }
};
QTEST_GUILESS_MAIN(CoreTests)
#include "core_tests.moc"
