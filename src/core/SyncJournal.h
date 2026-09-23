#pragma once
#include "SyncRecord.h"
#include <QSqlDatabase>
#include <QVariantList>

class SyncJournal {
public:
    SyncJournal(const QString& path,bool wiki,const QString& device);
    ~SyncJournal();
    bool initialize();
    bool flush();
    QVector<ClipSync::Record> records(bool pendingOnly=false) const;
    bool accept(const ClipSync::Record& record,const QMap<QString,QByteArray>& payloads);
    bool acknowledge(const ClipSync::Record& record);
    bool queueAll();
    QByteArray payload(const QString& hash) const;
    QString error() const {return message;}
    QVariantList conflicts() const;
    bool restoreConflict(const QString& id);
    static bool mute(QSqlDatabase db,bool muted);
private:
    bool run(const QString& sql,const QVariantList& args={}) const;
    bool flushInside();
    bool save(const ClipSync::Record& record,bool dirty);
    bool project(const ClipSync::Record& record);
    bool validate(const ClipSync::Record& record) const;
    bool installTriggers();
    ClipSync::Record state(const QString& type,const QString& id) const;
    QSqlDatabase db;
    QString connection,device;
    bool wiki;
    mutable QString message;
};
