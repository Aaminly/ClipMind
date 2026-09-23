#include "SyncJournal.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QJsonDocument>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QUuid>
#include <QRegularExpression>

using namespace ClipSync;
namespace {
QString json(const QJsonObject& o){return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));}
QJsonObject object(const QString& text){return QJsonDocument::fromJson(text.toUtf8()).object();}
QJsonValue value(const Record& r,const QString& key){return r.fields.value(key).value;}
bool deleted(const Record& r){return value(r,"deleted").toBool();}
QString hashOf(const Record& r){return value(r,"content").toObject()["hash"].toString();}
Clip clipOf(const Record& r,const QByteArray& bytes){
    const auto content=value(r,"content").toObject(),source=value(r,"source").toObject(),membership=value(r,"membership").toObject();
    Clip c;c.id=r.id;c.title=value(r,"title").toString();c.text=content["text"].toString();c.kind=content["kind"].toString();
    c.created=value(r,"created").toString().toLongLong();c.source=source["name"].toString();c.sourceId=source["id"].toString();
    c.boardId=membership["board"].toString();c.pinned=membership["pinned"].toBool();c.parts=decodeParts(bytes);return c;
}
}
SyncJournal::SyncJournal(const QString& path,bool w,const QString& d):connection(QUuid::createUuid().toString()),device(d),wiki(w){
    db=QSqlDatabase::addDatabase("QSQLITE",connection);db.setDatabaseName(path);
    if(!db.open())message=db.lastError().text();else {run("PRAGMA foreign_keys=ON");run("PRAGMA busy_timeout=3000");}
}
SyncJournal::~SyncJournal(){db.close();db={};QSqlDatabase::removeDatabase(connection);}
bool SyncJournal::run(const QString& sql,const QVariantList& args)const{
    QSqlQuery q(db);if(!q.prepare(sql)){message=q.lastError().text();return false;}
    for(const auto& arg:args)q.addBindValue(arg);
    if(!q.exec()){message=q.lastError().text();return false;}return true;
}
bool SyncJournal::mute(QSqlDatabase database,bool muted){
    if(!database.tables().contains("sync_control"))return true;
    QSqlQuery q(database);return q.exec(QString("UPDATE sync_control SET muted=%1").arg(muted?1:0));
}
bool SyncJournal::initialize(){
    message.clear();if(!db.isOpen() || !validId(device)){message="同步数据库或设备标识无效";return false;}
    if(!db.transaction()){message=db.lastError().text();return false;}
    const QStringList schema={
        "CREATE TABLE IF NOT EXISTS sync_control(id INTEGER PRIMARY KEY CHECK(id=1),device TEXT NOT NULL,clock INTEGER NOT NULL,seen TEXT NOT NULL,muted INTEGER NOT NULL)",
        "CREATE TABLE IF NOT EXISTS sync_changes(seq INTEGER PRIMARY KEY,type TEXT NOT NULL,id TEXT NOT NULL,fields TEXT NOT NULL,seen TEXT NOT NULL,device TEXT NOT NULL)",
        "CREATE TABLE IF NOT EXISTS sync_state(type TEXT NOT NULL,id TEXT NOT NULL,record TEXT NOT NULL,dirty INTEGER NOT NULL,PRIMARY KEY(type,id))",
        "CREATE TABLE IF NOT EXISTS sync_blobs(hash TEXT PRIMARY KEY,data BLOB NOT NULL)",
        "CREATE TABLE IF NOT EXISTS sync_conflicts(id TEXT PRIMARY KEY,type TEXT NOT NULL,record TEXT NOT NULL)",
        "CREATE TABLE IF NOT EXISTS sync_evicted(id TEXT PRIMARY KEY)",
        "CREATE TABLE IF NOT EXISTS sync_wiki_versions(page_id TEXT NOT NULL,version_id TEXT PRIMARY KEY,revision INTEGER NOT NULL)"};
    for(const auto& sql:schema)if(!run(sql)){db.rollback();return false;}
    QSqlQuery q(db);q.exec("SELECT device FROM sync_control");const bool existing=q.next();
    if(existing && q.value(0).toString()!=device){
        // Finish queued edits under their original stamps, then publish from this machine's namespace.
        if(!flushInside() || !run("UPDATE sync_control SET device=?,muted=0",{device}) || !run("UPDATE sync_state SET dirty=1")){db.rollback();return false;}
    }
    if(!existing && !run("INSERT INTO sync_control VALUES(1,?,0,'{}',0)",{device})){db.rollback();return false;}
    if(!installTriggers()){db.rollback();return false;}
    if(!existing){
        // Seed using the same SQL snapshot expressions as capture, within this transaction.
        auto seed=[&](const QString& table,const QString& trigger)->bool{
            QSqlQuery rows(db);if(!rows.exec("SELECT rowid FROM "+table)){message=rows.lastError().text();return false;}
            QList<qint64> ids;while(rows.next())ids<<rows.value(0).toLongLong();
            for(auto id:ids)if(!run(trigger,{id}))return false;return true;
        };
        if(wiki){
            if(!seed("wiki_revisions","UPDATE wiki_revisions SET body=body WHERE rowid=?")){db.rollback();return false;}
        }else{
            if(!seed("boards","UPDATE boards SET name=name WHERE rowid=?") || !seed("payloads","UPDATE payloads SET data=data WHERE rowid=?")){db.rollback();return false;}
        }
    }
    if(!db.commit()){message=db.lastError().text();db.rollback();return false;}return flush();
}
bool SyncJournal::installTriggers(){
    auto event=[&](const QString& type,const QString& id,const QString& fields){return
        "UPDATE sync_control SET clock=clock+1; INSERT INTO sync_changes SELECT clock,'"+type+"',"+id+","+fields+",seen,device FROM sync_control;";};
    auto trigger=[&](const QString& name,const QString& timing,const QString& body){return run("CREATE TRIGGER IF NOT EXISTS sync_"+name+" "+timing+" WHEN (SELECT muted FROM sync_control)=0 BEGIN "+body+" END");};
    if(wiki){
        const QString page="json_object('title',NEW.title,'body',NEW.body,'sources',json(NEW.sources),'updated',NEW.updated)";
        const auto body=event("wiki","NEW.page_id","json_object('content',"+page+",'deleted',json('false'))")+
            event("revision","(SELECT device||'-'||(clock+1) FROM sync_control)","json_object('content',"+page+",'page',NEW.page_id,'deleted',json('false'))");
        return trigger("wiki_insert","AFTER INSERT ON wiki_revisions",body) && trigger("wiki_seed","AFTER UPDATE OF body ON wiki_revisions",body) &&
            trigger("wiki_delete","BEFORE DELETE ON wiki_pages",event("wiki","OLD.id","json_object('deleted',json('true'))"));
    }
    const QString content="json_object('text',c.text,'kind',c.kind,'hash',lower(hex(c.hash)))";
    const QString full="(SELECT json_object('title',c.title,'content',"+content+",'created',cast(c.created as text),'source',json_object('name',c.source,'id',c.source_id),'membership',json_object('board',c.board_id,'pinned',json(CASE WHEN c.pinned THEN 'true' ELSE 'false' END)),'deleted',json(CASE WHEN c.deleted THEN 'true' ELSE 'false' END)) FROM clips c WHERE c.id=NEW.id)";
    const QString blob="INSERT OR IGNORE INTO sync_blobs SELECT lower(hex(hash)),NEW.data FROM clips WHERE id=NEW.id;";
    if(!trigger("payload_insert","AFTER INSERT ON payloads",blob+event("clip","NEW.id",full)) || !trigger("payload_update","AFTER UPDATE OF data ON payloads",blob+event("clip","NEW.id",full)))return false;
    const QList<QPair<QString,QString>> fields={
        {"title","json_object('title',NEW.title)"},
        {"text,kind,hash","json_object('content',json_object('text',NEW.text,'kind',NEW.kind,'hash',lower(hex(NEW.hash))))"},
        {"pinned,board_id","json_object('membership',json_object('board',NEW.board_id,'pinned',json(CASE WHEN NEW.pinned THEN 'true' ELSE 'false' END)))"},
        {"deleted","json_object('deleted',json(CASE WHEN NEW.deleted THEN 'true' ELSE 'false' END))"}};
    int n=0;for(const auto& field:fields)if(!trigger("clip_update_"+QString::number(n++),"AFTER UPDATE OF "+field.first+" ON clips",event("clip","NEW.id",field.second)))return false;
    if(!trigger("clip_delete","BEFORE DELETE ON clips",event("clip","OLD.id","json_object('deleted',json('true'))")))return false;
    const auto board="json_object('title',NEW.name,'color',NEW.color,'position',NEW.position,'deleted',json('false'))";
    return trigger("board_insert","AFTER INSERT ON boards",event("board","NEW.id",board)) &&
        trigger("board_update","AFTER UPDATE ON boards",event("board","NEW.id",board)) &&
        trigger("board_delete","BEFORE DELETE ON boards",event("board","OLD.id","json_object('deleted',json('true'))"));
}
Record SyncJournal::state(const QString& type,const QString& id)const{
    QSqlQuery q(db);q.prepare("SELECT record FROM sync_state WHERE type=? AND id=?");q.addBindValue(type);q.addBindValue(id);
    if(!q.exec()){message=q.lastError().text();return {};}
    if(!q.next())return {};auto r=decode(object(q.value(0).toString()),&message);return r.value_or(Record{});
}
bool SyncJournal::save(const Record& record,bool dirty){
    return run("INSERT INTO sync_state VALUES(?,?,?,?) ON CONFLICT(type,id) DO UPDATE SET record=excluded.record,dirty=max(sync_state.dirty,excluded.dirty)",{record.type,record.id,json(encode(record)),dirty});
}
bool SyncJournal::flushInside(){
    QSqlQuery q(db);if(!q.exec("SELECT seq,type,id,fields,seen,device FROM sync_changes ORDER BY seq")){message=q.lastError().text();return false;}
    struct Change{quint64 seq;QString type,id;QJsonObject fields;Clock seen;QString device;};QVector<Change> changes;
    while(q.next())changes.append({q.value(0).toULongLong(),q.value(1).toString(),q.value(2).toString(),object(q.value(3).toString()),decodeClock(object(q.value(4).toString())),q.value(5).toString()});
    if(changes.isEmpty())return true;
    for(const auto& c:changes){
        auto r=state(c.type,c.id);if(r.id.isEmpty())r={c.type,c.id,{}};
        for(auto it=c.fields.begin();it!=c.fields.end();++it){
            if(r.fields.contains(it.key()) && r.fields[it.key()].value==it.value())continue;
            auto seen=c.seen;const auto known=clock(r);for(auto s=known.begin();s!=known.end();++s)seen[s.key()]=qMax(seen.value(s.key()),s.value());
            r.fields[it.key()]={it.value(),{c.seq,c.device,seen}};
        }
        if(!save(r,true))return false;
    }
    return run("DELETE FROM sync_changes");
}
bool SyncJournal::flush(){
    message.clear();if(!db.transaction()){message=db.lastError().text();return false;}
    if(!flushInside()){db.rollback();return false;}if(!db.commit()){message=db.lastError().text();db.rollback();return false;}return true;
}
bool SyncJournal::queueAll(){return flush() && run("UPDATE sync_state SET dirty=1");}
QByteArray SyncJournal::payload(const QString& hash)const{
    QSqlQuery q(db);q.prepare("SELECT data FROM sync_blobs WHERE hash=?");q.addBindValue(hash);
    if(!q.exec()){message=q.lastError().text();return {};}return q.next()?q.value(0).toByteArray():QByteArray{};
}
QVector<Record> SyncJournal::records(bool pendingOnly)const{
    message.clear();QVector<Record> result;QSqlQuery q(db);
    if(!q.exec("SELECT record FROM sync_state"+QString(pendingOnly?" WHERE dirty=1":"")+" ORDER BY CASE type WHEN 'board' THEN 0 WHEN 'revision' THEN 1 ELSE 2 END,id")){message=q.lastError().text();return {};}
    while(q.next()){
        auto r=decode(object(q.value(0).toString()),&message);if(!r)return {};
        if(r->type=="clip"){
            const auto c=clipOf(*r,payload(hashOf(*r)));
            if(c.kind=="file" || c.kind=="data" || (!c.parts.isEmpty() && !eligible(c)))continue;
            if(!deleted(*r) && c.parts.isEmpty()){message="同步图片或文本载荷缺失";return {};}
        }
        result.append(*r);
    }return result;
}
bool SyncJournal::validate(const Record& r)const{
    auto fail=[&](const QString& error){message=error;return false;};
    if(!decode(encode(r),&message))return false;
    if((wiki && r.type!="wiki" && r.type!="revision") || (!wiki && r.type!="clip" && r.type!="board"))return fail("同步数据库类型不匹配");
    if(r.type=="clip" && r.fields.contains("content")){
        const auto content=value(r,"content").toObject();
        if(!QStringList{"text","link","color","image"}.contains(content["kind"].toString()) || !content["text"].isString() || content["text"].toString().toUtf8().size()>64*1024*1024)return fail("剪贴板同步内容无效或包含本机文件");
    }
    if(deleted(r))return r.type!="revision" || fail("不支持独立删除 Wiki 历史版本");
    if(r.type=="clip"){
        const auto c=clipOf(r,payload(hashOf(r)));static const QRegularExpression hash("^[a-f0-9]{64}$");
        if(!hash.match(hashOf(r)).hasMatch() || !eligible(c) || c.title.size()>4096 || c.source.size()>4096 || c.sourceId.size()>4096 || c.parts.isEmpty() || (!c.boardId.isEmpty() && !validId(c.boardId)))return fail("剪贴板同步内容无效或包含本机文件");
    }else if(r.type=="board"){
        static const QRegularExpression color("^#[a-fA-F0-9]{6}$");
        if(value(r,"title").toString().trimmed().isEmpty() || value(r,"title").toString().size()>80 || !color.match(value(r,"color").toString()).hasMatch() || !value(r,"position").isDouble())return fail("收藏夹同步内容无效");
    }else{
        const auto c=value(r,"content").toObject();
        if(c["title"].toString().trimmed().isEmpty() || c["title"].toString().size()>512 || !c["body"].isString() || c["body"].toString().toUtf8().size()>1048576 || !c["sources"].isArray() || c["sources"].toArray().size()>20 || (r.type=="revision" && !validId(value(r,"page").toString())))return fail("Wiki 同步内容无效");
        qsizetype bytes=0;QSet<QString> keys;
        for(const auto& item:c["sources"].toArray()){
            const auto s=item.toObject();const auto text=s["text"].toString();bytes+=text.toUtf8().size();
            const auto hash=QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(),QCryptographicHash::Sha256).toHex());
            const auto key=s["id"].toString()+":"+hash;
            if(!validId(s["id"].toString()) || text.isEmpty() || bytes>65536 || s["title"].toString().size()>512 || s["hash"]!=hash || keys.contains(key))return fail("Wiki 来源快照无效");keys.insert(key);
        }
    }return true;
}
bool SyncJournal::project(const Record& r){
    if(r.type=="clip"){
        if(deleted(r))return run("UPDATE clips SET deleted=1 WHERE id=?",{r.id}) && run("DELETE FROM stack WHERE clip_id=?",{r.id});
        QSqlQuery evicted(db);evicted.prepare("SELECT 1 FROM sync_evicted WHERE id=?");evicted.addBindValue(r.id);if(!evicted.exec()){message=evicted.lastError().text();return false;}if(evicted.next())return true;
        auto c=clipOf(r,payload(hashOf(r)));
        if(!c.boardId.isEmpty() && deleted(state("board",c.boardId))){c.boardId.clear();c.pinned=false;}
        const auto sql="INSERT INTO clips(id,title,text,source,source_id,kind,created,pinned,hash,board_id,deleted) VALUES(?,?,?,?,?,?,?,?,?,?,0) ON CONFLICT(id) DO UPDATE SET title=excluded.title,text=excluded.text,source=excluded.source,source_id=excluded.source_id,kind=excluded.kind,pinned=excluded.pinned,hash=excluded.hash,board_id=excluded.board_id,deleted=0";
        return run(sql,{c.id,c.title,c.text,c.source,c.sourceId,c.kind,c.created,c.pinned,QByteArray::fromHex(hashOf(r).toLatin1()),c.boardId.isNull()?QString(""):c.boardId}) &&
            run("INSERT INTO payloads VALUES(?,?) ON CONFLICT(id) DO UPDATE SET data=excluded.data",{c.id,payload(hashOf(r))});
    }
    if(r.type=="board"){
        if(deleted(r))return run("UPDATE clips SET board_id='',pinned=0 WHERE board_id=?",{r.id}) && run("DELETE FROM boards WHERE id=?",{r.id});
        return run("INSERT INTO boards VALUES(?,?,?,?) ON CONFLICT(id) DO UPDATE SET name=excluded.name,color=excluded.color,position=excluded.position",{r.id,value(r,"title").toString(),value(r,"color").toString(),value(r,"position").toInt()});
    }
    const auto pageId=r.type=="wiki"?r.id:value(r,"page").toString();
    if(r.type=="wiki" && deleted(r))return run("DELETE FROM wiki_pages WHERE id=?",{pageId}) && run("DELETE FROM sync_wiki_versions WHERE page_id=?",{pageId});
    if(r.type=="revision" && deleted(state("wiki",pageId)))return true;
    const auto c=value(r,"content").toObject();
    const auto stamp=r.fields.value("content").stamp;
    const QString version=r.type=="revision"?r.id:stamp.device+"-"+QString::number(stamp.sequence)+"-current";
    QSqlQuery q(db);q.prepare("SELECT revision FROM sync_wiki_versions WHERE version_id=?");q.addBindValue(version);if(!q.exec()){message=q.lastError().text();return false;}
    int revision=q.next()?q.value(0).toInt():0;
    if(!revision){
        QSqlQuery next(db);next.prepare("SELECT coalesce(max(revision),0)+1 FROM wiki_revisions WHERE page_id=?");next.addBindValue(pageId);if(!next.exec() || !next.next()){message=next.lastError().text();return false;}revision=next.value(0).toInt();
        if(!run("INSERT OR IGNORE INTO wiki_pages VALUES(?,?,?,?,?)",{pageId,c["title"].toString(),c["body"].toString(),c["updated"].toString(),revision}) ||
           !run("INSERT INTO wiki_revisions VALUES(?,?,?,?,?,?)",{pageId,revision,c["title"].toString(),c["body"].toString(),c["updated"].toString(),QString::fromUtf8(QJsonDocument(c["sources"].toArray()).toJson(QJsonDocument::Compact))}) ||
           !run("INSERT INTO sync_wiki_versions VALUES(?,?,?)",{pageId,version,revision}))return false;
    }
    if(r.type=="revision")return true;
    // Reuse a matching imported historical version instead of inventing a third revision.
    QSqlQuery matching(db);matching.prepare("SELECT revision FROM wiki_revisions WHERE page_id=? AND title=? AND body=? AND sources=? ORDER BY revision LIMIT 1");
    matching.addBindValue(pageId);matching.addBindValue(c["title"].toString());matching.addBindValue(c["body"].toString());matching.addBindValue(QString::fromUtf8(QJsonDocument(c["sources"].toArray()).toJson(QJsonDocument::Compact)));
    if(!matching.exec()){message=matching.lastError().text();return false;}if(matching.next()){
        const auto matched=matching.value(0).toInt();if(matched!=revision){if(!run("DELETE FROM wiki_revisions WHERE page_id=? AND revision=?",{pageId,revision}) || !run("UPDATE sync_wiki_versions SET revision=? WHERE version_id=?",{matched,version}))return false;revision=matched;}
    }
    if(!run("UPDATE wiki_pages SET title=?,body=?,updated=?,revision=? WHERE id=?",{c["title"].toString(),c["body"].toString(),c["updated"].toString(),revision,pageId}) || !run("DELETE FROM wiki_page_sources WHERE page_id=?",{pageId}))return false;
    for(const auto& item:c["sources"].toArray()){
        const auto s=item.toObject();if(!run("INSERT OR IGNORE INTO wiki_sources VALUES(?,?,?,?)",{s["id"].toString(),s["hash"].toString(),s["title"].toString(),s["text"].toString()}) ||
            !run("INSERT INTO wiki_page_sources VALUES(?,?,?)",{pageId,s["id"].toString(),s["hash"].toString()}))return false;
    }return true;
}
bool SyncJournal::accept(const Record& incoming,const QMap<QString,QByteArray>& payloads){
    message.clear();if(!db.transaction()){message=db.lastError().text();return false;}
    auto fail=[&]{db.rollback();return false;};
    if(!flushInside() || !mute(db,true))return fail();
    for(auto it=payloads.begin();it!=payloads.end();++it){
        if(it.key().isEmpty() && it.value().isEmpty())continue;
        if(it.value().size()>64*1024*1024 || QString::fromLatin1(QCryptographicHash::hash(it.value(),QCryptographicHash::Sha256).toHex())!=it.key()){message="同步附件摘要或大小无效";return fail();}
        if(!run("INSERT OR IGNORE INTO sync_blobs VALUES(?,?)",{it.key(),it.value()}))return fail();
    }
    if(!validate(incoming))return fail();
    const auto local=state(incoming.type,incoming.id);auto merged=merge(local,incoming);
    if(!merged.error.isEmpty()){message=merged.error;return fail();}
    if(!validate(merged.record))return fail();
    for(const auto& conflict:merged.conflicts)if(!run("INSERT OR IGNORE INTO sync_conflicts VALUES(?,?,?)",{conflict.id,conflict.type,json(encode(conflict))}))return fail();
    // Preserve concurrent edits regardless of which side supplied the tombstone.
    if(deleted(merged.record))for(const auto& edited:{local,incoming}){
        if(edited.id.isEmpty() || deleted(edited) || !edited.fields.contains("content"))continue;
        const auto ds=merged.record.fields.value("deleted").stamp,cs=edited.fields.value("content").stamp;
        if(ds.seen.value(cs.device)<cs.sequence && ds.device!=cs.device){
            auto conflict=edited;const auto key=edited.type+"/"+edited.id+"/"+cs.device+"/"+QString::number(cs.sequence);
            conflict.id="conflict-"+QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(),QCryptographicHash::Sha256).toHex());
            if(!run("INSERT OR IGNORE INTO sync_conflicts VALUES(?,?,?)",{conflict.id,conflict.type,json(encode(conflict))}))return fail();
        }
    }
    if(!local.id.isEmpty() && incoming.type=="clip" &&
       (value(local,"content")!=value(merged.record,"content") ||
        (!deleted(merged.record) && deleted(local)) || value(merged.record,"membership").toObject()["pinned"].toBool()))
        if(!run("DELETE FROM sync_evicted WHERE id=?",{incoming.id}))return fail();
    if(!save(merged.record,false) || !project(merged.record))return fail();
    if(wiki && !run("DELETE FROM wiki_sources WHERE NOT EXISTS (SELECT 1 FROM wiki_page_sources p WHERE p.id=wiki_sources.id AND p.hash=wiki_sources.hash)"))return fail();
    QSqlQuery q(db);if(!q.exec("SELECT seen,clock FROM sync_control") || !q.next()){message=q.lastError().text();return fail();}
    auto seen=decodeClock(object(q.value(0).toString()));auto counter=q.value(1).toULongLong();const auto remote=clock(incoming);
    for(auto it=remote.begin();it!=remote.end();++it){seen[it.key()]=qMax(seen.value(it.key()),it.value());counter=qMax(counter,it.value());}
    if(!run("UPDATE sync_control SET seen=?,clock=?,muted=0",{json(encodeClock(seen)),QVariant::fromValue(counter)}))return fail();
    if(!db.commit()){message=db.lastError().text();return fail();}return true;
}
bool SyncJournal::acknowledge(const Record& record){return run("UPDATE sync_state SET dirty=0 WHERE dirty=1 AND type=? AND id=? AND record=?",{record.type,record.id,json(encode(record))});}
QVariantList SyncJournal::conflicts()const{
    if(!db.tables().contains("sync_conflicts"))return {};
    QVariantList result;QSqlQuery q(db);if(!q.exec("SELECT id,type,record FROM sync_conflicts")){message=q.lastError().text();return {};}
    while(q.next())result.append(QVariantMap{{"id",q.value(0)},{"type",q.value(1)},{"record",object(q.value(2).toString()).toVariantMap()}});return result;
}
bool SyncJournal::restoreConflict(const QString& id){
    message.clear();if(!db.transaction()){message=db.lastError().text();return false;}auto fail=[&]{db.rollback();return false;};
    QSqlQuery q(db);q.prepare("SELECT record FROM sync_conflicts WHERE id=?");q.addBindValue(id);if(!q.exec() || !q.next()){message="冲突版本不存在";return fail();}
    auto record=decode(object(q.value(0).toString()),&message);if(!record)return fail();
    if(!run("UPDATE sync_control SET clock=clock+1"))return fail();
    QSqlQuery c(db);if(!c.exec("SELECT clock,seen FROM sync_control") || !c.next())return fail();
    Stamp stamp{c.value(0).toULongLong(),device,decodeClock(object(c.value(1).toString()))};
    record->id=QUuid::createUuid().toString(QUuid::WithoutBraces);record->fields["deleted"]={false,stamp};
    for(auto& field:record->fields)field.stamp=stamp;
    if(record->type=="clip"){
        record->fields["title"]={value(*record,"title").toString().left(4080)+"（冲突副本）",stamp};
        record->fields["created"]={QString::number(QDateTime::currentMSecsSinceEpoch()),stamp};
    }else if(record->type=="wiki"){
        auto content=value(*record,"content").toObject();content["title"]=content["title"].toString().left(500)+"（冲突副本）";
        content["updated"]=QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);record->fields["content"]={content,stamp};
    }
    if(!validate(*record) || !mute(db,true) || !save(*record,true) || !project(*record) || !run("DELETE FROM sync_conflicts WHERE id=?",{id}) || !mute(db,false))return fail();
    if(!db.commit()){message=db.lastError().text();return fail();}return true;
}
