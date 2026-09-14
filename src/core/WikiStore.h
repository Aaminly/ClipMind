#pragma once
#include <QSqlDatabase>
#include <QVariant>
#include <atomic>
#include <memory>

class WikiStore {
public:
    explicit WikiStore(QString dbPath);
    ~WikiStore();
    WikiStore(const WikiStore &) = delete;
    WikiStore &operator=(const WikiStore &) = delete;
    bool isOpen() const;
    QString error() const;
    QVariantList pages() const;
    QVariantMap page(QString id) const;
    QVariantList revisions(QString pageId) const;
    bool savePage(QString id, QString title, QString body, QVariantList sources);
    QString lastSavedId() const;
    bool removePage(QString id);
    QString preferences() const;
    bool setPreferences(QString text);
    QVariantList sources() const;
    bool putEmbedding(QString sourceId, QString hash, QString model, QVariantList chunks);
    QVariantList search(QVariantList queryVector, QString model, int limit = 8,
                        std::shared_ptr<std::atomic_bool> cancelled = {}) const;
    bool embeddingCurrent(QString sourceId, QString hash, QString model) const;
private:
    bool run(QString sql, QVariantList args = {}) const;
    bool fail(QString message) const;
    bool prune();
    QSqlDatabase db;
    QString connection;
    mutable QString lastError;
    QString savedId;
};
