#include <QtTest>
#include <QJsonDocument>
#include <QSqlQuery>
#include "core/SyncRecord.h"
#include "core/SyncJournal.h"
#include "core/HistoryStore.h"
#include "core/WikiStore.h"
using namespace ClipSync;
class SyncTests : public QObject {
    Q_OBJECT
private slots:
    void migrationAndConcurrentDeletionPreserveEdits() {
        QTemporaryDir dir;const auto pa=dir.filePath("a.db"),pb=dir.filePath("b.db");
        HistoryStore a(pa),b(pb);Clip c;c.kind="text";c.text="original";c.created=1;c.parts={{{"text/plain","original"}}};auto id=a.save(c);
        SyncJournal ja(pa,false,"a"),jb(pb,false,"b");QVERIFY(ja.initialize());QVERIFY(jb.initialize());
        auto original=ja.records().first();auto hash=original.fields["content"].value.toObject()["hash"].toString();
        QVERIFY(jb.accept(original,{{hash,ja.payload(hash)}}));
        QVERIFY(a.remove(id));QVERIFY(b.updateText(id,"concurrent edit"));QVERIFY(ja.flush());QVERIFY(jb.flush());
        auto deleted=ja.records().first(),edited=jb.records().first();hash=edited.fields["content"].value.toObject()["hash"].toString();
        QVERIFY(ja.accept(edited,{{hash,jb.payload(hash)}}));QVERIFY(jb.accept(deleted,{}));
        QVERIFY(a.get(id).id.isEmpty());QVERIFY(b.get(id).id.isEmpty());
        QVERIFY(!ja.conflicts().isEmpty());QCOMPARE(ja.conflicts().size(),jb.conflicts().size());
        QVERIFY(ja.restoreConflict(ja.conflicts().first().toMap()["id"].toString()));QCOMPARE(a.count(),1);QVERIFY(a.search().first().created>1);QVERIFY(a.search().first().title.contains("冲突副本"));
        {SyncJournal migrated(pa,false,"new-machine");QVERIFY2(migrated.initialize(),qPrintable(migrated.error()));
         auto restored=a.search().first();QVERIFY(a.renameItem(restored.id,"new device"));QVERIFY(migrated.flush());
         bool found=false;for(const auto& r:migrated.records())if(r.id==restored.id){found=true;QCOMPARE(r.fields["title"].stamp.device,QString("new-machine"));}QVERIFY(found);}
    }
    void remoteFileTombstoneIsRejected() {
        QTemporaryDir dir;HistoryStore store(dir.filePath("history.db"));SyncJournal journal(dir.filePath("history.db"),false,"a");QVERIFY(journal.initialize());
        Clip clip;clip.kind="text";clip.text="keep";clip.parts={{{"text/plain","keep"}}};auto id=store.save(clip);QVERIFY(journal.flush());auto record=journal.records().first();
        auto content=record.fields["content"].value.toObject();content["kind"]="file";record.fields["content"]={content,{100,"b",{}}};record.fields["deleted"]={true,{101,"b",{}}};
        QVERIFY(!journal.accept(record,{}));QCOMPARE(store.get(id).text,QString("keep"));
    }
    void idleFlushDoesNotWriteWatchedWal() {
        QTemporaryDir dir;auto path=dir.filePath("history.db");HistoryStore store(path);SyncJournal journal(path,false,"a");QVERIFY(journal.initialize());
        const auto before=QFileInfo(path+"-wal").size();for(int i=0;i<3;++i)QVERIFY(journal.flush());
        QCOMPARE(QFileInfo(path+"-wal").size(),before);
    }
    void expiryIsLocalAndFailedCaptureRollsBack() {
        QTemporaryDir dir;auto path=dir.filePath("history.db");HistoryStore store(path);
        SyncJournal journal(path,false,"a");QVERIFY(journal.initialize());
        Clip c;c.kind="text";c.text="keep remotely";c.parts={{{"text/plain","keep remotely"}}};c.created=1;
        const auto id=store.save(c);QVERIFY(!id.isEmpty());QVERIFY(journal.flush());
        const auto before=journal.records().first();QVERIFY(journal.acknowledge(before));
        QCOMPARE(store.expireBefore(2),1);QVERIFY(journal.flush());
        QVERIFY(journal.records(true).isEmpty());QVERIFY(!journal.records().first().fields["deleted"].value.toBool());
        const auto hash=before.fields["content"].value.toObject()["hash"].toString();
        QVERIFY(journal.accept(before,{{hash,journal.payload(hash)}}));QVERIFY(store.get(id).id.isEmpty());
        const auto connection=QUuid::createUuid().toString();
        {
            auto db=QSqlDatabase::addDatabase("QSQLITE",connection);db.setDatabaseName(path);QVERIFY(db.open());QSqlQuery q(db);
            QVERIFY(q.exec("CREATE TRIGGER reject_sync BEFORE INSERT ON sync_changes BEGIN SELECT RAISE(ABORT,'sync failure'); END"));
            c.parts={{{"text/plain","must roll back"}}};QVERIFY(store.save(c).isEmpty());QCOMPARE(store.count(),0);
        }QSqlDatabase::removeDatabase(connection);
    }
    void changesSurviveOtherConnectionsAndMerge() {
        QTemporaryDir dir;const auto pa=dir.filePath("a.db"),pb=dir.filePath("b.db");
        HistoryStore a(pa),b(pb);SyncJournal ja(pa,false,"a"),jb(pb,false,"b");
        QVERIFY(ja.initialize());QVERIFY(jb.initialize());QString id;
        {HistoryStore writer(pa);Clip c;c.kind="text";c.text="original";c.parts={{{"text/plain","original"}}};id=writer.save(c);}
        QVERIFY(!id.isEmpty());QVERIFY(ja.flush());QVERIFY(!ja.records(true).isEmpty());
        for(const auto& record:ja.records()) {
            const auto hash=record.fields.value("content").value.toObject()["hash"].toString();
            QVERIFY2(jb.accept(record,{{hash,ja.payload(hash)}}),qPrintable(jb.error()));
        }
        QCOMPARE(b.get(id).text,QString("original"));QVERIFY(jb.records(true).isEmpty());
        QVERIFY(a.renameItem(id,"renamed"));QVERIFY(b.updateText(id,"edited"));
        QVERIFY(ja.flush());QVERIFY(jb.flush());const auto ar=ja.records(),br=jb.records();
        for(const auto& r:ar) {auto hash=r.fields.value("content").value.toObject()["hash"].toString();QVERIFY(jb.accept(r,{{hash,ja.payload(hash)}}));}
        for(const auto& r:br) {auto hash=r.fields.value("content").value.toObject()["hash"].toString();QVERIFY(ja.accept(r,{{hash,jb.payload(hash)}}));}
        QCOMPARE(a.get(id).text,b.get(id).text);QCOMPARE(a.get(id).title,b.get(id).title);
        QVERIFY(a.remove(id));QVERIFY(ja.flush());
        for(const auto& r:ja.records())QVERIFY2(jb.accept(r,{}),qPrintable(jb.error()));
        QVERIFY(b.get(id).id.isEmpty());
    }
    void wikiRemainsEditableAfterImportingAnOlderCurrentVersion() {
        QTemporaryDir dir;WikiStore a(dir.filePath("a.db")),b(dir.filePath("b.db"));
        SyncJournal ja(dir.filePath("a.db"),true,"a"),jb(dir.filePath("b.db"),true,"b");QVERIFY(ja.initialize());QVERIFY(jb.initialize());
        QVERIFY(a.savePage("page","Title","one",{}));QVERIFY(a.savePage("page","Title","two",{}));QVERIFY(a.savePage("page","Title","one",{}));QVERIFY(ja.flush());
        for(const auto& r:ja.records())QVERIFY2(jb.accept(r,{}),qPrintable(jb.error()));
        QVERIFY2(b.savePage("page","Title","after sync",{}),qPrintable(b.error()));
    }
    void wikiVersionsAndFileExclusion() {
        QTemporaryDir dir;HistoryStore history(dir.filePath("h.db"));
        SyncJournal h(dir.filePath("h.db"),false,"a");QVERIFY(h.initialize());
        Clip c;c.kind="file";c.parts={{{"public.file-url","file:///secret"}}};QVERIFY(!history.save(c).isEmpty());
        QVERIFY(h.flush());QVERIFY(h.records().isEmpty());
        WikiStore wa(dir.filePath("wa.db")),wb(dir.filePath("wb.db"));
        SyncJournal a(dir.filePath("wa.db"),true,"a"),b(dir.filePath("wb.db"),true,"b");
        QVERIFY(a.initialize());QVERIFY(b.initialize());
        QVERIFY(wa.savePage("page","Title","one",{}));QVERIFY(wa.savePage("page","Title","two",{}));
        QVERIFY(a.flush());QVERIFY(!a.records().isEmpty());
        for(const auto& r:a.records())QVERIFY2(b.accept(r,{}),qPrintable(b.error()));
        QCOMPARE(wb.page("page")["body"].toString(),QString("two"));
        QCOMPARE(wb.revisions("page").size(),2);
    }
    void eligibilityUsesPayload() {
        Clip c;c.kind="text";c.parts={{{"text/plain","hello"}}};
        QVERIFY(eligible(c));
        c.parts[0]["application/x-private-archive"]="private";QVERIFY(!eligible(c));c.parts[0].remove("application/x-private-archive");
        c.parts[0]["public.file-url"]="file:///tmp/private.png";QVERIFY(!eligible(c));
        c.parts={{{"text/uri-list","https://example.com"}}};c.kind="link";QVERIFY(eligible(c));
        c.parts[0]["text/uri-list"]="https://example.com\nfile:///tmp/a";QVERIFY(!eligible(c));
        c.parts={{{"com.apple.pasteboard.promised-file-url","promise"}}};QVERIFY(!eligible(c));
    }
    void fieldsConvergeAndConflictsAreStable() {
        Record base{"clip","item",{{"title",{"old",{1,"a",{}}}},{"content",{"old",{1,"a",{}}}}}};
        auto a=base,b=base;a.fields["title"]={"renamed",{2,"a",{{"a",1}}}};
        b.fields["content"]={"edited",{2,"b",{{"a",1}}}};
        auto ab=merge(a,b),ba=merge(b,a);QVERIFY(ab.error.isEmpty());
        QCOMPARE(ab.record.fields["title"].value.toString(),QString("renamed"));
        QCOMPARE(ab.record.fields["content"].value.toString(),QString("edited"));
        QCOMPARE(encode(ab.record),encode(ba.record));
        a.fields["content"]={"another",{2,"a",{{"a",1}}}};
        ab=merge(a,b);ba=merge(b,a);QCOMPARE(ab.conflicts.size(),1);
        QCOMPARE(ab.conflicts.first().id,ba.conflicts.first().id);
        QCOMPARE(encode(ab.record),encode(merge(ab.record,b).record));
    }
    void malformedProtocolIsRejected() {
        QString error;QVERIFY(!decode({{"schema",2}},&error));QVERIFY(!error.isEmpty());
        Record r{"board","board",{{"deleted",{false,{1,"a",{}}}}}};
        auto object=encode(r);auto restored=decode(object,&error);QVERIFY2(restored.has_value(),qPrintable(error));
        QCOMPARE(encode(*restored),object);object["id"]="../escape";QVERIFY(!decode(object,&error));
    }
};
QTEST_GUILESS_MAIN(SyncTests)
#include "sync_tests.moc"
