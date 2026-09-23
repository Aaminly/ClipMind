#pragma once
#include <QObject>
#include <QUrl>
#include <atomic>
#include <memory>
struct ICloudAvailability {QUrl root;QByteArray identity;bool available=false;QString error;};
struct ICloudFileState {bool downloaded=false,uploaded=false,conflicted=false; qint64 logicalBytes=-1;QString error;};
class MacICloudFiles : public QObject {
    Q_OBJECT
public:
    explicit MacICloudFiles(QObject* parent=nullptr);
    ~MacICloudFiles() override;
    ICloudAvailability probe() const;
    QByteArray authorizeAccess(QString* error);
    bool restoreAccess(const QByteArray& bookmark,QString* error);
    bool setRoot(const QUrl& root);
    void setGuard(const QByteArray& identity,const std::shared_ptr<std::atomic_bool>& cancelled);
    bool startWatching(const QUrl& root);
    void stopWatching();
    QByteArray read(const QUrl& file,qint64 maximum,QString* error);
    QList<QByteArray> readConflicts(const QUrl& file,qint64 maximum,QString* error);
    bool resolveReadConflicts(const QUrl& file,QString* error);
    bool write(const QUrl& file,const QByteArray& data,QString* error);
    bool remove(const QUrl& file,QString* error);
    bool removeSyncData(QString* error);
    ICloudFileState state(const QUrl& file) const;
    QList<QUrl> entries(const QUrl& directory,QString* error) const;
    QString deviceIdentity(QString* error) const;
private:
    QString root;
    QByteArray expectedIdentity;
    std::shared_ptr<std::atomic_bool> cancelled;
    bool mayWrite(QString* error) const;
    void* observer=nullptr;
    void* versions=nullptr;
    void* accessURL=nullptr;
signals:
    void filesChanged();
    void identityChanged();
};
