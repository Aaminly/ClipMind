#include "WikiStore.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace {
bool validId(const QString &id) {
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_-]{1,128}$"));
    return pattern.match(id).hasMatch();
}
QString json(const QVariant &value) {
    return QString::fromUtf8(QJsonDocument::fromVariant(value).toJson(QJsonDocument::Compact));
}
QVariantList list(const QVariant &value) {
    return QJsonDocument::fromJson(value.toString().toUtf8()).toVariant().toList();
}
bool normalize(QVariantList &vector) {
    if (vector.isEmpty() || vector.size() > 16384) return false;
    double squared = 0;
    for (const auto &value : vector) {
        bool ok = false;
        double number = value.toDouble(&ok);
        if (!ok || !std::isfinite(number)) return false;
        squared += number * number;
    }
    if (!std::isfinite(squared) || squared <= 0) return false;
    const double norm = std::sqrt(squared);
    for (auto &value : vector) value = value.toDouble() / norm;
    return true;
}
QVariantMap pageRow(QSqlQuery &q) {
    return {{"id", q.value(0)}, {"title", q.value(1)}, {"body", q.value(2)},
            {"updated", q.value(3)}, {"revision", q.value(4)}};
}
}

WikiStore::WikiStore(QString dbPath) : connection("wiki-" + QUuid::createUuid().toString(QUuid::WithoutBraces)) {
    db = QSqlDatabase::addDatabase("QSQLITE", connection);
    db.setDatabaseName(dbPath);
    if (!db.open()) { fail(db.lastError().text()); return; }
    if (!run("PRAGMA foreign_keys=ON") || !db.transaction()) {
        if (lastError.isEmpty()) fail(db.lastError().text());
        db.close(); return;
    }
    const QStringList schema = {
        "CREATE TABLE IF NOT EXISTS wiki_pages(id TEXT PRIMARY KEY,title TEXT NOT NULL,body TEXT NOT NULL,updated TEXT NOT NULL,revision INTEGER NOT NULL)",
        "CREATE TABLE IF NOT EXISTS wiki_revisions(page_id TEXT NOT NULL REFERENCES wiki_pages(id) ON DELETE CASCADE,revision INTEGER NOT NULL,title TEXT NOT NULL,body TEXT NOT NULL,updated TEXT NOT NULL,sources TEXT NOT NULL,PRIMARY KEY(page_id,revision))",
        "CREATE TABLE IF NOT EXISTS wiki_sources(id TEXT NOT NULL,hash TEXT NOT NULL,title TEXT NOT NULL,text TEXT NOT NULL,PRIMARY KEY(id,hash))",
        "CREATE TABLE IF NOT EXISTS wiki_page_sources(page_id TEXT NOT NULL REFERENCES wiki_pages(id) ON DELETE CASCADE,id TEXT NOT NULL,hash TEXT NOT NULL,PRIMARY KEY(page_id,id,hash),FOREIGN KEY(id,hash) REFERENCES wiki_sources(id,hash))",
        "CREATE INDEX IF NOT EXISTS wiki_page_sources_source ON wiki_page_sources(id,hash)",
        "CREATE TABLE IF NOT EXISTS wiki_models(model TEXT PRIMARY KEY,dimension INTEGER NOT NULL)",
        "CREATE TABLE IF NOT EXISTS wiki_embeddings(id TEXT NOT NULL,hash TEXT NOT NULL,model TEXT NOT NULL REFERENCES wiki_models(model),chunks TEXT NOT NULL,PRIMARY KEY(id,hash,model),FOREIGN KEY(id,hash) REFERENCES wiki_sources(id,hash) ON DELETE CASCADE)",
        "CREATE TABLE IF NOT EXISTS wiki_preferences(id INTEGER PRIMARY KEY CHECK(id=1),text TEXT NOT NULL)"
    };
    for (const auto &sql : schema) {
        if (!run(sql)) { db.rollback(); db.close(); return; }
    }
    if (!db.commit()) { fail(db.lastError().text()); db.rollback(); db.close(); }
}
WikiStore::~WikiStore() { db.close(); db = {}; QSqlDatabase::removeDatabase(connection); }
bool WikiStore::isOpen() const { return db.isOpen(); }
QString WikiStore::error() const { return lastError; }
QString WikiStore::lastSavedId() const { return savedId; }
bool WikiStore::fail(QString message) const { lastError = message; return false; }
bool WikiStore::run(QString sql, QVariantList args) const {
    QSqlQuery q(db);
    if (!q.prepare(sql)) return fail(q.lastError().text());
    for (const auto &arg : args) q.addBindValue(arg);
    return q.exec() || fail(q.lastError().text());
}
QVariantList WikiStore::pages() const {
    QVariantList result;
    QSqlQuery q(db);
    if (!q.exec("SELECT id,title,body,updated,revision FROM wiki_pages ORDER BY updated DESC,id")) {
        fail(q.lastError().text()); return result;
    }
    while (q.next()) result.append(pageRow(q));
    return result;
}
QVariantMap WikiStore::page(QString id) const {
    QSqlQuery q(db);
    q.prepare("SELECT p.id,p.title,p.body,p.updated,p.revision,r.sources FROM wiki_pages p JOIN wiki_revisions r ON r.page_id=p.id AND r.revision=p.revision WHERE p.id=?");
    q.addBindValue(id);
    if (!q.exec()) { fail(q.lastError().text()); return {}; }
    if (!q.next()) return {};
    auto result = pageRow(q);
    result.insert("sources", list(q.value(5)));
    return result;
}
QVariantList WikiStore::revisions(QString pageId) const {
    QVariantList result;
    QSqlQuery q(db);
    q.prepare("SELECT revision,title,body,updated,sources FROM wiki_revisions WHERE page_id=? ORDER BY revision DESC");
    q.addBindValue(pageId);
    if (!q.exec()) { fail(q.lastError().text()); return {}; }
    while (q.next()) result.append(QVariantMap{{"revision",q.value(0)}, {"title",q.value(1)},
        {"body",q.value(2)}, {"updated",q.value(3)}, {"sources",list(q.value(4))}});
    return result;
}
bool WikiStore::prune() {
    return run("DELETE FROM wiki_sources WHERE NOT EXISTS (SELECT 1 FROM wiki_page_sources p WHERE p.id=wiki_sources.id AND p.hash=wiki_sources.hash)");
}
bool WikiStore::savePage(QString id, QString title, QString body, QVariantList selected) {
    lastError.clear();
    if (id.isEmpty()) id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!validId(id) || title.trimmed().isEmpty() || title.size()>512 || body.toUtf8().size()>1048576 || selected.size()>20)
        return fail("Invalid page or source bounds");
    if (body.isNull()) body = QStringLiteral("");
    QVariantList snapshots;
    qsizetype bytes = 0;
    QSet<QString> sourceKeys;
    for (const auto &value : selected) {
        auto source = value.toMap();
        const auto sid = source.value("id").toString();
        const auto text = source.value("text").toString();
        const auto name = source.value("title", QStringLiteral("")).toString();
        bytes += text.toUtf8().size();
        const auto hash = QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(),QCryptographicHash::Sha256).toHex());
        const auto key = sid + QLatin1Char(':') + hash;
        if (!validId(sid) || sourceKeys.contains(key) || name.size()>512 || text.isEmpty() || bytes>65536)
            return fail("Invalid source or source bounds");
        sourceKeys.insert(key);
        snapshots.append(QVariantMap{{"id",sid},{"title",name},{"text",text},
            {"hash",hash}});
    }
    if (!db.transaction()) return fail(db.lastError().text());
    QSqlQuery next(db);next.prepare("SELECT coalesce(max(revision),0)+1 FROM wiki_revisions WHERE page_id=?");next.addBindValue(id);
    if(!next.exec() || !next.next()){fail(next.lastError().text());db.rollback();return false;}
    const int revision=next.value(0).toInt();
    const auto updated = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    bool ok = run("INSERT INTO wiki_pages VALUES(?,?,?,?,?) ON CONFLICT(id) DO UPDATE SET title=excluded.title,body=excluded.body,updated=excluded.updated,revision=excluded.revision",{id,title,body,updated,revision})
        && run("INSERT INTO wiki_revisions VALUES(?,?,?,?,?,?)",{id,revision,title,body,updated,json(snapshots)})
        && run("DELETE FROM wiki_page_sources WHERE page_id=?",{id});
    for (const auto &value : snapshots) {
        const auto source = value.toMap();
        if (!ok) break;
        ok = run("INSERT INTO wiki_sources VALUES(?,?,?,?) ON CONFLICT(id,hash) DO NOTHING",{source["id"],source["hash"],source["title"],source["text"]})
            && run("INSERT INTO wiki_page_sources VALUES(?,?,?)",{id,source["id"],source["hash"]});
    }
    if (!ok || !prune()) { db.rollback(); return false; }
    if (!db.commit()) { fail(db.lastError().text()); db.rollback(); return false; }
    savedId = id;
    return true;
}
bool WikiStore::removePage(QString id) {
    lastError.clear();
    if (!validId(id)) return fail("Invalid page ID");
    if (!db.transaction()) return fail(db.lastError().text());
    if (!run("DELETE FROM wiki_pages WHERE id=?",{id}) || !prune()) { db.rollback(); return false; }
    if (!db.commit()) { fail(db.lastError().text()); db.rollback(); return false; }
    return true;
}
QString WikiStore::preferences() const {
    QSqlQuery q(db);
    if (!q.exec("SELECT text FROM wiki_preferences WHERE id=1")) { fail(q.lastError().text()); return {}; }
    return q.next() ? q.value(0).toString() : QString();
}
bool WikiStore::setPreferences(QString text) {
    lastError.clear();
    if (text.toUtf8().size()>65536) return fail("Preferences exceed 64 KiB");
    if (text.isNull()) text = QStringLiteral("");
    return run("INSERT INTO wiki_preferences VALUES(1,?) ON CONFLICT(id) DO UPDATE SET text=excluded.text",{text});
}
QVariantList WikiStore::sources() const {
    QVariantList result;
    QSqlQuery q(db);
    if (!q.exec("SELECT id,title,text,hash FROM wiki_sources ORDER BY id,hash")) { fail(q.lastError().text()); return {}; }
    while(q.next()) result.append(QVariantMap{{"id",q.value(0)},{"title",q.value(1)},{"text",q.value(2)},{"hash",q.value(3)}});
    return result;
}
bool WikiStore::embeddingCurrent(QString sourceId, QString hash, QString model) const {
    QSqlQuery q(db);
    q.prepare("SELECT 1 FROM wiki_embeddings WHERE id=? AND hash=? AND model=?");
    q.addBindValue(sourceId); q.addBindValue(hash); q.addBindValue(model);
    if (!q.exec()) return fail(q.lastError().text());
    return q.next();
}
bool WikiStore::putEmbedding(QString sourceId, QString hash, QString model, QVariantList chunks) {
    lastError.clear();
    if (!validId(sourceId) || hash.size()!=64 || model.isEmpty() || model.size()>512 || chunks.isEmpty() || chunks.size()>2048)
        return fail("Invalid embedding metadata");
    int dimension = 0;
    for (auto &value : chunks) {
        auto chunk = value.toMap();
        auto vector = chunk.value("vector").toList();
        const auto text = chunk.value("text").toString();
        if (text.isEmpty() || text.toUtf8().size()>65536 || !normalize(vector) || (dimension && dimension!=vector.size()))
            return fail("Invalid embedding chunk or vector");
        dimension = vector.size();
        value = QVariantMap{{"text",text},{"vector",vector}};
    }
    if (!db.transaction()) return fail(db.lastError().text());
    QSqlQuery q(db);
    q.prepare("SELECT dimension FROM wiki_models WHERE model=?"); q.addBindValue(model);
    if (!q.exec()) { fail(q.lastError().text()); db.rollback(); return false; }
    if (q.next() && q.value(0).toInt()!=dimension) { db.rollback(); return fail("Embedding model dimension mismatch"); }
    q.finish();
    if (!run("INSERT INTO wiki_models VALUES(?,?) ON CONFLICT(model) DO NOTHING",{model,dimension}) ||
        !run("INSERT INTO wiki_embeddings VALUES(?,?,?,?) ON CONFLICT(id,hash,model) DO UPDATE SET chunks=excluded.chunks",{sourceId,hash,model,json(chunks)})) {
        db.rollback(); return false;
    }
    if (!db.commit()) { fail(db.lastError().text()); db.rollback(); return false; }
    return true;
}
QVariantList WikiStore::search(QVariantList queryVector, QString model, int limit,
                               std::shared_ptr<std::atomic_bool> cancelled) const {
    lastError.clear();
    if (cancelled && cancelled->load()) return {};
    if (!normalize(queryVector) || limit<1 || limit>100) { fail("Invalid query vector or limit"); return {}; }
    QSqlQuery q(db);
    q.prepare("SELECT s.id,s.title,s.text,s.hash,e.chunks,m.dimension FROM wiki_embeddings e JOIN wiki_sources s ON s.id=e.id AND s.hash=e.hash JOIN wiki_models m ON m.model=e.model WHERE e.model=?");
    q.addBindValue(model);
    if (!q.exec()) { fail(q.lastError().text()); return {}; }
    QVariantList result;
    while (q.next()) {
        if (cancelled && cancelled->load()) return {};
        if (q.value(5).toInt()!=queryVector.size()) { fail("Query model dimension mismatch"); return {}; }
        double best = -2;
        QString chunkText;
        for (const auto &value : list(q.value(4))) {
            if (cancelled && cancelled->load()) return {};
            const auto chunk = value.toMap();
            const auto vector = chunk.value("vector").toList();
            if (vector.size()!=queryVector.size()) { fail("Stored embedding dimension mismatch"); return {}; }
            double score = 0;
            for (qsizetype i=0;i<vector.size();++i) score += vector[i].toDouble()*queryVector[i].toDouble();
            if (score>best) { best=score; chunkText=chunk.value("text").toString(); }
        }
        result.append(QVariantMap{{"id",q.value(0)},{"title",q.value(1)},{"text",q.value(2)},
            {"hash",q.value(3)},{"score",std::clamp(best,-1.0,1.0)},{"chunkText",chunkText}});
    }
    if (cancelled && cancelled->load()) return {};
    std::sort(result.begin(),result.end(),[](const QVariant &a,const QVariant &b) {
        const auto lhs=a.toMap(), rhs=b.toMap();
        if (lhs["score"].toDouble()!=rhs["score"].toDouble()) return lhs["score"].toDouble()>rhs["score"].toDouble();
        return lhs["id"].toString()+lhs["hash"].toString()<rhs["id"].toString()+rhs["hash"].toString();
    });
    if (cancelled && cancelled->load()) return {};
    if (result.size()>limit) result.resize(limit);
    QSqlQuery references(db);
    if (!references.prepare("SELECT p.id,p.title FROM wiki_page_sources r JOIN wiki_pages p ON p.id=r.page_id WHERE r.id=? AND r.hash=? ORDER BY p.title,p.id")) {
        fail(references.lastError().text()); return {};
    }
    for (auto &value : result) {
        if (cancelled && cancelled->load()) return {};
        auto hit = value.toMap();
        references.bindValue(0, hit["id"]);
        references.bindValue(1, hit["hash"]);
        if (!references.exec()) { fail(references.lastError().text()); return {}; }
        QVariantList pages;
        while (references.next()) pages.append(QVariantMap{{"id",references.value(0)},{"title",references.value(1)}});
        references.finish();
        hit.insert("pages",pages);
        value = hit;
    }
    return result;
}
