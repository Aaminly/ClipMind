#include <QtTest>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include "core/SyncJournal.h"
#include "core/AppSettings.h"
#include "platform/MacICloudFiles.h"
#include "core/ICloudSync.h"
#include "core/HistoryStore.h"
#include "core/WikiStore.h"
#include "core/HistoryModel.h"
class MacICloudTests : public QObject {
    Q_OBJECT
private slots:
    void scopeProgressAndCloudDeletionKeepLocalData() {
        QTemporaryDir a,b,cloud;HistoryStore ha(a.filePath("history.sqlite")),hb(b.filePath("history.sqlite"));
        WikiStore wa(a.filePath("wiki.sqlite")),wb(b.filePath("wiki.sqlite"));
        auto add=[&](const QString& text){Clip c;c.kind="text";c.text=text;c.parts={{{"text/plain",text.toUtf8()}}};return ha.save(c);};
        const auto ordinary=add("ordinary"),favorite=add("favorite"),boardClip=add("board item");
        QVERIFY(ha.setPinned(favorite,true));const auto board=ha.createBoard("Favorites","#ff0000");QVERIFY(!board.isEmpty());
        QVERIFY(ha.moveToBoard(boardClip,board));QVERIFY(wa.savePage({},"Wiki","Body",{}));
        auto token=std::make_shared<std::atomic_bool>(false);auto progress=std::make_shared<SyncProgress>();
        QList<QPair<int,int>> reports;
        auto result=exchangeICloud(a.path(),cloud.path(),"a",{},token,true,progress,[&](int done,int total){reports.append({done,total});});
        QVERIFY2(result.error.isEmpty(),qPrintable(result.error));QVERIFY(result.pending);
        QVERIFY(!QFile::exists(cloud.filePath("ClipMind/v1/a/clip-"+ordinary+".json")));
        QVERIFY(QFile::exists(cloud.filePath("ClipMind/v1/a/clip-"+favorite+".json")));
        QVERIFY(QFile::exists(cloud.filePath("ClipMind/v1/a/clip-"+boardClip+".json")));
        QVERIFY(!reports.isEmpty());QVERIFY(reports.last().second>=4);QCOMPARE(reports.last().first,0); // Local disk is not upload confirmation.
        // Model a persisted acknowledgement from an earlier successful upload.
        {SyncJournal journal(a.filePath("history.sqlite"),false,"a");QVERIFY(journal.initialize());
            for(const auto& record:journal.records())if(record.id==favorite)QVERIFY(journal.acknowledge(record));}
        for(int retry=0;retry<2;++retry){
            result=exchangeICloud(a.path(),cloud.path(),"a",{},token,true,progress);
            QVERIFY2(result.error.isEmpty(),qPrintable(result.error));QVERIFY(result.pending);
            QCOMPARE(progress->completed.size(),1);QVERIFY(progress->planned.size()>progress->completed.size());
        }
        result=exchangeICloud(a.path(),cloud.path(),"a",{},token,false,progress);
        QVERIFY2(result.error.isEmpty(),qPrintable(result.error));QVERIFY(QFile::exists(cloud.filePath("ClipMind/v1/a/clip-"+ordinary+".json")));
        result=exchangeICloud(a.path(),cloud.path(),"a",{},token,true);
        QVERIFY(result.error.isEmpty());QVERIFY(QFile::exists(cloud.filePath("ClipMind/v1/a/clip-"+ordinary+".json")));
        result=exchangeICloud(b.path(),cloud.path(),"b",{},token,true);
        QVERIFY2(result.error.isEmpty(),qPrintable(result.error));QVERIFY(hb.get(ordinary).id.isEmpty());
        QCOMPARE(hb.get(favorite).text,QString("favorite"));QCOMPARE(hb.get(boardClip).text,QString("board item"));QCOMPARE(wb.pages().size(),1);
        QVERIFY(ha.remove(favorite));result=exchangeICloud(a.path(),cloud.path(),"a",{},token,true);QVERIFY(result.error.isEmpty());
        result=exchangeICloud(b.path(),cloud.path(),"b",{},token,true);QVERIFY(result.error.isEmpty());QVERIFY(hb.get(favorite).id.isEmpty());
        QFile unrelated(cloud.filePath("unrelated.txt"));QVERIFY(unrelated.open(QIODevice::WriteOnly));unrelated.write("keep");unrelated.close();
        {SyncJournal journal(a.filePath("history.sqlite"),false,"a");QVERIFY(journal.initialize());for(const auto& record:journal.records())QVERIFY(journal.acknowledge(record));}
        token->store(true);QVERIFY(!deleteICloudData(a.path(),cloud.path(),"a",{},token).isEmpty());QVERIFY(QDir(cloud.filePath("ClipMind/v1")).exists());
        token->store(false);QCOMPARE(deleteICloudData(a.path(),cloud.path(),"a",{},token),QString());
        QVERIFY(!QDir(cloud.filePath("ClipMind/v1")).exists());QVERIFY(unrelated.exists());
        QCOMPARE(ha.get(ordinary).text,QString("ordinary"));QCOMPARE(wa.pages().size(),1);
        QVERIFY(!QFile::exists(a.filePath("icloud-publications.json")));
        result=exchangeICloud(a.path(),cloud.path(),"a",{},token);
        QVERIFY2(result.error.isEmpty(),qPrintable(result.error));QVERIFY(QFile::exists(cloud.filePath("ClipMind/v1/a/clip-"+ordinary+".json")));
    }
    void cloudDeletionRejectsSymlinksAndAccountMismatch() {
        QTemporaryDir local,cloud,outside;HistoryStore h(local.filePath("history.sqlite"));WikiStore w(local.filePath("wiki.sqlite"));
        QFile keep(outside.filePath("keep"));QVERIFY(keep.open(QIODevice::WriteOnly));keep.write("keep");keep.close();
        QVERIFY(QDir().mkpath(cloud.filePath("ClipMind/v1/a")));
        QVERIFY(QFile::link(outside.path(),cloud.filePath("ClipMind/v1/a/link")));
        auto token=std::make_shared<std::atomic_bool>(false);
        QVERIFY(!deleteICloudData(local.path(),cloud.path(),"a",{},token).isEmpty());QVERIFY(keep.exists());
        QVERIFY(QFile::remove(cloud.filePath("ClipMind/v1/a/link")));
        QFile ledger(local.filePath("icloud-publications.json"));QVERIFY(ledger.open(QIODevice::WriteOnly));ledger.write("{\"identity\":\"old-account\"}");ledger.close();
        QVERIFY(!deleteICloudData(local.path(),cloud.path(),"a","new-account",token).isEmpty());QVERIFY(QDir(cloud.filePath("ClipMind/v1")).exists());
    }
    void liveICloudRoundTrip() {
        if(!qEnvironmentVariableIsSet("CLIPMIND_LIVE_ICLOUD_TEST"))QSKIP("Set CLIPMIND_LIVE_ICLOUD_TEST for an isolated real iCloud upload test");
        MacICloudFiles files;auto available=files.probe();QVERIFY2(available.available,qPrintable(available.error));
        QVERIFY(files.setRoot(available.root));auto token=std::make_shared<std::atomic_bool>(false);files.setGuard(available.identity,token);
        const auto root=available.root.toLocalFile()+"/ClipMind/Validation/"+QUuid::createUuid().toString(QUuid::WithoutBraces);
        QString error;QVERIFY2(files.write(QUrl::fromLocalFile(root+"/validation.txt"),"ClipMind synthetic sync validation",&error),qPrintable(error));
        qInfo().noquote()<<"Synthetic validation directory:"<<root;
        QTemporaryDir a,b;HistoryStore ha(a.filePath("history.sqlite")),hb(b.filePath("history.sqlite"));WikiStore wa(a.filePath("wiki.sqlite")),wb(b.filePath("wiki.sqlite"));
        Clip c;c.kind="text";c.text="ClipMind iCloud synthetic round trip";c.parts={{{"text/plain",c.text.toUtf8()}}};const auto id=ha.save(c);
        const auto writer=QUuid::createUuid().toString(QUuid::WithoutBraces);SyncExchangeResult ar;
        QElapsedTimer elapsed;elapsed.start();
        do{ar=exchangeICloud(a.path(),root,writer,available.identity,token);if(ar.pending || !ar.error.isEmpty())QTest::qWait(1000);}while((ar.pending || !ar.error.isEmpty()) && elapsed.elapsed()<60000);
        QVERIFY2(ar.error.isEmpty(),qPrintable(ar.error));QVERIFY2(!ar.pending,"iCloud did not report uploaded within 60 seconds; synthetic files retained for diagnosis");
        auto br=exchangeICloud(b.path(),root,"validation-receiver",available.identity,token);QVERIFY2(br.error.isEmpty(),qPrintable(br.error));QCOMPARE(hb.get(id).text,c.text);
        QVERIFY(ha.remove(id));elapsed.restart();
        do{ar=exchangeICloud(a.path(),root,writer,available.identity,token);if(ar.pending || !ar.error.isEmpty())QTest::qWait(1000);}while((ar.pending || !ar.error.isEmpty()) && elapsed.elapsed()<60000);
        QVERIFY2(ar.error.isEmpty(),qPrintable(ar.error));QVERIFY(!ar.pending);
        br=exchangeICloud(b.path(),root,"validation-receiver",available.identity,token);QVERIFY2(br.error.isEmpty(),qPrintable(br.error));QVERIFY(hb.get(id).id.isEmpty());
        QCOMPARE(QDir(root+"/ClipMind/v1/"+writer+"/assets").entryList(QDir::Files).size(),0);
        qInfo()<<"iCloud reported upload complete; isolated receiver applied content and tombstone; owned attachment retired";
        QVERIFY(files.probe().identity==available.identity);QVERIFY(QDir(root).removeRecursively());
    }
    void syncRefreshNotifiesBoards() {
        HistoryModel history(":memory:",nullptr);QSignalSpy boards(&history,&HistoryModel::boardsChanged);
        history.refreshFromSync({},true);QCOMPARE(boards.count(),1);
        QVERIFY(history.createText("test"));const auto id=history.data(history.index(0),HistoryModel::Id).toString();QSignalSpy changes(&history,&QAbstractItemModel::dataChanged);
        history.refreshFromSync({id},false);bool imageRole=false;for(const auto& change:changes)imageRole |= change[2].value<QList<int>>().contains(HistoryModel::ImageVersion);QVERIFY(imageRole);
    }
    void savedConflictsRemainVisibleWhenSyncIsOff() {
        QTemporaryDir a,b;HistoryStore ha(a.filePath("history.sqlite")),hb(b.filePath("history.sqlite"));WikiStore wa(a.filePath("wiki.sqlite"));
        Clip c;c.kind="text";c.text="base";c.parts={{{"text/plain","base"}}};auto id=ha.save(c);
        SyncJournal ja(a.filePath("history.sqlite"),false,"a"),jb(b.filePath("history.sqlite"),false,"b");QVERIFY(ja.initialize());QVERIFY(jb.initialize());
        auto base=ja.records().first();auto hash=base.fields["content"].value.toObject()["hash"].toString();QVERIFY(jb.accept(base,{{hash,ja.payload(hash)}}));
        QVERIFY(ha.updateText(id,"a edit"));QVERIFY(hb.updateText(id,"b edit"));QVERIFY(ja.flush());QVERIFY(jb.flush());
        auto changed=jb.records().first();hash=changed.fields["content"].value.toObject()["hash"].toString();QVERIFY(ja.accept(changed,{{hash,jb.payload(hash)}}));QVERIFY(!ja.conflicts().isEmpty());
        AppSettings settings(a.filePath("settings.ini"));ICloudSync service(a.path(),&settings);
        QCOMPARE(service.conflicts().size(),ja.conflicts().size());QVERIFY(!settings.values()["icloudSync"].toBool());QVERIFY(!QFile::exists(a.filePath("icloud-publications.json")));
    }
    void retirementNeedsEveryProof() {
        SyncRetirement s{true,false,false,true,false,true};QVERIFY(canRetire(s));
        s.referenced=true;QVERIFY(!canRetire(s));s.referenced=false;
        s.owned=false;QVERIFY(!canRetire(s));s.owned=true;
        s.pending=true;QVERIFY(!canRetire(s));s.pending=false;
        s.replacementUploaded=false;QVERIFY(!canRetire(s));s.replacementUploaded=true;
        s.conflicted=true;QVERIFY(!canRetire(s));s.conflicted=false;
        s.enabled=false;QVERIFY(!canRetire(s));
    }
    void twoDirectoriesExchangeRealFiles() {
        QTemporaryDir a,b,cloud;HistoryStore ha(a.filePath("history.sqlite")),hb(b.filePath("history.sqlite"));
        WikiStore wa(a.filePath("wiki.sqlite")),wb(b.filePath("wiki.sqlite"));
        Clip c;c.kind="text";c.text="across devices";c.parts={{{"text/plain","across devices"}}};const auto id=ha.save(c);
        QVERIFY(!id.isEmpty());auto cancel=std::make_shared<std::atomic_bool>(false);
        auto ar=exchangeICloud(a.path(),cloud.path(),"a",{},cancel);QVERIFY2(ar.error.isEmpty(),qPrintable(ar.error));
        auto own=exchangeICloud(a.path(),cloud.path(),"a",{},cancel);QVERIFY2(own.error.isEmpty(),qPrintable(own.error));QVERIFY(own.historyIds.isEmpty());QVERIFY(!own.history);
        auto br=exchangeICloud(b.path(),cloud.path(),"b",{},cancel);QVERIFY2(br.error.isEmpty(),qPrintable(br.error));
        QCOMPARE(hb.get(id).text,c.text);QVERIFY(ar.pending); // A local directory is not an uploaded iCloud file.
        QVERIFY(hb.updateText(id,"edited remotely"));
        br=exchangeICloud(b.path(),cloud.path(),"b",{},cancel);QVERIFY2(br.error.isEmpty(),qPrintable(br.error));
        ar=exchangeICloud(a.path(),cloud.path(),"a",{},cancel);QVERIFY2(ar.error.isEmpty(),qPrintable(ar.error));
        QCOMPARE(ha.get(id).text,QString("edited remotely"));QVERIFY(ar.bytes>0);
        cancel->store(true);auto cancelled=exchangeICloud(a.path(),cloud.path(),"a",{},cancel);QVERIFY(!cancelled.error.isEmpty());
    }
    void acknowledgedPublicationsFollowRemoteEdits() {
        QTemporaryDir a,b,cloud;HistoryStore ha(a.filePath("history.sqlite")),hb(b.filePath("history.sqlite"));WikiStore wa(a.filePath("wiki.sqlite")),wb(b.filePath("wiki.sqlite"));
        Clip c;c.kind="text";c.text="one";c.parts={{{"text/plain","one"}}};auto id=ha.save(c);auto token=std::make_shared<std::atomic_bool>(false);
        auto ar=exchangeICloud(a.path(),cloud.path(),"a",{},token);QVERIFY2(ar.error.isEmpty(),qPrintable(ar.error));
        QFile originalFile(cloud.filePath("ClipMind/v1/a/clip-"+id+".json"));QVERIFY(originalFile.open(QIODevice::ReadOnly));const auto originalBytes=originalFile.readAll();originalFile.close();
        {SyncJournal j(a.filePath("history.sqlite"),false,"a");QVERIFY(j.initialize());for(const auto& r:j.records())QVERIFY(j.acknowledge(r));}
        auto br=exchangeICloud(b.path(),cloud.path(),"b",{},token);QVERIFY2(br.error.isEmpty(),qPrintable(br.error));QVERIFY(hb.updateText(id,"two"));
        br=exchangeICloud(b.path(),cloud.path(),"b",{},token);QVERIFY(br.error.isEmpty());ar=exchangeICloud(a.path(),cloud.path(),"a",{},token);QVERIFY(ar.error.isEmpty());
        QFile metadata(cloud.filePath("ClipMind/v1/a/clip-"+id+".json"));QVERIFY(metadata.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(metadata.readAll()).object()["record"].toObject()["fields"].toObject()["content"].toObject()["value"].toObject()["text"].toString(),QString("two"));metadata.close();
        // Provider-selected old current version must not be trusted just because our ledger says H2.
        QVERIFY(originalFile.open(QIODevice::WriteOnly|QIODevice::Truncate));originalFile.write(originalBytes);originalFile.close();
        ar=exchangeICloud(a.path(),cloud.path(),"a",{},token);QVERIFY2(ar.error.isEmpty(),qPrintable(ar.error));
        QVERIFY(metadata.open(QIODevice::ReadOnly));QCOMPARE(QJsonDocument::fromJson(metadata.readAll()).object()["record"].toObject()["fields"].toObject()["content"].toObject()["value"].toObject()["text"].toString(),QString("two"));
    }
    void largeSupportedTextRoundTrips() {
        QTemporaryDir a,b,cloud;HistoryStore ha(a.filePath("history.sqlite")),hb(b.filePath("history.sqlite"));WikiStore wa(a.filePath("wiki.sqlite")),wb(b.filePath("wiki.sqlite"));
        Clip c;c.kind="text";c.text=QString(17*1024*1024,'x');c.parts={{{"text/plain",c.text.toUtf8()}}};auto id=ha.save(c);QVERIFY(!id.isEmpty());auto token=std::make_shared<std::atomic_bool>(false);
        auto ar=exchangeICloud(a.path(),cloud.path(),"a",{},token);QVERIFY2(ar.error.isEmpty(),qPrintable(ar.error));
        auto br=exchangeICloud(b.path(),cloud.path(),"b",{},token);QVERIFY2(br.error.isEmpty(),qPrintable(br.error));QCOMPARE(hb.get(id).text,c.text);
        ar=exchangeICloud(a.path(),cloud.path(),"a",{},token);QVERIFY2(ar.error.isEmpty(),qPrintable(ar.error));
    }
    void rejectsPoisonedLocalLedger() {
        QTemporaryDir local,cloud;HistoryStore h(local.filePath("history.sqlite"));WikiStore w(local.filePath("wiki.sqlite"));
        QFile ledger(local.filePath("icloud-publications.json"));QVERIFY(ledger.open(QIODevice::WriteOnly));ledger.write("{\"device\":\"a\",\"retired\":[\"../../../../unrelated\"]}");ledger.close();
        auto result=exchangeICloud(local.path(),cloud.path(),"a",{},std::make_shared<std::atomic_bool>(false));QVERIFY(!result.error.isEmpty());
        const auto hash=QString(64,'a'),filename=hash+"-11111111-1111-1111-1111-111111111111.bin";
        QJsonObject poisoned{{"device","a"},{"retired",QJsonArray{filename}},{"published",QJsonObject{{"clip-item.json",QJsonObject{{"assets",QJsonObject{{hash,filename}}}}}}}};
        QVERIFY(ledger.open(QIODevice::WriteOnly|QIODevice::Truncate));ledger.write(QJsonDocument(poisoned).toJson());ledger.close();
        result=exchangeICloud(local.path(),cloud.path(),"a",{},std::make_shared<std::atomic_bool>(false));QVERIFY(result.error.contains("仍被已发布内容引用"));
    }
    void coordinatedFilesAreNotCloudProof() {
        QTemporaryDir temp;MacICloudFiles files;
        QVERIFY(files.startWatching(QUrl::fromLocalFile(temp.path())));
        const auto url=QUrl::fromLocalFile(temp.filePath("nested/item.json"));
        QString error;QVERIFY2(files.write(url,"{\"schema\":1}",&error),qPrintable(error));
        QCOMPARE(files.read(url,1024,&error),QByteArray("{\"schema\":1}"));
        QVERIFY(files.readConflicts(url,1024,&error).isEmpty());QVERIFY(error.isEmpty());
        QVERIFY(!files.state(url).uploaded);QVERIFY(files.read(url,2,&error).isEmpty());QVERIFY(!error.isEmpty());
        QVERIFY(files.remove(url,&error));QVERIFY(!QFile::exists(url.toLocalFile()));
    }
    void rejectsEscapesAndSymlinks() {
        QTemporaryDir temp,outside;MacICloudFiles files;QVERIFY(files.startWatching(QUrl::fromLocalFile(temp.path())));
        QString error;const auto secret=outside.filePath("secret");QFile f(secret);QVERIFY(f.open(QIODevice::WriteOnly));f.write("private");f.close();
        QVERIFY(QFile::link(outside.path(),temp.filePath("link")));
        const auto escape=QUrl::fromLocalFile(temp.filePath("link/secret"));
        QVERIFY(files.read(escape,100,&error).isEmpty());QVERIFY(!error.isEmpty());
        QVERIFY(!files.write(escape,"changed",&error));QVERIFY(!files.remove(escape,&error));
        QVERIFY(!files.write(QUrl::fromLocalFile(secret),"changed",&error));
        QVERIFY(f.open(QIODevice::ReadOnly));QCOMPARE(f.readAll(),QByteArray("private"));
    }
};
QTEST_GUILESS_MAIN(MacICloudTests)
#include "mac_icloud_tests.moc"
