#pragma once
#include "Clip.h"
#include <QSqlDatabase>
#include <QVariantList>

class HistoryStore {
public:
    explicit HistoryStore(const QString& path,bool readOnly=false);
    ~HistoryStore();
    bool isOpen() const;
    QString path() const {return db.databaseName();}
    bool setRecognizedText(const QString& id,const QString& text);
    QString error() const;
    QString save(Clip clip,bool enqueue=false);
    bool moveToFront(const QString& id);
    QStringList queueItems() const;
    bool queueAction(const QString& action,const QString& id = {});
    bool stackRecording() const;
    bool setStackRecording(bool value);
    Clip get(const QString& id) const;
    QVariantList aiSources(const QStringList& ids) const;
    QVector<Clip> search(const QString& query = {}, bool pinnedOnly = false, int offset = 0, int limit = 100, const QString& boardId = {}, const QString& kind = {}) const;
    bool setPinned(const QString& id, bool pinned);
    bool remove(const QString& id);
    bool setDeleted(const QStringList& ids,bool deleted);
    bool reorderBoards(const QStringList& ids);
    int expireBefore(qint64 timestamp);
    int clearUnpinned();
    int count() const;
    QVariantList boards() const;
    QString createBoard(const QString& name, const QString& color);
    bool renameBoard(const QString& id, const QString& name, const QString& color);
    bool deleteBoard(const QString& id);
    bool moveItemsToBoard(const QStringList& ids,const QString& boardId);
    bool moveToBoard(const QString& clipId, const QString& boardId);
    bool restore(const QString& id);
    bool renameItem(const QString& id,const QString& title);
    bool rotateImage(const QString& id,int quarterTurns);
    bool updateText(const QString& id, const QString& text, const QString& html = {});
    QByteArray exportArchive() const;
    int importArchive(const QByteArray& archive);
private:
    QSqlDatabase db;
    QString connection;
    mutable QString lastError;
};
