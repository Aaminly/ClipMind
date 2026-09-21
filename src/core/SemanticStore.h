#pragma once
#include <QSqlDatabase>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <memory>

class SemanticStore {
public:
    explicit SemanticStore(const QString& path);
    ~SemanticStore();
    bool isOpen() const { return db.isOpen(); }
    QString error() const { return lastError; }
    QVariantList pending(int limit=8);
    bool put(const QVariantList& chunks,const QVariantList& vectors);
    QVariantList search(const QVariantList& vector,const QString& board={},const QString& kind={},bool pinned=false,
                        const QString& excludeId={},int limit=12,std::shared_ptr<std::atomic_bool> cancel={});
    QVariantList related(const QString& seedId,const QString& board={},const QString& kind={},bool pinned=false,
                         int limit=3,std::shared_ptr<std::atomic_bool> cancel={});
    QVariantMap progress();
    QString latestTextId();
    QVariantList current(const QVariantList& hits,const QString& board={},const QString& kind={},bool pinned=false);
private:
    QSqlDatabase db;
    QString connection,lastError;
};
