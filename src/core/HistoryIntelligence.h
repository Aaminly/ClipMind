#pragma once
#include <QObject>
#include <QVariantList>
#include <QTimer>
#include <QElapsedTimer>
#include <QProcess>
#include <QFutureWatcher>
#include <atomic>
#include <memory>
class LocalModels;
class HistoryIntelligence: public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(bool panelVisible READ panelVisible WRITE setPanelVisible NOTIFY changed)
    Q_PROPERTY(bool suspended READ suspended WRITE setSuspended NOTIFY changed)
    Q_PROPERTY(bool searching READ searching NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantList related READ related NOTIFY changed)
public:
    HistoryIntelligence(QString historyDb,QString helper,LocalModels* models,QObject* parent=nullptr);
    ~HistoryIntelligence() override;
    bool enabled() const {return active;}
    bool panelVisible() const {return visible;}
    bool suspended() const {return paused;}
    bool searching() const {return querying;}
    QString status() const {return message;}
    QVariantList related() const {return suggestions;}
    void setEnabled(bool value);
    void setPanelVisible(bool value);
    void setSuspended(bool value);
    Q_INVOKABLE void setContext(QString query,QString board={},QString kind={},bool pinned=false);
    Q_INVOKABLE void historyChanged();
signals:
    void changed();
    void resultsReady(QString query,QString board,QString kind,bool pinned,QVariantList hits);
private:
    enum Job {Idle,Pending,IndexEmbedding,Save,QueryEmbedding,Scan,Related,Validate};
    struct Context {QString query,board,kind;bool pinned=false;};
    void cancel();
    void schedule(int delay=2000);
    bool available();
    void runQuery();
    void runBackground();
    void runRelated();
    void validateRelated();
    void embed(const QStringList& texts,Job job);
    void processFinished(int code,QProcess::ExitStatus status);
    void databaseFinished();
    void fail(const QString& error);
    QString database,executable,message;
    LocalModels* models;
    bool active=true,visible=false,paused=false,querying=false,queryDue=false,relatedDirty=true,validationDue=false;
    Context context,snapshot;
    quint64 revision=0,jobRevision=0;
    Job job=Idle;
    QTimer debounce,background,deadline;
    QElapsedTimer startup;
    QProcess process;
    QByteArray output,request;
    QVariantList chunks,suggestions,cachedRelated;
    QFutureWatcher<QVariantMap> watcher;
    std::shared_ptr<std::atomic_bool> cancelled=std::make_shared<std::atomic_bool>(false);
};
