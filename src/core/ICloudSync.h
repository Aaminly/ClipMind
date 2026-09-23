#pragma once
#include <QObject>
#include <QVariantMap>
#include <QFutureWatcher>
#include <QTimer>
#include <QFileSystemWatcher>
#include <atomic>
#include <memory>
#include <functional>
#include <QSet>
class AppSettings;
class MacICloudFiles;
struct SyncRetirement {bool owned=false,referenced=true,pending=true,replacementUploaded=false,conflicted=true,enabled=false;};
bool canRetire(const SyncRetirement& state);
struct SyncExchangeResult {
    QString error;bool pending=false,usageComplete=true; qint64 bytes=0;
    QStringList historyIds,wikiIds;bool history=false,boards=false;QVariantList conflicts;
};
struct SyncProgress {QSet<QString> planned,completed;};
SyncExchangeResult exchangeICloud(const QString& directory,const QString& root,const QString& device,
    const QByteArray& identity,const std::shared_ptr<std::atomic_bool>& cancelled,bool favoritesOnly=false,
    const std::shared_ptr<SyncProgress>& progress={},const std::function<void(int,int)>& report={});
QString deleteICloudData(const QString& directory,const QString& root,const QString& device,
    const QByteArray& identity,const std::shared_ptr<std::atomic_bool>& cancelled);
class ICloudSync : public QObject {
    Q_OBJECT
public:
    ICloudSync(const QString& directory,AppSettings* settings,QObject* parent=nullptr);
    ~ICloudSync() override;
    QVariantMap status() const {return current;}
    void requestEnabled(bool enabled);
    void retry();
    void authorizeAccess();
    void setScope(const QString& scope);
    void deleteCloudData();
    QVariantList conflicts() const;
    QByteArray conflictImage(const QString& id) const;
    void restoreConflict(const QString& type,const QString& id);
signals:
    void changed();
    void historyChanged(const QStringList& ids,bool boardsChanged);
    void wikiChanged(const QStringList& ids);
private:
    void run();
    void watchLocal();
    void startDeletion();
    QString directory,device;
    AppSettings* settings;
    MacICloudFiles* files;
    QTimer timer;
    QFileSystemWatcher local;
    QFutureWatcher<SyncExchangeResult> future;
    QFutureWatcher<QString> deletion;
    std::shared_ptr<SyncProgress> progress=std::make_shared<SyncProgress>();
    std::shared_ptr<std::atomic_bool> cancelled;
    QVariantMap current{{"phase","off"},{"error",""},{"pending",false},{"bytes",qint64(0)},{"usageComplete",false},{"canRetry",false}};
    mutable QVariantList currentConflicts;
    mutable bool conflictsLoaded=false;
    bool desired=false,rerun=false;
    bool deleting=false;
    int backoff=3000;
};
