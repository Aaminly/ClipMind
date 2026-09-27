#include "HistoryStore.h"
#include "ClipboardFormats.h"
#include "SyncJournal.h"
#include <QBuffer>
#include <QTransform>
#include <QSqlQuery>
#include <QSqlError>
#include <QUuid>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QDateTime>

HistoryStore::HistoryStore(const QString& path,bool readOnly) {
    connection = QUuid::createUuid().toString();
    db = QSqlDatabase::addDatabase("QSQLITE", connection); db.setDatabaseName(path);
    if(readOnly) db.setConnectOptions("QSQLITE_OPEN_READONLY");
    if (!db.open()) { lastError = db.lastError().text(); return; }
    if(readOnly) return;
    QSqlQuery q(db);
    const QStringList schema = {
        "PRAGMA foreign_keys=ON", "PRAGMA journal_mode=WAL", "PRAGMA busy_timeout=3000",
        "CREATE TABLE IF NOT EXISTS clips(id TEXT PRIMARY KEY, title TEXT NOT NULL, text TEXT NOT NULL, source TEXT NOT NULL, source_id TEXT NOT NULL, kind TEXT NOT NULL, created INTEGER NOT NULL, pinned INTEGER NOT NULL DEFAULT 0, hash BLOB NOT NULL)",
        "CREATE TABLE IF NOT EXISTS payloads(id TEXT PRIMARY KEY REFERENCES clips(id) ON DELETE CASCADE, data BLOB NOT NULL)",
        "CREATE INDEX IF NOT EXISTS clips_time_stable ON clips(created)",
        "CREATE INDEX IF NOT EXISTS clips_pin_time_stable ON clips(pinned,created)"};
    for (const auto& sql : schema) if (!q.exec(sql)) { lastError = q.lastError().text(); db.close(); return; }
    if (!db.transaction()) { lastError=db.lastError().text(); db.close(); return; }
    q.exec("PRAGMA table_info(clips)"); QStringList columns;
    while(q.next()) columns << q.value(1).toString();
    QStringList migration;
    if(!columns.contains("board_id")) migration << "ALTER TABLE clips ADD COLUMN board_id TEXT NOT NULL DEFAULT ''";
    if(!columns.contains("deleted")) migration << "ALTER TABLE clips ADD COLUMN deleted INTEGER NOT NULL DEFAULT 0";
    migration << "DROP INDEX IF EXISTS clips_time" << "DROP INDEX IF EXISTS clips_pin_time"
              << "CREATE TABLE IF NOT EXISTS clipboard_context(id INTEGER PRIMARY KEY CHECK(id=1),clip_id TEXT NOT NULL)"
              << "CREATE INDEX IF NOT EXISTS clips_hash_time ON clips(hash,deleted,created)"
              << "CREATE TABLE IF NOT EXISTS boards(id TEXT PRIMARY KEY,name TEXT NOT NULL,color TEXT NOT NULL,position INTEGER NOT NULL)"
              << "CREATE TABLE IF NOT EXISTS stack(clip_id TEXT PRIMARY KEY REFERENCES clips(id) ON DELETE CASCADE,position INTEGER NOT NULL)"
              << "CREATE TABLE IF NOT EXISTS stack_state(id INTEGER PRIMARY KEY CHECK(id=1),enabled INTEGER NOT NULL)"
              << "INSERT OR IGNORE INTO stack_state VALUES(1,0)";
    for(const auto& sql:migration) if(!q.exec(sql)) { lastError=q.lastError().text(); db.rollback(); db.close(); return; }
    if(!db.commit()) { lastError=db.lastError().text(); db.rollback(); db.close(); }

}
HistoryStore::~HistoryStore() { db.close(); db = {}; QSqlDatabase::removeDatabase(connection); }
bool HistoryStore::isOpen() const { return db.isOpen(); }
QString HistoryStore::error() const { return lastError; }
QString HistoryStore::save(Clip c,bool enqueue) {
    lastError.clear();
    if (!db.isOpen() || c.parts.isEmpty()) { lastError = "History is unavailable or clipboard data is empty"; return {}; }
    const auto data = encodeParts(c.parts);
    if (data.size() > 64 * 1024 * 1024 || decodeParts(data).isEmpty()) { lastError = "Clipboard item exceeds 64 MiB or has invalid representations"; return {}; }
    QSqlQuery q(db); const auto hash = fingerprint(c);
    if (!db.transaction()) { lastError = db.lastError().text(); return {}; }
    auto fail = [&]() -> QString { lastError = q.lastError().text(); db.rollback(); return {}; };
    auto addQueue=[&](const QString& id) {
        if(!enqueue) return true;
        q.prepare("INSERT OR IGNORE INTO stack VALUES(?,(SELECT coalesce(max(position),0)+1 FROM stack))"); q.addBindValue(id); return q.exec();
    };
    auto rememberCapture=[&](const QString& id) {
        q.prepare("INSERT OR REPLACE INTO clipboard_context VALUES(1,?)");q.addBindValue(id);return q.exec();
    };
    q.prepare("SELECT id FROM clips WHERE deleted=0 AND hash=? ORDER BY created DESC,rowid DESC LIMIT 1");
    q.addBindValue(hash);
    if (!q.exec()) return fail();
    if (q.next()) {
        const auto id = q.value(0).toString(); q.finish();
        if (!moveToFront(id)) { db.rollback(); return {}; }
        if(!addQueue(id) || !rememberCapture(id)) return fail();
        if (!db.commit()) { lastError = db.lastError().text(); db.rollback(); return {}; } return id;
    }
    q.finish(); c.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    q.prepare("INSERT INTO clips(id,title,text,source,source_id,kind,created,pinned,hash) VALUES(?,?,?,?,?,?,max(?,coalesce((SELECT max(created)+1 FROM clips WHERE deleted=0),0)),?,?)");
    for (const auto& s : {c.id,c.title,c.text,c.source,c.sourceId,c.kind}) q.addBindValue(s.isNull() ? QString("") : s);
    q.addBindValue(c.created); q.addBindValue(c.pinned); q.addBindValue(hash);
    if (!q.exec()) return fail();
    q.prepare("INSERT INTO payloads VALUES(?,?)"); q.addBindValue(c.id); q.addBindValue(data);
    if (!q.exec()) return fail();
    if(!addQueue(c.id) || !rememberCapture(c.id)) return fail();
    if (!db.commit()) { lastError = db.lastError().text(); db.rollback(); return {}; } return c.id;
}
static Clip readClip(const QSqlQuery& q) {
    Clip c; c.id=q.value(0).toString(); c.title=q.value(1).toString(); c.text=q.value(2).toString();
    c.source=q.value(3).toString(); c.sourceId=q.value(4).toString(); c.kind=q.value(5).toString();
    c.created=q.value(6).toLongLong(); c.pinned=q.value(7).toBool(); c.boardId=q.value(8).toString(); return c;
}
Clip HistoryStore::get(const QString& id) const {
    lastError.clear(); QSqlQuery q(db);
    q.prepare("SELECT c.id,title,text,source,source_id,kind,created,pinned,board_id,data FROM clips c JOIN payloads p ON c.id=p.id WHERE c.id=? AND deleted=0"); q.addBindValue(id);
    if (!q.exec()) { lastError=q.lastError().text(); return {}; }
    if (!q.next()) return {};
    auto c=readClip(q);const auto payload=q.value(9).toByteArray();c.parts=decodeParts(payload);
    c.sizeBytes=(c.kind=="image" || c.kind=="data")?payload.size():c.text.toUtf8().size();
    if (c.parts.isEmpty()) { lastError="Clipboard payload is corrupt"; return {}; } return c;
}
QVector<Clip> HistoryStore::search(const QString& query, bool pinnedOnly, int offset, int limit, const QString& boardId, const QString& kind) const {
    lastError.clear(); QVector<Clip> rows; QSqlQuery q(db);
    // ponytail: literal substring scan supports short Chinese; add trigram index when measured data exceeds budget.
    const QString matching="deleted=0 AND (:pins=0 OR pinned=1) AND (:board='' OR board_id=:board) AND (:kind='' OR kind=:kind) AND (:query='' OR instr(lower(text || ' ' || title || ' ' || source),lower(:query))>0)";
    // Collapse legacy/imported duplicates within the current filter, retaining their stored IDs and references.
    q.prepare("SELECT id,title,substr(text,1,1200),source,source_id,kind,created,pinned,board_id,"
              "CASE WHEN kind IN ('image','data') THEN (SELECT length(data) FROM payloads WHERE id=c.id) ELSE length(CAST(text AS BLOB)) END FROM clips c WHERE "+matching+
              " AND id=(SELECT id FROM clips WHERE hash=c.hash AND "+matching+" ORDER BY created DESC,rowid DESC LIMIT 1) ORDER BY created DESC,rowid DESC LIMIT :limit OFFSET :offset");
    q.bindValue(":pins",pinnedOnly);
    q.bindValue(":board",boardId.isNull()?QString(""):boardId);
    q.bindValue(":kind",kind.isNull()?QString(""):kind);
    q.bindValue(":query",query.isNull()?QString(""):query);
    q.bindValue(":limit",qBound(1,limit,500)); q.bindValue(":offset",qMax(0,offset));
    if (!q.exec()) { lastError=q.lastError().text(); return {}; }
    while (q.next()) {auto c=readClip(q);c.sizeBytes=q.value(9).toLongLong();rows.append(c);} return rows;
}
bool HistoryStore::setPinned(const QString& id, bool pinned) {
    lastError.clear(); QSqlQuery q(db); q.prepare("UPDATE clips SET pinned=?,board_id=CASE WHEN ?=0 THEN '' ELSE board_id END WHERE id=? AND deleted=0"); q.addBindValue(pinned); q.addBindValue(pinned); q.addBindValue(id);
    if (!q.exec()) { lastError=q.lastError().text(); return false; } return q.numRowsAffected()==1;
}
bool HistoryStore::remove(const QString& id) {
    return setDeleted({id},true);
}
int HistoryStore::expireBefore(qint64 timestamp) {
    lastError.clear();if(!db.transaction()){lastError=db.lastError().text();return -1;}
    QSqlQuery q(db);
    if(db.tables().contains("sync_evicted")) {
        q.prepare("INSERT OR IGNORE INTO sync_evicted SELECT id FROM clips WHERE pinned=0 AND created<?");q.addBindValue(timestamp);
        if(!q.exec()){lastError=q.lastError().text();db.rollback();return -1;}
    }
    if(!SyncJournal::mute(db,true)){lastError="无法暂停本机过期记录的同步";db.rollback();return -1;}
    q.prepare("DELETE FROM clips WHERE pinned=0 AND created<?");q.addBindValue(timestamp);
    if(!q.exec()){lastError=q.lastError().text();db.rollback();return -1;}
    const int count=q.numRowsAffected();
    if(!SyncJournal::mute(db,false) || !db.commit()){lastError=db.lastError().text();db.rollback();return -1;}return count;
}
int HistoryStore::clearUnpinned() {
    lastError.clear();QSqlQuery q(db);
    if(!q.exec("DELETE FROM clips WHERE pinned=0")){lastError=q.lastError().text();return -1;}
    return q.numRowsAffected();
}
int HistoryStore::count() const {
    QSqlQuery q(db); if (!q.exec("SELECT count(DISTINCT hash) FROM clips WHERE deleted=0")) { lastError=q.lastError().text(); return -1; }
    return q.next()?q.value(0).toInt():0;
}


static bool validBoard(const QString& name,const QString& color) {
    return !name.trimmed().isEmpty() && name.size()<=80 && QRegularExpression("^#[0-9a-fA-F]{6}$").match(color).hasMatch();
}
QVariantList HistoryStore::boards() const {
    lastError.clear(); QSqlQuery q(db); QVariantList result;
    if(!q.exec("SELECT id,name,color FROM boards ORDER BY position,rowid")) { lastError=q.lastError().text(); return {}; }
    while(q.next()) result << QVariantMap{{"id",q.value(0)},{"name",q.value(1)},{"color",q.value(2)}};
    return result;
}
QString HistoryStore::createBoard(const QString& name,const QString& color) {
    lastError.clear(); if(!validBoard(name,color)) { lastError="Invalid board name or color"; return {}; }
    auto id=QUuid::createUuid().toString(QUuid::WithoutBraces); QSqlQuery q(db);
    q.prepare("INSERT INTO boards VALUES(?,?,?,(SELECT coalesce(max(position),0)+1 FROM boards))");
    q.addBindValue(id); q.addBindValue(name.trimmed()); q.addBindValue(color);
    if(!q.exec()) { lastError=q.lastError().text(); return {}; } return id;
}
bool HistoryStore::renameBoard(const QString& id,const QString& name,const QString& color) {
    lastError.clear(); if(!validBoard(name,color)) { lastError="Invalid board name or color"; return false; }
    QSqlQuery q(db); q.prepare("UPDATE boards SET name=?,color=? WHERE id=?");
    q.addBindValue(name.trimmed()); q.addBindValue(color); q.addBindValue(id);
    if(!q.exec()) { lastError=q.lastError().text(); return false; } return q.numRowsAffected()==1;
}
bool HistoryStore::deleteBoard(const QString& id) {
    lastError.clear(); if(!db.transaction()) { lastError=db.lastError().text(); return false; }
    QSqlQuery q(db); q.prepare("DELETE FROM boards WHERE id=?"); q.addBindValue(id);
    bool ok=q.exec() && q.numRowsAffected()==1;
    if(ok) { q.prepare("UPDATE clips SET board_id='',pinned=0 WHERE board_id=?"); q.addBindValue(id); ok=q.exec(); }
    if(!ok) { lastError=q.lastError().text(); db.rollback(); return false; }
    if(!db.commit()) { lastError=db.lastError().text(); db.rollback(); return false; } return true;
}
bool HistoryStore::moveItemsToBoard(const QStringList& ids,const QString& board) {
    lastError.clear(); if(ids.isEmpty()) {lastError="没有选中的记录"; return false;}
    if(!db.transaction()) {lastError=db.lastError().text(); return false;}
    for(const auto& id:ids) if(!moveToBoard(id,board)) {
        if(lastError.isEmpty()) lastError="记录或收藏夹不存在";
        db.rollback(); return false;
    }
    if(!db.commit()) {lastError=db.lastError().text(); db.rollback(); return false;}
    return true;
}
bool HistoryStore::moveToBoard(const QString& id,const QString& board) {
    lastError.clear(); QSqlQuery q(db);
    q.prepare("UPDATE clips SET board_id=?,pinned=? WHERE id=? AND deleted=0 AND (?='' OR EXISTS(SELECT 1 FROM boards WHERE id=?))");
    q.addBindValue(board.isNull()?QString(""):board); q.addBindValue(!board.isEmpty()); q.addBindValue(id);
    q.addBindValue(board.isNull()?QString(""):board); q.addBindValue(board.isNull()?QString(""):board);
    if(!q.exec()) { lastError=q.lastError().text(); return false; } return q.numRowsAffected()==1;
}
bool HistoryStore::restore(const QString& id) {
    return setDeleted({id},false);
}
bool HistoryStore::renameItem(const QString& id,const QString& title) {
    lastError.clear(); const auto name=title.trimmed();
    if(name.isEmpty() || name.size()>200) {lastError="名称应为 1–200 个字符"; return false;}
    QSqlQuery query(db); query.prepare("UPDATE clips SET title=? WHERE id=? AND deleted=0");
    query.addBindValue(name); query.addBindValue(id);
    if(!query.exec()) {lastError=query.lastError().text(); return false;}
    if(query.numRowsAffected()!=1) {lastError="记录不存在"; return false;}
    return true;
}
bool HistoryStore::updateText(const QString& id,const QString& text,const QString& html) {
    auto c=get(id); if(c.id.isEmpty() || text.isEmpty() || text.toUtf8().size()+html.toUtf8().size()>64*1024*1024) { lastError="Text is empty, too large, or item is missing"; return false; }
    c.text=text; c.title=text.simplified().left(80); c.kind=classifyText(text); c.parts={{{"text/plain",text.toUtf8()}}};
    if(!html.isEmpty()) c.parts[0]["text/html"]=html.toUtf8();
    if(!db.transaction()) { lastError=db.lastError().text(); return false; }
    QSqlQuery q(db); q.prepare("UPDATE clips SET title=?,text=?,kind=?,hash=? WHERE id=?");
    q.addBindValue(c.title); q.addBindValue(text); q.addBindValue(c.kind); q.addBindValue(fingerprint(c)); q.addBindValue(id);
    bool ok=q.exec();
    if(ok) { q.prepare("UPDATE payloads SET data=? WHERE id=?"); q.addBindValue(encodeParts(c.parts)); q.addBindValue(id); ok=q.exec(); }
    if(!ok) { lastError=q.lastError().text(); db.rollback(); return false; }
    if(!db.commit()) { lastError=db.lastError().text(); db.rollback(); return false; } return true;
}
QByteArray HistoryStore::exportArchive() const {
    lastError.clear(); QJsonArray items; QSqlQuery q(db);
    const auto tooLarge=[&]()->QByteArray {lastError="归档超过 256 MiB 上限，未导出；请先缩小历史范围"; return {};};
    if(!q.exec("SELECT coalesce(sum(((length(data)+2)/3)*4),0) FROM payloads JOIN clips ON clips.id=payloads.id WHERE deleted=0")) {lastError=q.lastError().text(); return {};}
    if(q.next() && q.value(0).toLongLong()>256*1024*1024) return tooLarge();
    q.finish();
    if(!q.exec("SELECT c.id,title,text,source,source_id,kind,created,pinned,board_id,data FROM clips c JOIN payloads p ON c.id=p.id WHERE deleted=0 ORDER BY created,c.rowid")) { lastError=q.lastError().text(); return {}; }
    while(q.next()) {
        const auto c=readClip(q);
        items.append(QJsonObject{{"id",c.id},{"title",c.title},{"text",c.text},{"source",c.source},{"sourceId",c.sourceId},{"kind",c.kind},{"created",QString::number(c.created)},{"pinned",c.pinned},{"boardId",c.boardId},{"data",QString::fromLatin1(q.value(9).toByteArray().toBase64())}});
    }
    auto bs=boards(); if(!lastError.isEmpty()) return {};
    auto encoded=QJsonDocument(QJsonObject{{"format","AIClipboard"},{"version",1},{"boards",QJsonArray::fromVariantList(bs)},{"items",items}}).toJson(QJsonDocument::Compact);
    return encoded.size()>256*1024*1024 ? tooLarge() : encoded;
}
int HistoryStore::importArchive(const QByteArray& archive) {
    lastError.clear();
    auto reject=[&](const QString& reason){lastError=reason; return -1;};
    if(archive.size()>256*1024*1024) return reject("Archive exceeds 256 MiB");
    QJsonParseError error; auto doc=QJsonDocument::fromJson(archive,&error); auto root=doc.object();
    if(error.error!=QJsonParseError::NoError || root.value("format")!="AIClipboard" || root.value("version")!=1 || !root.value("items").isArray() || !root.value("boards").isArray()) return reject("Invalid archive format");
    QSet<QString> boardIds,clipIds; QVector<Clip> clips;
    for(const auto& value:root.value("boards").toArray()) {
        const auto b=value.toObject(); const auto id=b.value("id").toString();
        if(id.isEmpty() || id.size()>128 || boardIds.contains(id) || !validBoard(b.value("name").toString(),b.value("color").toString())) return reject("Invalid archive board");
        boardIds.insert(id);
    }
    for(const auto& value:root.value("items").toArray()) {
        const auto o=value.toObject(); Clip c;
        for(const auto& key:{"id","title","text","source","sourceId","kind","created","boardId","data"}) if(!o.value(key).isString()) return reject("Invalid item field");
        c.id=o.value("id").toString(); c.title=o.value("title").toString(); c.text=o.value("text").toString(); c.source=o.value("source").toString(); c.sourceId=o.value("sourceId").toString(); c.kind=o.value("kind").toString(); c.boardId=o.value("boardId").toString();
        bool validTime=false; c.created=o.value("created").toString().toLongLong(&validTime); c.pinned=o.value("pinned").toBool();
        auto decoded=QByteArray::fromBase64Encoding(o.value("data").toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
        if(!decoded || decoded.decoded.size()>64*1024*1024) return reject("Invalid item payload");
        c.parts=decodeParts(decoded.decoded);
        if(c.id.isEmpty() || c.id.size()>128 || clipIds.contains(c.id) || !validTime || !o.value("pinned").isBool() || c.parts.isEmpty() || (!c.boardId.isEmpty() && (!boardIds.contains(c.boardId) || !c.pinned))) return reject("Invalid archive item");
        clipIds.insert(c.id); clips.append(c);
    }
    if(!db.transaction()) return reject(db.lastError().text());
    QSqlQuery q(db); auto fail=[&](){auto reason=q.lastError().text(); db.rollback(); return reject(reason);};
    for(const auto& value:root.value("boards").toArray()) {
        auto b=value.toObject(); q.prepare("INSERT OR IGNORE INTO boards VALUES(?,?,?,(SELECT coalesce(max(position),0)+1 FROM boards))");
        q.addBindValue(b.value("id").toString()); q.addBindValue(b.value("name").toString()); q.addBindValue(b.value("color").toString()); if(!q.exec()) return fail();
    }
    int added=0;
    for(const auto& c:clips) {
        q.prepare("SELECT 1 FROM clips WHERE id=?"); q.addBindValue(c.id); if(!q.exec()) return fail(); if(q.next()) continue;
        q.prepare("INSERT INTO clips(id,title,text,source,source_id,kind,created,pinned,hash,board_id) VALUES(?,?,?,?,?,?,?,?,?,?)");
        for(const auto& s:{c.id,c.title,c.text,c.source,c.sourceId,c.kind}) q.addBindValue(s);
        q.addBindValue(c.created); q.addBindValue(c.pinned); q.addBindValue(fingerprint(c)); q.addBindValue(c.boardId); if(!q.exec()) return fail();
        q.prepare("INSERT INTO payloads VALUES(?,?)"); q.addBindValue(c.id); q.addBindValue(encodeParts(c.parts)); if(!q.exec()) return fail(); ++added;
    }
    if(!db.commit()) { auto reason=db.lastError().text(); db.rollback(); return reject(reason); } return added;
}

bool HistoryStore::setDeleted(const QStringList& ids,bool deleted) {
    lastError.clear(); if(ids.isEmpty() || QSet<QString>(ids.begin(),ids.end()).size()!=ids.size()) {lastError="Invalid selection"; return false;}
    if(!db.transaction()) {lastError=db.lastError().text(); return false;}
    QSqlQuery q(db); q.prepare("UPDATE clips SET deleted=? WHERE id=? AND deleted=?");
    for(const auto& id:ids) {
        q.bindValue(0,deleted); q.bindValue(1,id); q.bindValue(2,!deleted);
        if(!q.exec() || q.numRowsAffected()!=1) {lastError=q.lastError().isValid()?q.lastError().text():"记录状态已改变，操作未执行"; db.rollback(); return false;}
    }
    if(deleted) {
        q.prepare("DELETE FROM stack WHERE clip_id=?");
        for(const auto& id:ids) {
            q.bindValue(0,id);
            if(!q.exec()) {lastError=q.lastError().text(); db.rollback(); return false;}
        }
    }
    if(!db.commit()) {lastError=db.lastError().text(); db.rollback(); return false;} return true;
}
bool HistoryStore::reorderBoards(const QStringList& ids) {
    lastError.clear(); const auto current=boards(); QSet<QString> expected;
    for(const auto& board:current) expected.insert(board.toMap().value("id").toString());
    if(ids.size()!=expected.size() || QSet<QString>(ids.begin(),ids.end())!=expected) {lastError="Invalid board order"; return false;}
    if(!db.transaction()) {lastError=db.lastError().text(); return false;}
    QSqlQuery q(db); q.prepare("UPDATE boards SET position=? WHERE id=?");
    for(int i=0;i<ids.size();++i) {q.bindValue(0,i); q.bindValue(1,ids[i]); if(!q.exec()) {lastError=q.lastError().text(); db.rollback(); return false;}}
    if(!db.commit()) {lastError=db.lastError().text(); db.rollback(); return false;} return true;
}

bool HistoryStore::setRecognizedText(const QString& id,const QString& text) {
    lastError.clear(); QSqlQuery q(db); q.prepare("UPDATE clips SET text=? WHERE id=? AND kind='image' AND deleted=0");
    q.addBindValue(text); q.addBindValue(id); if(!q.exec()) {lastError=q.lastError().text(); return false;} return q.numRowsAffected()==1;
}

QStringList HistoryStore::queueItems() const {
    QSqlQuery q(db); QStringList ids;
    if(!q.exec("SELECT clip_id FROM stack JOIN clips ON clips.id=clip_id WHERE deleted=0 ORDER BY position")) {lastError=q.lastError().text(); return {};}
    while(q.next()) ids.append(q.value(0).toString()); return ids;
}
bool HistoryStore::queueAction(const QString& action,const QString& id) {
    lastError.clear(); QSqlQuery q(db);
    if(action=="add") {q.prepare("INSERT OR IGNORE INTO stack SELECT id,(SELECT coalesce(max(position),0)+1 FROM stack) FROM clips WHERE id=? AND deleted=0"); q.addBindValue(id);}
    else if(action=="remove") {q.prepare("DELETE FROM stack WHERE clip_id=?"); q.addBindValue(id);}
    else if(action=="consume") {q.prepare("DELETE FROM stack WHERE clip_id=? AND clip_id=(SELECT clip_id FROM stack ORDER BY position LIMIT 1)"); q.addBindValue(id);}
    else if(action=="clear") q.prepare("DELETE FROM stack");
    else if(action=="reverse") q.prepare("UPDATE stack SET position=-position");
    else {lastError="Invalid queue action"; return false;}
    if(!q.exec()) {lastError=q.lastError().text(); return false;} return action!="consume" || q.numRowsAffected()==1;
}
bool HistoryStore::stackRecording() const {
    QSqlQuery q(db); if(!q.exec("SELECT enabled FROM stack_state WHERE id=1")) {lastError=q.lastError().text(); return false;} return q.next() && q.value(0).toBool();
}
bool HistoryStore::setStackRecording(bool value) {
    lastError.clear(); QSqlQuery q(db); q.prepare("UPDATE stack_state SET enabled=? WHERE id=1"); q.addBindValue(value);
    if(!q.exec()) {lastError=q.lastError().text(); return false;} return true;
}

bool HistoryStore::moveToFront(const QString& id) {
    lastError.clear(); QSqlQuery q(db);
    q.prepare("UPDATE clips SET created=max(?,coalesce((SELECT max(created)+1 FROM clips WHERE deleted=0),0)) WHERE id=? AND deleted=0");
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());q.addBindValue(id);
    if(!q.exec()) {lastError=q.lastError().text();return false;}
    if(q.numRowsAffected()!=1) {lastError="记录不存在";return false;}
    return true;
}

bool HistoryStore::rotateImage(const QString& id,int quarterTurns) {
    auto clip=get(id);if(clip.id.isEmpty()) {lastError="图片记录不存在";return false;}
    quarterTurns=(quarterTurns%4+4)%4;if(!quarterTurns) return true;
    auto image=clipboardPreview(clip,QSize(32768,32768));
    if(image.isNull()) {lastError="图片无法解码或超过内存上限，未修改原内容";return false;}
    image=image.transformed(QTransform().rotate(quarterTurns*90));
    QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);
    if(!image.save(&buffer,"PNG") || png.size()>64*1024*1024) {lastError="修改后的图片无法保存或超过 64 MiB";return false;}
    clip.kind="image";clip.text="";clip.parts={{{"image/png",png}}};
    if(!db.transaction()) {lastError=db.lastError().text();return false;}
    QSqlQuery query(db);query.prepare("UPDATE clips SET kind='image',text='',hash=? WHERE id=? AND deleted=0");query.addBindValue(fingerprint(clip));query.addBindValue(id);
    bool ok=query.exec() && query.numRowsAffected()==1;
    if(ok) {query.prepare("UPDATE payloads SET data=? WHERE id=?");query.addBindValue(encodeParts(clip.parts));query.addBindValue(id);ok=query.exec();}
    if(!ok) {lastError=query.lastError().text();db.rollback();return false;}
    if(!db.commit()) {lastError=db.lastError().text();db.rollback();return false;}return true;
}

QVariantList HistoryStore::aiSources(const QStringList& ids) const {
    lastError.clear();
    if(ids.isEmpty() || ids.size()>100) {lastError="请选择 1–100 条记录";return {};}
    QVariantList result;qsizetype bytes=0;
    QSqlQuery q(db);
    q.prepare("SELECT id,substr(title,1,100),CASE WHEN length(CAST(text AS BLOB))<=131072 THEN text ELSE NULL END,kind FROM clips WHERE id=? AND deleted=0");
    for(const auto& id:ids) {
        q.bindValue(0,id);
        if(!q.exec()) {lastError=q.lastError().text();return {};}
        if(!q.next()) {lastError="所选记录已不存在，请重新选择";return {};}
        if(q.value(2).isNull()) {lastError="所选文本超过 128 KiB，请减少选择";return {};}
        const auto text=q.value(2).toString();const auto kind=q.value(3).toString();
        if(kind=="file" || kind=="data" || text.trimmed().isEmpty()) {lastError="仅支持有文本的记录；图片请先识别文字，文件请复制正文";return {};}
        bytes+=text.toUtf8().size();
        if(bytes>128*1024) {lastError="所选文本超过 128 KiB，请减少选择";return {};}
        result.append(QVariantMap{{"id",id},{"title",q.value(1).toString()},{"text",text}});
    }
    return result;
}
