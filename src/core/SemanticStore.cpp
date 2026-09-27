#include "SemanticStore.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QDataStream>
#include <QIODevice>
#include <QUuid>
#include <algorithm>
#include <bit>
#include <QtEndian>
#include <cmath>

namespace {
// Changing the embedding revision or chunk recipe invalidates this derived index.
const QString modelRevision="qwen3-embedding-0.6b-q8_0:370f27d7550e0def9b39c1f16d3fbaa13aa67728:600-520:v1";
QVariantList normalized(const QVariantList& values) {
    if(values.isEmpty() || values.size()>16384) return {};
    double norm=0; QVariantList result;
    for(const auto& value:values) { bool ok=false; const double x=value.toDouble(&ok); if(!ok || !std::isfinite(x)) return {}; norm=std::hypot(norm,x); }
    if(!std::isfinite(norm) || norm==0) return {};
    for(const auto& value:values) result.append(value.toDouble()/norm);
    return result;
}
QByteArray encode(const QVariantList& values) { QByteArray bytes; QDataStream stream(&bytes,QIODevice::WriteOnly); for(const auto& v:values) stream<<v.toDouble(); return bytes; }
QVariantList decode(const QByteArray& bytes) { if(bytes.isEmpty() || bytes.size()%8 || bytes.size()>16384*8) return {}; QDataStream stream(bytes); QVariantList result; while(!stream.atEnd()) { double x; stream>>x; result.append(x); } return normalized(result); }
int safeLength(const QString& text,int size) { size=qMin(size,int(text.size())); if(size>0 && text[size-1].isHighSurrogate()) --size; return size; }
int scalarCount(const QString& text) { int count=0; for(auto c:text) if(!c.isLowSurrogate()) ++count; return count; }
}

SemanticStore::SemanticStore(const QString& path) {
    connection=QUuid::createUuid().toString(); db=QSqlDatabase::addDatabase("QSQLITE",connection); db.setDatabaseName(path);
    if(!db.open()) { lastError=db.lastError().text(); return; }
    QSqlQuery q(db);
    const QStringList schema={
        "PRAGMA busy_timeout=3000",
        "CREATE TABLE IF NOT EXISTS clipboard_context(id INTEGER PRIMARY KEY CHECK(id=1),clip_id TEXT NOT NULL)",
        "INSERT OR IGNORE INTO clipboard_context SELECT 1,id FROM clips WHERE deleted=0 AND text<>'' ORDER BY rowid DESC LIMIT 1",
        "CREATE TABLE IF NOT EXISTS semantic_meta(key TEXT PRIMARY KEY,value TEXT NOT NULL)",
        "CREATE TABLE IF NOT EXISTS semantic_state(id TEXT PRIMARY KEY,version TEXT NOT NULL,next_offset INTEGER NOT NULL DEFAULT 0,next_pos INTEGER NOT NULL DEFAULT 0,done INTEGER NOT NULL DEFAULT 0)",
        "CREATE TABLE IF NOT EXISTS semantic_chunks(id TEXT NOT NULL,offset INTEGER NOT NULL,vector BLOB NOT NULL,PRIMARY KEY(id,offset))",
        "CREATE TRIGGER IF NOT EXISTS semantic_clip_update AFTER UPDATE OF text,deleted ON clips WHEN old.text IS NOT new.text OR old.deleted IS NOT new.deleted BEGIN DELETE FROM semantic_chunks WHERE id=new.id; DELETE FROM semantic_state WHERE id=new.id; END",
        "CREATE TRIGGER IF NOT EXISTS semantic_clip_delete AFTER DELETE ON clips BEGIN DELETE FROM semantic_chunks WHERE id=old.id; DELETE FROM semantic_state WHERE id=old.id; END"
    };
    for(const auto& sql:schema) if(!q.exec(sql)) { lastError=q.lastError().text(); db.close(); return; }
    if(!db.transaction()) { lastError=db.lastError().text(); db.close(); return; }
    q.exec("SELECT value FROM semantic_meta WHERE key='revision'"); const bool current=q.next() && q.value(0).toString()==modelRevision; q.finish();
    bool ok=true;
    if(!current) {
        ok=q.exec("DELETE FROM semantic_chunks") && q.exec("DELETE FROM semantic_state") && q.exec("DELETE FROM semantic_meta");
        q.prepare("INSERT INTO semantic_meta VALUES('revision',?)"); q.addBindValue(modelRevision); ok=ok && q.exec();
    }
    if(!ok || !db.commit()) { lastError=ok?db.lastError().text():q.lastError().text(); db.rollback(); db.close(); }
}
SemanticStore::~SemanticStore() { db.close(); db={}; QSqlDatabase::removeDatabase(connection); }

QVariantList SemanticStore::pending(int limit) {
    lastError.clear(); limit=qBound(1,limit,64); QVariantList result; QSqlQuery q(db);
    // Read only enough source characters for this batch; never decode payloads or persist duplicate source text.
    q.prepare("SELECT c.id,s.version,coalesce(s.next_offset,0),coalesce(s.next_pos,0),substr(c.text,coalesce(s.next_pos,0)+1,?) FROM clips c LEFT JOIN semantic_state s ON s.id=c.id WHERE c.deleted=0 AND c.text<>'' AND coalesce(s.done,0)=0 ORDER BY c.created DESC,c.rowid DESC LIMIT ?");
    q.addBindValue(limit*520+601); q.addBindValue(limit);
    if(!q.exec()) { lastError=q.lastError().text(); return {}; }
    struct Source {QString id,version,text; int offset,pos;}; QList<Source> sources;
    while(q.next()) sources.append({q.value(0).toString(),q.value(1).toString(),q.value(4).toString(),q.value(2).toInt(),q.value(3).toInt()});
    q.finish();
    for(auto source:sources) {
        if(result.size()>=limit) break;
        if(source.version.isEmpty()) {
            source.version=QUuid::createUuid().toString();
            q.prepare("INSERT OR IGNORE INTO semantic_state(id,version) SELECT id,? FROM clips WHERE id=? AND deleted=0"); q.addBindValue(source.version); q.addBindValue(source.id);
            if(!q.exec()) {lastError=q.lastError().text(); return {};}
            if(q.numRowsAffected()!=1) continue;
        }
        int local=0;
        while(local<source.text.size() && result.size()<limit) {
            const auto remaining=source.text.mid(local); const int count=safeLength(remaining,600);
            const auto text=remaining.left(count); const bool done=count==remaining.size(); const int advance=done?count:safeLength(remaining,520);
            const int nextPos=source.pos+scalarCount(remaining.left(advance));
            result.append(QVariantMap{{"id",source.id},{"text",text},{"offset",source.offset},{"position",source.pos},{"version",source.version},
                                      {"nextOffset",source.offset+advance},{"nextPosition",nextPos},{"done",done}});
            source.offset+=advance; source.pos=nextPos; local+=advance; if(done) break;
        }
    }
    return result;
}

bool SemanticStore::put(const QVariantList& chunks,const QVariantList& vectors) {
    lastError.clear(); if(chunks.size()!=vectors.size()) {lastError="Embedding count mismatch"; return false;}
    if(chunks.isEmpty()) return true;
    QList<QByteArray> encoded; int dimension=0;
    for(const auto& value:vectors) { const auto vector=normalized(value.toList()); if(vector.isEmpty() || (dimension && dimension!=vector.size())) {lastError="Invalid embedding vector"; return false;} dimension=vector.size(); encoded.append(encode(vector)); }
    if(!db.transaction()) {lastError=db.lastError().text(); return false;}
    QSqlQuery q(db); auto fail=[&](const QString& message) {lastError=message; db.rollback(); return false;};
    if(!q.exec("SELECT value FROM semantic_meta WHERE key='dimension'")) return fail(q.lastError().text());
    if(q.next() && q.value(0).toInt()!=dimension) return fail("Embedding dimension mismatch"); q.finish();
    q.prepare("INSERT OR IGNORE INTO semantic_meta VALUES('dimension',?)"); q.addBindValue(dimension); if(!q.exec()) return fail(q.lastError().text());
    for(int i=0;i<chunks.size();++i) {
        const auto chunk=chunks[i].toMap();
        const int offset=chunk.value("offset",-1).toInt(), next=chunk.value("nextOffset",-1).toInt();
        const QString text=chunk.value("text").toString();
        if(offset<0 || text.isEmpty() || text.size()>600 || next<=offset || next>offset+text.size()) return fail("Invalid embedding chunk");
        q.prepare("SELECT substr(c.text,s.next_pos+1,601) FROM clips c JOIN semantic_state s ON s.id=c.id WHERE c.id=? AND c.deleted=0 AND s.version=? AND s.next_offset=? AND s.next_pos=? AND s.done=0");
        q.addBindValue(chunk["id"]); q.addBindValue(chunk["version"]); q.addBindValue(offset); q.addBindValue(chunk["position"]);
        if(!q.exec()) return fail(q.lastError().text()); if(!q.next()) continue;
        const auto actual=q.value(0).toString(); q.finish();
        const int length=safeLength(actual,600); const bool done=length==actual.size(); const int advance=done?length:safeLength(actual,520);
        // A capture can change between pending's text read and its first version insertion.
        if(actual.left(length)!=text) continue;
        if(done!=chunk["done"].toBool() || next!=offset+advance || chunk["nextPosition"].toInt()!=chunk["position"].toInt()+scalarCount(actual.left(advance))) return fail("Embedding chunk changed");
        q.prepare("INSERT OR REPLACE INTO semantic_chunks VALUES(?,?,?)"); q.addBindValue(chunk["id"]); q.addBindValue(offset); q.addBindValue(encoded[i]); if(!q.exec()) return fail(q.lastError().text());
        q.prepare("UPDATE semantic_state SET next_offset=?,next_pos=?,done=? WHERE id=?"); q.addBindValue(next); q.addBindValue(chunk["nextPosition"]); q.addBindValue(done); q.addBindValue(chunk["id"]); if(!q.exec()) return fail(q.lastError().text());
    }
    if(!db.commit()) return fail(db.lastError().text()); return true;
}

QVariantList SemanticStore::search(const QVariantList& values,const QString& board,const QString& kind,bool pinned,const QString& excludeId,int limit,std::shared_ptr<std::atomic_bool> cancel) {
    lastError.clear(); const auto vector=normalized(values); if(vector.isEmpty()) {lastError="Invalid query vector"; return {};}
    QSqlQuery q(db);
    q.prepare("SELECT c.id,c.title,substr(c.text,1,1200),c.source,c.source_id,c.kind,c.created,c.pinned,e.vector,s.version,CASE WHEN c.kind IN ('image','data') THEN (SELECT length(data) FROM payloads WHERE id=c.id) ELSE length(CAST(c.text AS BLOB)) END FROM semantic_chunks e JOIN clips c ON c.id=e.id JOIN semantic_state s ON s.id=e.id WHERE c.deleted=0 AND (?='' OR c.board_id=?) AND (?='' OR c.kind=?) AND (?=0 OR c.pinned=1) AND c.id<>? ORDER BY c.created DESC,c.rowid DESC");
    for(const auto& s:{board,board,kind,kind}) q.addBindValue(s.isNull()?QString(""):s); q.addBindValue(pinned); q.addBindValue(excludeId.isNull()?QString(""):excludeId);
    if(!q.exec()) {lastError=q.lastError().text(); return {};}
    // ponytail: exact vector scan is off-thread and cancellable; add ANN only if measured history sizes demand it.
    QHash<QString,QVariantMap> best;
    QList<double> query; query.reserve(vector.size()); for(const auto& value:vector) query.append(value.toDouble());
    while(q.next()) {
        if(cancel && cancel->load()) return {};
        const auto bytes=q.value(8).toByteArray(); if(bytes.size()!=query.size()*8) continue;
        double score=0,norm=0;
        for(int i=0;i<query.size();++i) {
            const double value=std::bit_cast<double>(qFromBigEndian<quint64>(bytes.constData()+i*8));
            score+=query[i]*value; norm+=value*value;
        }
        if(!std::isfinite(score) || !std::isfinite(norm) || norm<=0) continue;
        score/=std::sqrt(norm);
        score=qBound(-1.,score,1.); const auto id=q.value(0).toString();
        if(best.contains(id) && best[id]["score"].toDouble()>=score) continue;
        best[id]={{"id",id},{"title",q.value(1)},{"preview",q.value(2).toString().left(1200)},{"sourceApp",q.value(3)},{"sourceId",q.value(4)},{"kind",q.value(5)},{"created",q.value(6)},{"pinned",q.value(7).toBool()},{"score",score},{"version",q.value(9)},{"sizeBytes",q.value(10)}};
    }
    auto sorted=best.values(); std::sort(sorted.begin(),sorted.end(),[](const auto& a,const auto& b){const double sa=a["score"].toDouble(),sb=b["score"].toDouble(); if(sa!=sb) return sa>sb; const auto ca=a["created"].toLongLong(),cb=b["created"].toLongLong(); return ca!=cb?ca>cb:a["id"].toString()<b["id"].toString();});
    QVariantList result; for(int i=0;i<qMin(qBound(1,limit,500),int(sorted.size()));++i) result.append(sorted[i]); return result;
}
QVariantList SemanticStore::current(const QVariantList& hits,const QString& board,const QString& kind,bool pinned) {
    lastError.clear();QVariantList result;QSqlQuery q(db);
    q.prepare("SELECT c.title,c.pinned FROM clips c JOIN semantic_state s ON s.id=c.id WHERE c.id=? AND c.deleted=0 AND s.version=? AND (?='' OR c.board_id=?) AND (?='' OR c.kind=?) AND (?=0 OR c.pinned=1)");
    for(const auto& value:hits) {
        auto hit=value.toMap();q.bindValue(0,hit["id"]);q.bindValue(1,hit["version"]);
        q.bindValue(2,board.isNull()?QString(""):board);q.bindValue(3,board.isNull()?QString(""):board);
        q.bindValue(4,kind.isNull()?QString(""):kind);q.bindValue(5,kind.isNull()?QString(""):kind);q.bindValue(6,pinned);
        if(!q.exec()) {lastError=q.lastError().text();return {};}
        if(q.next()) {hit["title"]=q.value(0);hit["pinned"]=q.value(1).toBool();result.append(hit);}q.finish();
    }
    return result;
}
QVariantList SemanticStore::related(const QString& seedId,const QString& board,const QString& kind,bool pinned,int limit,std::shared_ptr<std::atomic_bool> cancel) {
    lastError.clear(); QSqlQuery q(db); q.prepare("SELECT e.vector FROM semantic_chunks e JOIN clips c ON c.id=e.id WHERE e.id=? AND c.deleted=0 ORDER BY e.offset LIMIT 1"); q.addBindValue(seedId);
    if(!q.exec()) {lastError=q.lastError().text(); return {}; } if(!q.next()) return {}; const auto vector=decode(q.value(0).toByteArray()); q.finish(); return search(vector,board,kind,pinned,seedId,limit,cancel);
}
QVariantMap SemanticStore::progress() {
    lastError.clear(); QSqlQuery q(db);
    if(!q.exec("SELECT count(*),coalesce(sum(coalesce(s.done,0)),0) FROM clips c LEFT JOIN semantic_state s ON s.id=c.id WHERE c.deleted=0 AND c.text<>''")) {lastError=q.lastError().text(); return {};}
    if(!q.next()) return {}; const int total=q.value(0).toInt(), indexed=q.value(1).toInt(); return {{"total",total},{"indexed",indexed},{"pending",total-indexed}};
}

QString SemanticStore::latestTextId() {
    lastError.clear(); QSqlQuery q(db);
    if(!q.exec("SELECT id FROM clips WHERE deleted=0 AND text<>'' AND id=(SELECT clip_id FROM clipboard_context WHERE id=1)")) {lastError=q.lastError().text(); return {};}
    return q.next()?q.value(0).toString():QString{};
}
