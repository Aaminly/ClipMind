#include <QtTest>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include "core/LocalWiki.h"
class LocalWikiTests:public QObject {
    Q_OBJECT
private slots:
    void syncRefreshPreservesDraft() {
        QTemporaryDir dir;LocalModels downloads(dir.filePath("models"));LocalWiki wiki(dir.filePath("wiki.sqlite"),"",&downloads);
        QVERIFY(wiki.collect({QVariantMap{{"id","source"},{"title","title"},{"text","unfinished"}}}));
        const auto draft=wiki.draft();QSignalSpy changed(&wiki,&LocalWiki::libraryChanged);
        wiki.refreshFromSync({"remote"});QCOMPARE(changed.count(),1);QCOMPARE(wiki.draft(),draft);
    }
    void selectedSourcesAndPreferencesStayLocal() {
        QTemporaryDir dir;LocalModels downloads(dir.filePath("models"));LocalWiki wiki(dir.filePath("wiki.sqlite"),"",&downloads);
        const QVariantList sources{QVariantMap{{"id","clip1"},{"title","发布资料"},{"text","通过流水线发布服务。"}}};
        QVERIFY(wiki.pages().isEmpty());QVERIFY(wiki.collect(sources));
        QVERIFY(wiki.pages().isEmpty());
        QVERIFY(wiki.saveDraft("发布","核对后保存的内容 [S1]"));
        QCOMPARE(wiki.pages().size(),1);const auto id=wiki.draft().value("id").toString();
        QVERIFY(wiki.savePreferences("先给结论，使用中文。"));
        QVERIFY(wiki.saveDraft("发布","修正后的内容 [S1]"));
        QCOMPARE(wiki.revisions(id).size(),2);
        QVERIFY(wiki.restoreRevision(id,1));QCOMPARE(wiki.draft().value("body").toString(),QString("核对后保存的内容 [S1]"));
        LocalWiki reopened(dir.filePath("wiki.sqlite"),"",&downloads);QCOMPARE(reopened.preferences(),QString("先给结论，使用中文。"));
        QVERIFY(!wiki.generate("发布",""));QVERIFY(wiki.error().contains("缺少"));
        QVERIFY(!wiki.collect({}));QCOMPARE(wiki.pages().size(),1);
        QVERIFY(wiki.savePreferences(""));QVERIFY(wiki.preferences().isEmpty());
    }
    void realDownloadedModelsRetrieveAndDraft() {
        const auto models=qEnvironmentVariable("CLIPMIND_LOCAL_MODELS");
        const auto worker=qEnvironmentVariable("CLIPMIND_LOCAL_WORKER");
        if(models.isEmpty()||worker.isEmpty()) QSKIP("Run explicitly with downloaded model/worker paths");
        QTemporaryDir dir;
        LocalModels downloads(models);
        LocalWiki wiki(dir.filePath("wiki.sqlite"),worker,&downloads);QVERIFY(wiki.ready());
        const QVariantList deploy{QVariantMap{{"id","deployment"},{"title","上线流程"},{"text","项目使用 GitHub Actions 自动构建 Docker 镜像，运行测试后发布到服务器。发布失败时回滚到上一个镜像版本。"}}};
        const QVariantList food{QVariantMap{{"id","recipe"},{"title","晚饭"},{"text","番茄炒蛋先炒鸡蛋再炒番茄，最后加少许盐。"}}};
        QVERIFY(wiki.collect(deploy));QVERIFY(wiki.saveDraft("上线流程","发布知识 [S1]"));
        wiki.discard();QVERIFY(wiki.collect(food));QVERIFY(wiki.saveDraft("晚饭","做菜知识 [S1]"));
        QElapsedTimer elapsed;elapsed.start();
        QVERIFY(wiki.search("How do I automate software delivery and recover from failed releases?"));
        QTRY_VERIFY_WITH_TIMEOUT(!wiki.busy(),180000);QVERIFY2(wiki.error().isEmpty(),qPrintable(wiki.error()));
        QVERIFY(!wiki.hits().isEmpty());QCOMPARE(wiki.hits().first().toMap().value("id").toString(),QString("deployment"));
        qInfo()<<"local index + retrieval ms"<<elapsed.elapsed();
        wiki.discard();QVERIFY(wiki.collect(deploy));elapsed.restart();
        QVERIFY(wiki.generate("发布与回滚", ""));QTRY_VERIFY_WITH_TIMEOUT(!wiki.busy(),180000);
        QVERIFY2(wiki.error().isEmpty(),qPrintable(wiki.error()));
        const auto body=wiki.draft().value("body").toString();
        QVERIFY2(body.contains("[S1]") && body.contains("Docker"),qPrintable(body));
        QCOMPARE(wiki.pages().size(),2);qInfo()<<"local generation ms"<<elapsed.elapsed()<<body;
        QVERIFY(wiki.search("发布失败怎么办？",true));QTRY_VERIFY_WITH_TIMEOUT(!wiki.busy(),180000);
        QVERIFY2(wiki.error().isEmpty(),qPrintable(wiki.error()));
        const auto answer=wiki.draft().value("body").toString();
        QVERIFY2(answer.contains("[S1]") && answer.contains("回滚"),qPrintable(answer));
        QVERIFY2(!answer.contains("无需手动") && !answer.contains("日志"),qPrintable(answer));QCOMPARE(wiki.pages().size(),2);
        QCOMPARE(wiki.draft().value("sources").toList().first().toMap().value("text"),deploy.first().toMap().value("text"));
        QVERIFY(wiki.search("发布流程"));wiki.cancel();QTRY_VERIFY_WITH_TIMEOUT(!wiki.busy(),5000);
        QCOMPARE(wiki.pages().size(),2);
    }
};
QTEST_GUILESS_MAIN(LocalWikiTests)
#include "local_wiki_tests.moc"
