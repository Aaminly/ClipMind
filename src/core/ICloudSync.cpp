#include "ICloudSync.h"
#include "AppSettings.h"
#include "SyncJournal.h"
#include "HistoryStore.h"
#include "ClipboardFormats.h"
#include <QBuffer>
#include "WikiStore.h"
#include "platform/MacICloudFiles.h"
#include <QtConcurrent>
#include <QSaveFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFileInfo>
#include <QDir>
#include <QDateTime>
#include <QRegularExpression>
#include <QUuid>

using namespace ClipSync;
namespace {
QUrl url(const QString& path){return QUrl::fromLocalFile(path);}
QString nameOf(const Record& r){return r.type+"-"+r.id+".json";}
QString hashOf(const Record& r){return r.fields.value("content").value.toObject()["hash"].toString();}
bool assetName(const QString& name){static const QRegularExpression p("^[a-f0-9]{64}-[a-f0-9]{8}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{12}\\.bin$");return p.match(name).hasMatch();}
bool dead(const Record& r){return r.fields.value("deleted").value.toBool();}
bool inScope(const Record& r,bool favoritesOnly){
    if(!favoritesOnly || r.type!="clip")return true;
    const auto membership=r.fields.value("membership").value.toObject();
    return membership["pinned"].toBool() || !membership["board"].toString().isEmpty();
}
QString recordHash(const Record& r){return QString::fromLatin1(digest(r).toHex());}
QString uploadKey(const Record& r){return "upload/"+nameOf(r)+"/"+recordHash(r);}
QString downloadKey(const QUrl& path){return "download/"+path.toString()+"/"+QString::number(QFileInfo(path.toLocalFile()).lastModified().toMSecsSinceEpoch());}
bool saveJson(const QString& path,const QJsonObject& object,QString& error){
    QSaveFile file(path);if(!file.open(QIODevice::WriteOnly)){error=file.errorString();return false;}
    const auto data=QJsonDocument(object).toJson(QJsonDocument::Compact);
    if(file.write(data)!=data.size() || !file.commit()){error=file.errorString();return false;}return true;
}
QJsonObject readJson(const QString& path,QString& error){
    if(!QFile::exists(path))return {};QFile file(path);if(!file.open(QIODevice::ReadOnly)){error=file.errorString();return {};}
    if(file.size()>32*1024*1024){error="本机同步账本超过读取上限";return {};}
    QJsonParseError parse;auto document=QJsonDocument::fromJson(file.readAll(),&parse);
    if(parse.error!=QJsonParseError::NoError || !document.isObject()){error="本机同步账本损坏，未覆盖原数据";return {};}return document.object();
}
}
bool canRetire(const SyncRetirement& s){return s.enabled && s.owned && !s.referenced && !s.pending && s.replacementUploaded && !s.conflicted;}
SyncExchangeResult exchangeICloud(const QString& directory,const QString& root,const QString& device,const QByteArray& identity,const std::shared_ptr<std::atomic_bool>& cancelled,bool favoritesOnly,const std::shared_ptr<SyncProgress>& suppliedProgress,const std::function<void(int,int)>& report){
    SyncExchangeResult result;
    const auto progress=suppliedProgress?suppliedProgress:std::make_shared<SyncProgress>();
    auto notify=[&]{if(report)report(progress->completed.size(),progress->planned.size());};
    auto complete=[&](const QString& key){if(progress->planned.contains(key) && !progress->completed.contains(key)){progress->completed.insert(key);notify();}};
    auto stopped=[&]{if(cancelled->load()){result.error="同步已停止";return true;}return false;};
    if(stopped())return result;
    MacICloudFiles files;if(!files.setRoot(url(root))){result.error="同步目录不可访问";return result;}files.setGuard(identity,cancelled);
    const auto ledgerPath=directory+"/icloud-publications.json";
    auto ledger=readJson(ledgerPath,result.error);if(!result.error.isEmpty())return result;
    if(!identity.isEmpty() && ledger.contains("identity") && ledger["identity"].toString()!=QString::fromLatin1(identity)){result.error="iCloud 账户已更换。为避免把旧账户内容上传到新账户，同步已暂停。";return result;}
    if(ledger.contains("device") && ledger["device"]!=device){ledger.remove("assets");ledger.remove("published");ledger.remove("retired");ledger.remove("received");}
    if(!validId(device)){result.error="同步设备标识无效";return result;}
    const auto storedAssets=ledger["assets"].toObject(),storedPublications=ledger["published"].toObject();
    for(auto it=storedAssets.begin();it!=storedAssets.end();++it)if(it.key().size()!=64 || !assetName(it.value().toString()) || !it.value().toString().startsWith(it.key()+"-")){result.error="本机同步附件账本无效";return result;}
    for(const auto& item:ledger["retired"].toArray())if(!assetName(item.toString())){result.error="本机附件回收账本无效";return result;}
    static const QRegularExpression metadataName("^(clip|board|wiki|revision)-[A-Za-z0-9_-]{1,128}\\.json$");
    for(auto it=storedPublications.begin();it!=storedPublications.end();++it)if(!metadataName.match(it.key()).hasMatch() || !it.value().isObject()){result.error="本机同步发布账本无效";return result;}
    QSet<QString> referencedLifecycles;
    for(const auto& publication:storedPublications)for(const auto& ref:publication.toObject()["assets"].toObject())referencedLifecycles.insert(ref.toString());
    for(const auto& retired:ledger["retired"].toArray())if(referencedLifecycles.contains(retired.toString())){result.error="附件回收账本仍被已发布内容引用，已停止回收";return result;}
    ledger["device"]=device;if(!identity.isEmpty())ledger["identity"]=QString::fromLatin1(identity);
    if(!saveJson(ledgerPath,ledger,result.error))return result;
    SyncJournal history(directory+"/history.sqlite",false,device),wiki(directory+"/wiki.sqlite",true,device);
    if(!history.initialize()){result.error=history.error();return result;}if(!wiki.initialize()){result.error=wiki.error();return result;}
    const QString protocol=root+"/ClipMind/v1",owned=protocol+"/"+device;
    auto received=ledger["received"].toObject();
    QMap<QString,QString> known,knownContent;
    for(const auto& r:history.records()){known[nameOf(r)]=recordHash(r);knownContent[nameOf(r)]=hashOf(r);}
    if(!history.error().isEmpty()){result.error=history.error();return result;}
    for(const auto& r:wiki.records())known[nameOf(r)]=recordHash(r);
    if(!wiki.error().isEmpty()){result.error=wiki.error();return result;}
    // Only metadata is read during discovery; original images are fetched once by their digest.
    // ponytail: directory discovery is O(records); use file-presenter URL deltas if large libraries measure poorly.
    QList<QUrl> remoteFiles;QSet<QString> conflictedOwned;QMap<QString,QJsonObject> currentPublications;bool nativeConflicts=false;
    if(QFileInfo(protocol).exists()){
        const auto peers=files.entries(url(protocol),&result.error);if(!result.error.isEmpty())return result;
        for(const auto& peer:peers){
            const auto owner=QFileInfo(peer.toLocalFile()).fileName();if(!validId(owner) || !QFileInfo(peer.toLocalFile()).isDir())continue;
            const auto entries=files.entries(peer,&result.error);if(!result.error.isEmpty())return result;
            for(const auto& entry:entries)if(entry.fileName().endsWith(".json"))remoteFiles.append(entry);
        }
    }
    // A retry keeps confirmed work. Only a changed record version starts new work.
    const auto initialPending=history.records(true)+wiki.records(true);
    if(!history.error().isEmpty() || !wiki.error().isEmpty()){result.error=history.error()+wiki.error();return result;}
    QSet<QString> pendingNames;for(const auto& r:initialPending)pendingNames.insert(nameOf(r));
    QSet<QString> planned;
    for(const auto& r:history.records()+wiki.records())if(inScope(r,favoritesOnly) || (dead(r) && storedPublications.contains(nameOf(r)))){
        if(!pendingNames.contains(nameOf(r)) && !storedPublications.contains(nameOf(r)))continue;
        const auto key=uploadKey(r);planned.insert(key);
        if(!pendingNames.contains(nameOf(r)) && storedPublications[nameOf(r)].toObject()["digest"]==recordHash(r) && QFileInfo::exists(owned+"/"+nameOf(r)))progress->completed.insert(key);
    }
    if(!history.error().isEmpty() || !wiki.error().isEmpty()){result.error=history.error()+wiki.error();return result;}
    for(const auto& path:remoteFiles)if(QFileInfo(QFileInfo(path.toLocalFile()).path()).fileName()!=device)planned.insert(downloadKey(path));
    progress->planned=planned;progress->completed.intersect(planned);notify();
    std::sort(remoteFiles.begin(),remoteFiles.end(),[](const QUrl& a,const QUrl& b){
        auto rank=[](const QUrl& u){return u.fileName().startsWith("board-")?0:u.fileName().startsWith("revision-")?1:2;};
        return rank(a)==rank(b)?a.toString()<b.toString():rank(a)<rank(b);
    });
    for(const auto& path:remoteFiles){
        if(stopped())return result;
        const auto state=files.state(path);nativeConflicts |= state.conflicted;
        if(state.conflicted && QFileInfo(QFileInfo(path.toLocalFile()).path()).fileName()==device)conflictedOwned.insert(path.fileName());
        const auto bytes=files.read(path,512LL*1024*1024,&result.error);
        if(!result.error.isEmpty()){result.pending=true;return result;}
        QList<QByteArray> versions;if(state.conflicted)versions=files.readConflicts(path,512LL*1024*1024,&result.error);if(!result.error.isEmpty())return result;
        versions.prepend(bytes);
        for(const auto& versionBytes:versions){
        QJsonParseError parse;const auto document=QJsonDocument::fromJson(versionBytes,&parse);const auto envelope=document.object();
        const auto owner=QFileInfo(QFileInfo(path.toLocalFile()).path()).fileName();
        auto record=decode(envelope["record"].toObject(),&result.error);
        if(parse.error!=QJsonParseError::NoError || !record || envelope["schema"]!=1 || envelope["owner"]!=owner || path.fileName()!=nameOf(*record)){
            if(result.error.isEmpty())result.error="iCloud 同步文件格式或发布者不匹配";return result;
        }
        auto& journal=(record->type=="wiki" || record->type=="revision")?wiki:history;
        const auto key=owner+"/"+path.fileName(),version=recordHash(*record);
        if(owner==device && versionBytes==bytes)currentPublications[path.fileName()]={{"digest",version},{"assets",envelope["assets"]}};
        if(!inScope(*record,favoritesOnly) && !(dead(*record) && (received.contains(key) || storedPublications.contains(path.fileName())))){
            progress->planned.remove(downloadKey(path));progress->completed.remove(downloadKey(path));notify();continue;
        }
        if((received[key]==version && known.contains(nameOf(*record))) || known.value(nameOf(*record))==version){received[key]=version;continue;}
        QMap<QString,QByteArray> payloads;
        if(record->type=="clip" && !dead(*record)){
            const auto hash=hashOf(*record);auto blob=journal.payload(hash);
            if(blob.isEmpty()){
                const auto filename=envelope["assets"].toObject()[hash].toString();
                if(!assetName(filename) || !filename.startsWith(hash+"-")){result.error="同步附件路径无效";return result;}
                blob=files.read(url(protocol+"/"+owner+"/assets/"+filename),64LL*1024*1024,&result.error);
                if(!result.error.isEmpty()){result.pending=true;return result;}
            }payloads[hash]=blob;
        }
        if(stopped())return result;
        if(!journal.accept(*record,payloads)){result.error=journal.error();return result;}
        received[key]=version;
        if(record->type=="wiki")result.wikiIds.append(record->id);
        else if(record->type=="clip"){result.history=true;if(knownContent.value(nameOf(*record))!=hashOf(*record))result.historyIds.append(record->id);}
        else if(record->type=="board")result.boards=true;
        }
        complete(downloadKey(path));
    }
    ledger["received"]=received;
    auto assets=ledger["assets"].toObject(),published=ledger["published"].toObject();
    auto retired=ledger["retired"].toArray();
    if(!history.flush()){result.error=history.error();return result;}if(!wiki.flush()){result.error=wiki.error();return result;}
    auto pending=history.records(true);if(!history.error().isEmpty()){result.error=history.error();return result;}
    pending+=wiki.records(true);if(!wiki.error().isEmpty()){result.error=wiki.error();return result;}
    // Keep our previous publications current before their superseded assets can be retired.
    QSet<QString> queued;for(const auto& r:pending)queued.insert(nameOf(r));
    const auto allRecords=history.records()+wiki.records();
    if(!history.error().isEmpty() || !wiki.error().isEmpty()){result.error=history.error()+wiki.error();return result;}
    for(const auto& r:allRecords)if(((published.contains(nameOf(r)) && (published[nameOf(r)].toObject()["digest"]!=recordHash(r) || !QFileInfo::exists(owned+"/"+nameOf(r)) || (currentPublications.contains(nameOf(r)) && currentPublications[nameOf(r)]!=published[nameOf(r)].toObject()))) || conflictedOwned.contains(nameOf(r))) && !queued.contains(nameOf(r)))pending.append(r);
    pending.erase(std::remove_if(pending.begin(),pending.end(),[&](const Record& r){return !inScope(r,favoritesOnly) && !(dead(r) && published.contains(nameOf(r)));}),pending.end());
    // Remote merges can replace local versions discovered at the start of this round.
    QSet<QString> currentUploads;for(const auto& r:allRecords)if(inScope(r,favoritesOnly) || (dead(r) && published.contains(nameOf(r))))currentUploads.insert(uploadKey(r));
    for(auto it=progress->planned.begin();it!=progress->planned.end();)if(it->startsWith("upload/") && !currentUploads.contains(*it))it=progress->planned.erase(it);else ++it;
    progress->completed.intersect(progress->planned);
    for(const auto& record:pending){progress->planned.insert(uploadKey(record));progress->completed.remove(uploadKey(record));}notify();
    result.pending=pending.size()>100;int count=0;
    for(const auto& record:pending){
        if(stopped())return result;if(count++>=100)break;
        QJsonObject references;
        if(record.type=="clip" && !dead(record)){
            const auto hash=hashOf(record);auto filename=assets[hash].toString();
            if(filename.isEmpty()){filename=hash+"-"+QUuid::createUuid().toString(QUuid::WithoutBraces)+".bin";assets[hash]=filename;ledger["assets"]=assets;if(!saveJson(ledgerPath,ledger,result.error))return result;}
            const auto file=url(owned+"/assets/"+filename);
            if(!QFileInfo::exists(file.toLocalFile())){
                const auto payload=history.payload(hash);if(payload.isEmpty()){result.error="待传附件缺失";return result;}
                if(!files.write(file,payload,&result.error))return result;
            }
            references[hash]=filename;
        }
        const auto name=nameOf(record),hash=recordHash(record);const auto file=url(owned+"/"+name);
        const QJsonObject publication{{"digest",hash},{"assets",references}};
        if(published[name]!=publication || (currentPublications.contains(name) && currentPublications[name]!=publication) || !QFileInfo::exists(file.toLocalFile())){
            const QJsonObject envelope{{"schema",1},{"owner",device},{"record",encode(record)},{"assets",references}};
            if(!files.write(file,QJsonDocument(envelope).toJson(QJsonDocument::Compact),&result.error))return result;
            published[name]=publication;ledger["published"]=published;
            if(!saveJson(ledgerPath,ledger,result.error))return result;
        }
        auto info=files.state(file);
        if(info.uploaded && info.conflicted){if(!files.resolveReadConflicts(file,&result.error))return result;info=files.state(file);}
        bool uploaded=info.uploaded && !info.conflicted;
        if(!info.error.isEmpty()){result.error=info.error;return result;}
        for(const auto& ref:references){auto asset=files.state(url(owned+"/assets/"+ref.toString()));uploaded &= asset.uploaded && !asset.conflicted;if(!asset.error.isEmpty()){result.error=asset.error;return result;}}
        if(uploaded){auto& journal=(record.type=="wiki" || record.type=="revision")?wiki:history;if(!journal.acknowledge(record)){result.error=journal.error();return result;}complete(uploadKey(record));}
        else result.pending=true;
    }
    result.conflicts=history.conflicts()+wiki.conflicts();
    QSet<QString> needed;
    for(const auto& r:history.records())if(!dead(r) && r.type=="clip")needed.insert(hashOf(r));
    for(const auto& item:result.conflicts){auto decoded=decode(QJsonObject::fromVariantMap(item.toMap()["record"].toMap()),&result.error);if(decoded && decoded->type=="clip")needed.insert(hashOf(*decoded));}
    if(!result.error.isEmpty())return result;
    // Never retire bytes while any current publication still points at that lifecycle.
    for(const auto& publication:published)for(const auto& ref:publication.toObject()["assets"].toObject()){
        const auto filename=ref.toString();if(!assetName(filename)){result.error="同步发布附件引用无效";return result;}needed.insert(filename.left(64));
    }
    bool allUploaded=!result.pending && !nativeConflicts;
    for(auto it=published.begin();it!=published.end();++it){const auto state=files.state(url(owned+"/"+it.key()));allUploaded &= state.uploaded && !state.conflicted && state.error.isEmpty();}
    for(auto it=assets.begin();it!=assets.end();){
        SyncRetirement proof{true,needed.contains(it.key()),result.pending,allUploaded,false,!cancelled->load()};
        if(canRetire(proof)){retired.append(it.value());it=assets.erase(it);}else ++it;
    }
    ledger["assets"]=assets;ledger["retired"]=retired;ledger["published"]=published;
    if(!saveJson(ledgerPath,ledger,result.error))return result;
    if(allUploaded){
        QJsonArray remaining;
        for(const auto& item:retired){if(stopped())return result;const auto file=url(owned+"/assets/"+item.toString());
            if(QFileInfo::exists(file.toLocalFile()) && !files.remove(file,&result.error)){remaining.append(item);break;}}
        if(!result.error.isEmpty())return result;ledger["retired"]=remaining;if(!saveJson(ledgerPath,ledger,result.error))return result;
    }
    if(QFileInfo(protocol).exists()){
        QList<QUrl> directories{url(protocol)};
        while(!directories.isEmpty()){
            if(stopped())return result;const auto entries=files.entries(directories.takeLast(),&result.error);if(!result.error.isEmpty())return result;
            for(const auto& entry:entries){
                if(QFileInfo(entry.toLocalFile()).isDir())directories.append(entry);
                else {auto info=files.state(entry);if(info.logicalBytes<0){result.usageComplete=false;}else result.bytes+=info.logicalBytes;}
            }
        }
    }
    return result;
}
QString deleteICloudData(const QString& directory,const QString& root,const QString& device,const QByteArray& identity,const std::shared_ptr<std::atomic_bool>& cancelled){
    QString error;const auto ledgerPath=directory+"/icloud-publications.json";const auto ledger=readJson(ledgerPath,error);
    if(!error.isEmpty())return error;
    if(!identity.isEmpty() && ledger.contains("identity") && ledger["identity"].toString()!=QString::fromLatin1(identity))return "iCloud 账户已更换，未删除云端数据";
    if(!validId(device))return "同步设备标识无效";
    MacICloudFiles files;if(!files.setRoot(url(root)))return "同步目录不可访问";files.setGuard(identity,cancelled);
    if(!files.removeSyncData(&error))return error;
    // Re-enabling must republish local records even if they were acknowledged before deletion.
    for(bool isWiki:{false,true}){
        SyncJournal journal(directory+(isWiki?"/wiki.sqlite":"/history.sqlite"),isWiki,device);
        if(!journal.initialize() || !journal.queueAll())return journal.error();
    }
    if(QFile::exists(ledgerPath) && !QFile::remove(ledgerPath))return "云端文件已删除，但无法重置本机同步账本；同步保持关闭";
    return {};
}
ICloudSync::ICloudSync(const QString& d,AppSettings* s,QObject* p):QObject(p),directory(d),settings(s),files(new MacICloudFiles(this)){
    timer.setSingleShot(true);connect(&timer,&QTimer::timeout,this,&ICloudSync::run);
    auto schedule=[this]{if(desired){if(future.isRunning())rerun=true;else timer.start(500);}};
    connect(files,&MacICloudFiles::filesChanged,this,schedule);
    connect(&local,&QFileSystemWatcher::fileChanged,this,[schedule](const QString&){schedule();});
    connect(&local,&QFileSystemWatcher::directoryChanged,this,[this](const QString&){watchLocal();});
    connect(files,&MacICloudFiles::identityChanged,this,[this]{
        if(cancelled)cancelled->store(true);timer.stop();files->stopWatching();
        desired=false;current["enabled"]=false;current["phase"]="error";current["error"]="iCloud 账户已变化，同步已暂停；恢复原账户后重试";current["canRetry"]=true;emit changed();
    });
    connect(&deletion,&QFutureWatcher<QString>::finished,this,[this]{
        deleting=false;const auto error=deletion.result();current["error"]=error.isEmpty()?QString():"删除未完成，可能已有部分云端文件被删除；本地记录保留。\n"+error;
        current["phase"]=error.isEmpty()?"cleared":"error";current["canRetry"]=false;
        if(error.isEmpty()){current["bytes"]=qint64(0);current["usageComplete"]=true;current.remove("lastProcessed");current.remove("lastUploaded");}
        current.remove("completed");current.remove("total");progress=std::make_shared<SyncProgress>();emit changed();
    });
    connect(&future,&QFutureWatcher<SyncExchangeResult>::finished,this,[this]{
        if(deleting){startDeletion();return;}
        if(!desired || (cancelled && cancelled->load())){if(desired)timer.start(0);return;}
        const auto result=future.result();conflictsLoaded=result.error.isEmpty();if(conflictsLoaded)currentConflicts=result.conflicts;
        if(result.error.isEmpty()){current["bytes"]=result.bytes;current["usageComplete"]=result.usageComplete;}current["pending"]=result.pending;current["error"]=result.error;
        if(result.error.isEmpty()){
            current["phase"]=result.pending?"waiting":"idle";current["lastProcessed"]=QDateTime::currentDateTime();
            if(!result.pending)current["lastUploaded"]=QDateTime::currentDateTime();backoff=3000;
        }else current["phase"]=result.pending?"waiting":"error";
        current["canRetry"]=result.pending || !result.error.isEmpty();emit changed();
        if(result.history || result.boards)emit historyChanged(result.historyIds,result.boards);
        if(!result.wikiIds.isEmpty())emit wikiChanged(result.wikiIds);
        watchLocal();
        if(rerun || result.pending || !result.error.isEmpty()){
            timer.start(rerun?500:backoff);rerun=false;backoff=qMin(backoff*2,60000);
        }
    });
}
ICloudSync::~ICloudSync(){if(cancelled)cancelled->store(true);timer.stop();files->stopWatching();future.waitForFinished();deletion.waitForFinished();}
void ICloudSync::requestEnabled(bool enabled){
    if(deleting)return;
    if(!enabled){
        if(!settings->setValue("icloudSync",false)){current["error"]=settings->error();emit changed();return;}
        desired=false;current["enabled"]=false;if(cancelled)cancelled->store(true);timer.stop();files->stopWatching();
        if(!local.files().isEmpty())local.removePaths(local.files());if(!local.directories().isEmpty())local.removePaths(local.directories());
        current["phase"]="off";current["error"]="";current["canRetry"]=false;emit changed();return;
    }
    if(!desired){progress=std::make_shared<SyncProgress>();current.remove("completed");current.remove("total");}
    desired=true;current["enabled"]=true;current["phase"]="preparing";current["error"]="";emit changed();
    if(future.isRunning()){rerun=true;return;}run();
}
void ICloudSync::retry(){backoff=3000;requestEnabled(true);}
void ICloudSync::setScope(const QString& scope){
    if(deleting)return;
    if(!settings->setValue("icloudScope",scope)){current["error"]=settings->error();emit changed();return;}
    if(cancelled)cancelled->store(true);progress=std::make_shared<SyncProgress>();current.remove("completed");current.remove("total");
    emit changed();if(desired)retry();
}
void ICloudSync::deleteCloudData(){
    if(deleting)return;
    requestEnabled(false);if(settings->values().value("icloudSync").toBool())return;
    deleting=true;rerun=false;current["phase"]="deleting";current["error"]="";emit changed();
    if(!future.isRunning())startDeletion();
}
void ICloudSync::startDeletion(){
    if(deletion.isRunning())return;
    QString error;QFile permission(directory+"/icloud-access.bookmark");
    if(permission.exists() && (!permission.open(QIODevice::ReadOnly) || permission.size()>1024*1024 || !files->restoreAccess(permission.readAll(),&error)))
        if(error.isEmpty())error="无法恢复 iCloud 目录访问授权";
    const auto available=files->probe();if(error.isEmpty() && !available.available)error=available.error;
    if(error.isEmpty() && device.isEmpty())device=files->deviceIdentity(&error);
    if(!error.isEmpty()){
        deleting=false;current["phase"]="error";current["error"]="尚未删除云端数据："+error;emit changed();return;
    }
    cancelled=std::make_shared<std::atomic_bool>(false);
    const auto token=cancelled;const auto dir=directory,root=available.root.toLocalFile(),writer=device;const auto identity=available.identity;
    deletion.setFuture(QtConcurrent::run([dir,root,writer,identity,token]{return deleteICloudData(dir,root,writer,identity,token);}));
}
void ICloudSync::authorizeAccess(){
    if(future.isRunning() || deleting)return;
    QString error;const auto bookmark=files->authorizeAccess(&error);
    if(bookmark.isEmpty()){if(error.isEmpty())requestEnabled(false);else{current["error"]=error;emit changed();}return;}
    QSaveFile file(directory+"/icloud-access.bookmark");
    if(!file.open(QIODevice::WriteOnly) || file.write(bookmark)!=bookmark.size() || !file.commit()){
        current["error"]=file.errorString();emit changed();return;
    }
    retry();
}
void ICloudSync::watchLocal(){
    if(!desired)return;if(!local.directories().contains(directory))local.addPath(directory);
    for(const auto& name:{"history.sqlite","history.sqlite-wal","wiki.sqlite","wiki.sqlite-wal"}){
        const auto path=directory+"/"+name;if(QFileInfo::exists(path) && !local.files().contains(path))local.addPath(path);
    }
}
void ICloudSync::run(){
    if(!desired || deleting)return;if(future.isRunning()){rerun=true;return;}
    QFile permission(directory+"/icloud-access.bookmark");QString accessError;
    if(permission.exists() && (!permission.open(QIODevice::ReadOnly) || permission.size()>1024*1024 || !files->restoreAccess(permission.readAll(),&accessError))){
        current["phase"]="error";current["error"]=accessError.isEmpty()?permission.errorString():accessError;current["canRetry"]=true;emit changed();return;
    }
    const auto available=files->probe();
    if(!available.available){current["phase"]="error";current["error"]=available.error;current["canRetry"]=true;emit changed();timer.start(backoff);backoff=qMin(60000,backoff*2);return;}
    QString error;if(device.isEmpty())device=files->deviceIdentity(&error);
    if(device.isEmpty()){current["phase"]="error";current["error"]=error;current["canRetry"]=true;emit changed();return;}
    if(!settings->values().value("icloudSync").toBool() && !settings->setValue("icloudSync",true)){
        desired=false;current["enabled"]=false;current["phase"]="error";current["error"]=settings->error();emit changed();return;
    }
    files->startWatching(available.root);watchLocal();cancelled=std::make_shared<std::atomic_bool>(false);
    current["phase"]="syncing";emit changed();const auto dir=directory,root=available.root.toLocalFile(),writer=device;const auto identity=available.identity;const auto token=cancelled;
    const bool favoritesOnly=settings->values().value("icloudScope").toString()=="favorites";const auto work=progress;
    future.setFuture(QtConcurrent::run([this,dir,root,writer,identity,token,favoritesOnly,work]{
        return exchangeICloud(dir,root,writer,identity,token,favoritesOnly,work,[this,token](int completed,int total){
            QMetaObject::invokeMethod(this,[this,token,completed,total]{
                if(cancelled!=token || token->load() || !desired || deleting)return;
                if(current.value("completed",-1).toInt()==completed && current.value("total",-1).toInt()==total)return;
                current["completed"]=completed;current["total"]=total;emit changed();
            },Qt::QueuedConnection);
        });
    }));
}
QVariantList ICloudSync::conflicts()const{
    if(conflictsLoaded || future.isRunning())return currentConflicts;
    currentConflicts.clear();
    for(bool isWiki:{false,true}){
        const auto path=directory+(isWiki?"/wiki.sqlite":"/history.sqlite");if(!QFileInfo::exists(path))continue;
        SyncJournal journal(path,isWiki,device);currentConflicts+=journal.conflicts();
    }
    conflictsLoaded=true;return currentConflicts;
}
QByteArray ICloudSync::conflictImage(const QString& id)const{
    for(const auto& item:conflicts()){const auto choice=item.toMap();if(choice["id"]!=id || choice["type"]!="clip")continue;
        const auto fields=choice["record"].toMap()["fields"].toMap(),content=fields["content"].toMap()["value"].toMap();
        SyncJournal journal(directory+"/history.sqlite",false,device);Clip clip;clip.kind=content["kind"].toString();
        if(clip.kind!="image")return {};clip.parts=decodeParts(journal.payload(content["hash"].toString()));
        const auto preview=clipboardPreview(clip,{480,240});QByteArray bytes;QBuffer buffer(&bytes);buffer.open(QIODevice::WriteOnly);preview.save(&buffer,"PNG");return bytes;
    }return {};
}
void ICloudSync::restoreConflict(const QString& type,const QString& id){
    if(future.isRunning() || deleting){current["error"]="请等待当前同步操作完成后恢复冲突";emit changed();return;}
    QString error;if(device.isEmpty())device=files->deviceIdentity(&error);
    if(device.isEmpty()){current["error"]=error;emit changed();return;}
    const bool isWiki=type=="wiki" || type=="revision";SyncJournal journal(directory+(isWiki?"/wiki.sqlite":"/history.sqlite"),isWiki,device);
    if(!journal.initialize() || !journal.restoreConflict(id)){current["error"]=journal.error();emit changed();return;}
    conflictsLoaded=false;currentConflicts.clear();if(isWiki)emit wikiChanged({});else emit historyChanged({},false);emit changed();if(desired)retry();
}
