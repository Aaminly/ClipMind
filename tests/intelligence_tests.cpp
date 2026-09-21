#include <QtTest>
#include <QTemporaryDir>
#include <QSignalSpy>
#include "core/HistoryIntelligence.h"
#include "core/HistoryStore.h"
#include "core/LocalModels.h"
#include "core/SemanticStore.h"
#include <QFile>
#include <QJsonObject>

class IntelligenceTests: public QObject {
    Q_OBJECT
private:
    static QJsonArray installedModels(const QString& path) {
        QJsonArray specs;
        for(const QString role:{QString("embedding"),QString("generation")}) {
            const QString hash(64,'a');QFile file(path+"/"+role+"-"+hash+".gguf");
            if(!file.open(QIODevice::WriteOnly)) return {};file.write("x");file.close();
            specs.append(QJsonObject{{"role",role},{"sha256",hash},{"bytes",1},{"downloadUrl","https://example.com/model"}});
        }
        return specs;
    }
private slots:
    void queryRevisionFiltersAndDisableCancelActualChild() {
#ifdef Q_OS_WIN
        QSKIP("POSIX helper fixture");
#else
        QTemporaryDir dir;HistoryStore history(dir.filePath("history.db"));
        Clip clip;clip.kind="text";clip.text="travel notes";clip.title="Travel";clip.parts={{{"text/plain",clip.text.toUtf8()}}};
        const auto id=history.save(clip);QVERIFY(!id.isEmpty());QVERIFY(history.setPinned(id,true));
        SemanticStore store(history.path());const auto batch=store.pending();QCOMPARE(batch.size(),1);
        QVERIFY(store.put(batch,{QVariant(QVariantList{1.,0.})}));
        const auto manifest=installedModels(dir.path());
        QVERIFY(QFile::remove(dir.path()+"/generation-"+QString(64,'a')+".gguf"));
        LocalModels models(dir.path(),manifest);QVERIFY(!models.ready());QVERIFY(models.roleReady("embedding"));
        QFile worker(dir.filePath("worker"));QVERIFY(worker.open(QIODevice::WriteOnly));
        worker.write("#!/bin/sh\ncat >/dev/null\nsleep 0.5\nprintf '%s' '{\"embeddings\":[[1,0]]}'\n");worker.close();
        QVERIFY(worker.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner));
        HistoryIntelligence intelligence(history.path(),worker.fileName(),&models);
        QSignalSpy results(&intelligence,&HistoryIntelligence::resultsReady);
        intelligence.setPanelVisible(true);intelligence.setContext("old");
        QTRY_VERIFY(intelligence.searching());QTest::qWait(450);
        intelligence.setContext(" new ",{},"text",true);
        QTRY_COMPARE_WITH_TIMEOUT(results.size(),1,4000);
        QCOMPARE(results[0][0].toString(),QString(" new "));QCOMPARE(results[0][2].toString(),QString("text"));
        QCOMPARE(results[0][3].toBool(),true);QCOMPARE(results[0][4].toList().size(),1);
        intelligence.setContext("cancel");QTRY_VERIFY(intelligence.searching());QTest::qWait(450);intelligence.setEnabled(false);
        QTest::qWait(850);QCOMPARE(results.size(),1);QVERIFY(!intelligence.searching());
#endif
    }

    void storedRelatedRemainFrozenAndDeletionClearsThem() {
        QTemporaryDir dir;HistoryStore history(dir.filePath("history.db"));
        QStringList ids;
        for(int i=0;i<2;++i) {Clip clip;clip.kind="text";clip.text=QString("travel plan %1").arg(i);clip.created=100+i;clip.parts={{{"text/plain",clip.text.toUtf8()}}};ids.append(history.save(clip));}
        QVERIFY(!ids.contains(QString()));SemanticStore store(history.path());
        const auto batch=store.pending();QCOMPARE(batch.size(),2);
        QVERIFY(store.put(batch,{QVariantList{1.,0.},QVariantList{1.,0.}}));
        LocalModels models(dir.path(),installedModels(dir.path()));
        HistoryIntelligence intelligence(history.path(),QCoreApplication::applicationFilePath(),&models);
        QTest::qWait(3400);intelligence.setPanelVisible(true);
        QCOMPARE(intelligence.related().size(),1);QCOMPARE(intelligence.related()[0].toMap()["id"].toString(),ids[0]);
        Clip fresh;fresh.kind="text";fresh.text="new copy";fresh.parts={{{"text/plain",fresh.text.toUtf8()}}};QVERIFY(!history.save(fresh).isEmpty());
        intelligence.historyChanged();QTest::qWait(150);
        QCOMPARE(intelligence.related().size(),1);QCOMPARE(intelligence.related()[0].toMap()["id"].toString(),ids[0]);
        QVERIFY(history.setPinned(ids[0],true));intelligence.historyChanged();QTest::qWait(150);
        QCOMPARE(intelligence.related().size(),1);
        intelligence.setContext({}, {}, "text",true);QTest::qWait(150);QCOMPARE(intelligence.related().size(),1);
        QVERIFY(history.remove(ids[0]));intelligence.historyChanged();
        intelligence.setContext("cancel validation", {}, "text",true);
        intelligence.setContext({}, {}, "text",true);
        QTRY_VERIFY(intelligence.related().isEmpty());
        intelligence.setEnabled(false);
    }
    void currentSuggestionsRejectEditsAndFiltersWithoutReranking() {
        QTemporaryDir dir;HistoryStore history(dir.filePath("history.db"));
        Clip clip;clip.kind="text";clip.text=QString(1300,'a');clip.parts={{{"text/plain",clip.text.toUtf8()}}};const auto id=history.save(clip);
        SemanticStore store(history.path());const auto batch=store.pending();QVariantList vectors;
        for(const auto& unused:batch) {Q_UNUSED(unused);vectors.append(QVariant(QVariantList{1.,0.}));}
        QVERIFY(store.put(batch,vectors));const auto hits=store.search({1.,0.});QCOMPARE(hits.size(),1);
        QCOMPARE(store.current(hits).size(),1);QVERIFY(store.current(hits,{},"image").isEmpty());QVERIFY(store.current(hits,{}, {},true).isEmpty());
        QVERIFY(history.setPinned(id,true));QCOMPARE(store.current(hits,{}, {},true).size(),1);
        QVERIFY(history.updateText(id,QString(1300,'a')+"edited beyond preview"));
        QVERIFY(store.current(hits).isEmpty());
    }
    void realModelMultilingualRetrieval() {
        const auto directory=qEnvironmentVariable("CLIPMIND_LOCAL_MODELS"),helper=qEnvironmentVariable("CLIPMIND_LOCAL_WORKER");
        if(directory.isEmpty()||helper.isEmpty()) QSKIP("Set CLIPMIND_LOCAL_MODELS and CLIPMIND_LOCAL_WORKER for real embedding integration");
        LocalModels models(directory);QVERIFY2(models.ready(),qPrintable(models.error()));
        QTemporaryDir dir;HistoryStore history(dir.filePath("history.db"));
        Clip trip;trip.kind="text";trip.text="下周去京都旅行，记得预订酒店和新干线车票";trip.parts={{{"text/plain",trip.text.toUtf8()}}};const auto id=history.save(trip);QVERIFY(!id.isEmpty());
        Clip unrelated;unrelated.kind="text";unrelated.text="PostgreSQL transaction isolation prevents concurrent database write anomalies";unrelated.parts={{{"text/plain",unrelated.text.toUtf8()}}};QVERIFY(!history.save(unrelated).isEmpty());
        HistoryIntelligence intelligence(history.path(),helper,&models);
        SemanticStore store(history.path());
        QTRY_COMPARE_WITH_TIMEOUT(store.progress().value("indexed").toInt(),2,120000);
        intelligence.setPanelVisible(true);QSignalSpy results(&intelligence,&HistoryIntelligence::resultsReady);
        intelligence.setContext("Kyoto travel hotel reservation");
        QTRY_COMPARE_WITH_TIMEOUT(results.size(),1,120000);
        const auto hits=results[0][4].toList();QVERIFY(!hits.isEmpty());QCOMPARE(hits[0].toMap()["id"].toString(),id);
        intelligence.setEnabled(false);
    }
    void missingModelsNeverDownloadAndOffCancels() {
        QTemporaryDir dir;HistoryStore history(dir.filePath("history.db"));
        LocalModels models(dir.path());
        HistoryIntelligence intelligence(history.path(),"/missing/worker",&models);
        QVERIFY(intelligence.enabled());
        intelligence.setPanelVisible(true);
        intelligence.setContext("找旅行计划","board","text",true);
        QTest::qWait(450);
        QVERIFY(!models.busy());QVERIFY(!intelligence.searching());
        QVERIFY(intelligence.status().contains("模型"));
        intelligence.setEnabled(false);
        QVERIFY(!intelligence.enabled());QVERIFY(intelligence.related().isEmpty());
        QVERIFY(intelligence.status().contains("关闭"));
    }
    void hidePauseAndEmptyQueryStopSearching() {
        QTemporaryDir dir;HistoryStore history(dir.filePath("history.db"));LocalModels models(dir.path());
        HistoryIntelligence intelligence(history.path(),"/missing/worker",&models);
        QSignalSpy results(&intelligence,&HistoryIntelligence::resultsReady);
        intelligence.setPanelVisible(true);intelligence.setContext("first");
        intelligence.setContext("second","other","image",true);
        intelligence.setPanelVisible(false);QTest::qWait(450);
        QVERIFY(!intelligence.searching());QCOMPARE(results.size(),0);
        intelligence.setSuspended(true);QVERIFY(intelligence.status().contains("暂停"));
        intelligence.setContext("");intelligence.historyChanged();
        QTest::qWait(450);QVERIFY(!intelligence.searching());QCOMPARE(results.size(),0);
    }
};
QTEST_GUILESS_MAIN(IntelligenceTests)
#include "intelligence_tests.moc"
