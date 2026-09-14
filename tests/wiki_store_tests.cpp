#include "core/WikiStore.h"
#include <QtTest>
#include <QTemporaryDir>
#include <QSqlQuery>
#include <limits>

class WikiStoreTests : public QObject {
    Q_OBJECT
private slots:
    void revisionsAndPruning();
    void vectorsAndPersistence();
    void rollbackOnDatabaseFailure();
    void sameIdVariantsPreserveCitationOrder();
};
static QVariantList source(QString text, QString id="clip1") {
    return {QVariantMap{{"id",id},{"title","Source"},{"text",text}}};
}
static QVariantList chunks(QVariantList vector) {
    return {QVariantMap{{"text","A chunk"},{"vector",vector}}};
}
void WikiStoreTests::revisionsAndPruning() {
    WikiStore store(":memory:");
    QVERIFY2(store.isOpen(),qPrintable(store.error()));
    QVERIFY(store.savePage("first","First","Draft",source("original")));
    const auto originalHash=store.sources().first().toMap()["hash"].toString();
    QVERIFY(store.putEmbedding("clip1",originalHash,"model",chunks({1.,0.})));
    QVERIFY(store.savePage("second","Second","Other",source("original")));
    QVERIFY(store.savePage("first","First revised","Changed",source("changed")));
    QCOMPARE(store.sources().size(),2);
    QCOMPARE(store.page("second")["sources"].toList().first().toMap()["text"].toString(),"original");
    const auto history=store.revisions("first");
    QCOMPARE(history.size(),2);
    QCOMPARE(history.last().toMap()["sources"].toList().first().toMap()["text"].toString(),"original");
    QVERIFY(store.embeddingCurrent("clip1",originalHash,"model"));
    const auto currentSnapshots = store.page("first")["sources"].toList();
    const auto changedHash = currentSnapshots.first().toMap()["hash"].toString();
    QVERIFY(store.putEmbedding("clip1",changedHash,"model",chunks({0.,1.})));
    const auto hits = store.search({1.,0.},"model");
    QCOMPARE(hits.size(),2);
    QCOMPARE(hits[0].toMap()["pages"].toList(),QVariantList({QVariantMap{{"id","second"},{"title","Second"}}}));
    QCOMPARE(hits[1].toMap()["pages"].toList(),QVariantList({QVariantMap{{"id","first"},{"title","First revised"}}}));
    QVERIFY(!store.savePage("first","Invalid","",source(QString(65537,'a'))));
    QCOMPARE(store.revisions("first").size(),2);
    QVERIFY(!store.savePage("../path","Title","",{}));
    QVERIFY(store.removePage("second"));
    QCOMPARE(store.sources().size(),1);
    QVERIFY(!store.embeddingCurrent("clip1",originalHash,"model"));
    QVERIFY(store.savePage("empty-body","Title",QString(),{}));
    QVERIFY(store.removePage("empty-body"));
    QVERIFY(store.removePage("first"));
    QVERIFY(store.sources().isEmpty());
    QVERIFY(store.revisions("first").isEmpty());
}
void WikiStoreTests::vectorsAndPersistence() {
    QTemporaryDir dir;
    const auto path=dir.filePath("wiki.db");
    QString saved;
    {
        WikiStore store(path);
        QVERIFY(store.savePage("","Page","Body",source("cats","cats")+source("dogs","dogs")));
        saved=store.lastSavedId();
        QVERIFY(!saved.isEmpty());
        const auto sources=store.sources();
        const auto cats=sources[0].toMap(), dogs=sources[1].toMap();
        const auto hash=cats["hash"].toString();
        QVERIFY(!store.putEmbedding("cats",hash,"model",chunks({0.,0.})));
        QVERIFY(!store.putEmbedding("cats",hash,"model",chunks({std::numeric_limits<double>::infinity(),0.})));
        QVERIFY(store.putEmbedding("cats",hash,"model",chunks({4.,0.})+chunks({0.,1.})));
        QVERIFY(!store.putEmbedding("dogs",dogs["hash"].toString(),"model",chunks({1.,0.,0.})));
        QVERIFY(store.putEmbedding("dogs",dogs["hash"].toString(),"model",chunks({-1.,0.})));
        auto results=store.search({1.,0.},"model");
        QCOMPARE(results.size(),2);
        QCOMPARE(results.first().toMap()["id"].toString(),"cats");
        QCOMPARE(results.first().toMap()["score"].toDouble(),1.);
        QCOMPARE(results.last().toMap()["score"].toDouble(),-1.);
        QVERIFY(store.search({1.},"model").isEmpty());
        QVERIFY(!store.error().isEmpty());
        QVERIFY(store.setPreferences("请用中文回答"));
    }
    WikiStore reopened(path);
    QCOMPARE(reopened.preferences(),QString("请用中文回答"));
    QCOMPARE(reopened.page(saved)["title"].toString(),"Page");
    QCOMPARE(reopened.search({1.,0.},"model",1).size(),1);
    QVERIFY(reopened.setPreferences(QString()));
    QCOMPARE(reopened.preferences(),QString());
}
void WikiStoreTests::rollbackOnDatabaseFailure() {
    QTemporaryDir dir;
    const auto path=dir.filePath("wiki.db");
    WikiStore store(path);
    QVERIFY(store.savePage("page","Original","Body",source("old")));
    {
        auto db=QSqlDatabase::addDatabase("QSQLITE","wiki-test-failure");
        db.setDatabaseName(path);
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec("CREATE TRIGGER reject_revision BEFORE INSERT ON wiki_revisions BEGIN SELECT RAISE(ABORT,'test failure'); END"));
        QVERIFY(!store.savePage("page","Changed","Changed",source("new")));
        QCOMPARE(store.page("page")["title"].toString(),"Original");
        QCOMPARE(store.revisions("page").size(),1);
        QCOMPARE(store.sources().first().toMap()["text"].toString(),"old");
    }
    QSqlDatabase::removeDatabase("wiki-test-failure");
}
void WikiStoreTests::sameIdVariantsPreserveCitationOrder() {
    WikiStore store(":memory:");
    const auto selected = source("second version") + source("first version");
    QVERIFY(store.savePage("page","Title","Body",selected));
    const auto snapshots = store.page("page")["sources"].toList();
    QCOMPARE(snapshots.size(),2);
    QCOMPARE(snapshots[0].toMap()["text"].toString(),"second version");
    QCOMPARE(snapshots[1].toMap()["text"].toString(),"first version");
    QCOMPARE(store.revisions("page")[0].toMap()["sources"].toList(),snapshots);
    QCOMPARE(store.sources().size(),2);
    QVERIFY(!store.savePage("page","Duplicate","",source("same")+source("same")));
    QCOMPARE(store.page("page")["sources"].toList(),snapshots);
    auto cancel = std::make_shared<std::atomic_bool>(true);
    QVERIFY(store.search({},"model",8,cancel).isEmpty());
    QVERIFY(store.error().isEmpty());
    for (const auto &snapshot : snapshots) {
        const auto value=snapshot.toMap();
        QVERIFY(store.putEmbedding("clip1",value["hash"].toString(),"model",chunks({1.,0.})));
    }
    QVERIFY(store.search({1.,0.},"model",8,cancel).isEmpty());
    QVERIFY(store.error().isEmpty());
    cancel->store(false);
    QCOMPARE(store.search({1.,0.},"model",8,cancel).size(),2);
}
QTEST_GUILESS_MAIN(WikiStoreTests)
#include "wiki_store_tests.moc"
