#include "core/SemanticStore.h"
#include "core/HistoryStore.h"
#include <QtTest>
#include <QTemporaryDir>
#include <QSqlQuery>
#include <QUuid>
#include <limits>
class SemanticStoreTests : public QObject {
    Q_OBJECT
private slots:
    void latestCaptureDoesNotFollowPasteOrdering() {
        QTemporaryDir dir;HistoryStore history(dir.filePath("history.sqlite"));
        Clip a;a.text="first capture";a.kind="text";a.created=1;a.parts={{{"text/plain",a.text.toUtf8()}}};
        const auto first=history.save(a);a.text="second capture";a.parts={{{"text/plain",a.text.toUtf8()}}};a.created=2;
        const auto second=history.save(a);SemanticStore store(history.path());
        QCOMPARE(store.latestTextId(),second);QVERIFY(history.moveToFront(first));QCOMPARE(store.latestTextId(),second);
        auto repeat=history.get(first);repeat.created=3;QCOMPARE(history.save(repeat),first);QCOMPARE(store.latestTextId(),first);
        QVERIFY(history.remove(first));QVERIFY(store.latestTextId().isEmpty());
    }
    void unicodeBatchesAndTransactions() {
        QTemporaryDir dir; const auto path=dir.filePath("history.sqlite");
        HistoryStore history(path);
        QVERIFY2(history.isOpen(), qPrintable(history.error()));
        const auto connection=QUuid::createUuid().toString();
        {
            auto db=QSqlDatabase::addDatabase("QSQLITE",connection); db.setDatabaseName(path); QVERIFY(db.open()); QSqlQuery q(db);
            const QString content=QString::fromUtf8("中文😀").repeated(3000);
            q.prepare("INSERT INTO clips(id,title,text,source,source_id,kind,created,pinned,board_id,deleted,hash) VALUES('x','X',?,'App','app','text',7,0,'',0,X'01')"); q.addBindValue(content); QVERIFY(q.exec());
            SemanticStore store(path); QCOMPARE(store.latestTextId(),QString("x"));
            auto chunks=store.pending(3); QCOMPARE(chunks.size(),3);
            auto broken=chunks; auto invalid=broken[2].toMap(); invalid["nextOffset"]=-1; broken[2]=invalid;
            const QVariantList vectors={QVariantList{1.,0.},QVariantList{1.,0.},QVariantList{1.,0.}};
            QVERIFY(!store.put(broken,vectors)); QVERIFY(store.search({1.,0.}).isEmpty()); QCOMPARE(store.pending(1)[0].toMap()["offset"].toInt(),0);
            int nextOffset=0,batches=0;
            while(!(chunks=store.pending(3)).isEmpty()) {
                QVERIFY(++batches<30); QVariantList batchVectors;
                for(const auto& value:chunks) {
                    const auto chunk=value.toMap(); const auto text=chunk["text"].toString();
                    QCOMPARE(chunk["offset"].toInt(),nextOffset); QCOMPARE(text,content.mid(nextOffset,text.size())); QVERIFY(text.size()<=600);
                    QVERIFY(!text.front().isLowSurrogate()); QVERIFY(!text.back().isHighSurrogate());
                    nextOffset=chunk["nextOffset"].toInt(); batchVectors.append(QVariant(QVariantList{1.,0.}));
                }
                QVERIFY2(store.put(chunks,batchVectors),qPrintable(store.error()));
            }
            QCOMPARE(nextOffset,content.size()); QCOMPARE(store.progress()["indexed"].toInt(),1);
            QCOMPARE(store.search({1.,0.}).size(),1);
            QVERIFY(store.search({1.,0.},{},{},false,{},12,std::make_shared<std::atomic_bool>(true)).isEmpty());
            QVERIFY(q.exec("UPDATE clips SET text='replacement' WHERE id='x'")); const auto stale=store.pending();
            QVERIFY(q.exec("DELETE FROM clips WHERE id='x'"));
            QVERIFY(q.exec("INSERT INTO clips(id,title,text,source,source_id,kind,created,pinned,board_id,deleted,hash) VALUES('x','X','replacement','App','app','text',7,0,'',0,X'01')"));
            const auto fresh=store.pending(); QVERIFY(stale[0].toMap()["version"]!=fresh[0].toMap()["version"]);
            QVERIFY(store.put(stale,{QVariant(QVariantList{1.,0.})})); QVERIFY(store.search({1.,0.}).isEmpty());
            QVERIFY(store.put(fresh,{QVariant(QVariantList{1.,0.})})); QCOMPARE(store.search({1.,0.}).size(),1);
            QVERIFY(q.exec("UPDATE semantic_chunks SET vector=X'40080000000000004010000000000000' WHERE id='x'"));
            QVERIFY(qAbs(store.search({1.,0.})[0].toMap()["score"].toDouble()-0.6)<1e-12);
            QVERIFY(q.exec("UPDATE semantic_chunks SET vector=X'7ff80000000000000000000000000000' WHERE id='x'")); QVERIFY(store.search({1.,0.}).isEmpty());
            QVERIFY(q.exec("UPDATE semantic_chunks SET vector=X'00000000000000000000000000000000' WHERE id='x'")); QVERIFY(store.search({1.,0.}).isEmpty());
        }
        QSqlDatabase::removeDatabase(connection);
    }
    void lifecycle() {
        QTemporaryDir dir; const auto path=dir.filePath("history.sqlite");
        HistoryStore history(path);
        QVERIFY2(history.isOpen(), qPrintable(history.error()));
        const auto connection=QUuid::createUuid().toString();
        {
            auto db=QSqlDatabase::addDatabase("QSQLITE",connection); db.setDatabaseName(path); QVERIFY(db.open());
            QSqlQuery q(db);
            q.prepare("INSERT INTO clips(id,title,text,source,source_id,kind,created,pinned,board_id,deleted,hash) VALUES('a','A',?,'App','app','text',1,1,'board',0,X'01')"); q.addBindValue(QString(1500,'a')); QVERIFY(q.exec());
            QVERIFY(q.exec("INSERT INTO clips(id,title,text,source,source_id,kind,created,pinned,board_id,deleted,hash) VALUES('b','B','second','App','app','link',2,0,'',0,X'02')"));
            {
                SemanticStore store(path); QVERIFY2(store.isOpen(),qPrintable(store.error()));
                auto chunks=store.pending(2); QCOMPARE(chunks.size(),2); QCOMPARE(chunks[0].toMap()["id"].toString(),QString("b"));
                QVERIFY(store.put(chunks,{QVariantList{0.,3.},QVariantList{2.,0.}}));
                chunks=store.pending(1); QCOMPARE(chunks[0].toMap()["offset"].toInt(),520); QCOMPARE(chunks[0].toMap()["text"].toString().size(),600);
                QVERIFY(store.put(chunks,{QVariant(QVariantList{2.,0.})}));
                chunks=store.pending(1); QCOMPARE(chunks[0].toMap()["offset"].toInt(),1040); QVERIFY(chunks[0].toMap()["done"].toBool());
                QVERIFY(store.put(chunks,{QVariant(QVariantList{2.,0.})})); QVERIFY(store.pending().isEmpty());
                QCOMPARE(store.progress()["indexed"].toInt(),2);
                auto hits=store.search({1.,0.}); QCOMPARE(hits.size(),2); QCOMPARE(hits[0].toMap()["id"].toString(),QString("a")); QCOMPARE(hits[0].toMap()["score"].toDouble(),1.);
                QCOMPARE(store.search({1.,0.},"board","text",true).size(),1);
                QCOMPARE(store.search({1.,0.},{},{},false,"a").size(),1);
                QCOMPARE(store.related("a").size(),1);
                QVERIFY(store.search({0.,0.}).isEmpty()); QVERIFY(store.search({std::numeric_limits<double>::infinity(),0.}).isEmpty());
                QVERIFY(q.exec("SELECT created FROM clips WHERE id='a'")); QVERIFY(q.next()); QCOMPARE(q.value(0).toInt(),1); q.finish();
                QVERIFY(q.exec("UPDATE clips SET text='changed' WHERE id='a'"));
                auto snapshotRace=store.pending(); auto racedChunk=snapshotRace[0].toMap(); racedChunk["text"]="earlier"; snapshotRace[0]=racedChunk;
                QVERIFY(store.put(snapshotRace,{QVariant(QVariantList{1.,0.})})); QCOMPARE(store.search({1.,0.}).size(),1);
                auto stale=store.pending(); QVERIFY(q.exec("UPDATE clips SET text='away' WHERE id='a'")); QVERIFY(q.exec("UPDATE clips SET text='changed' WHERE id='a'"));
                QVERIFY(store.put(stale,{QVariant(QVariantList{1.,0.})})); QCOMPARE(store.search({1.,0.}).size(),1);
                chunks=store.pending(); QVERIFY(q.exec("UPDATE clips SET deleted=1 WHERE id='a'")); QVERIFY(store.put(chunks,{QVariant(QVariantList{1.,0.})})); QCOMPARE(store.progress()["total"].toInt(),1);
                QVERIFY(q.exec("DELETE FROM clips WHERE id='b'")); QVERIFY(store.search({0.,1.}).isEmpty());
                QVERIFY(q.exec("UPDATE clips SET deleted=0 WHERE id='a'")); chunks=store.pending();
                QVERIFY(!store.put(chunks,{QVariant(QVariantList{0.,0.})})); QVERIFY(!store.pending().isEmpty());
                QVERIFY(store.put(chunks,{QVariant(QVariantList{1.,0.})}));
            }
            SemanticStore reopened(path); QCOMPARE(reopened.search({1.,0.}).size(),1); QVERIFY(reopened.pending().isEmpty());
        }
        QSqlDatabase::removeDatabase(connection);
    }
};
QTEST_GUILESS_MAIN(SemanticStoreTests)
#include "semantic_store_tests.moc"
