#pragma once
#include "WikiStore.h"
#include "LocalModels.h"
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QJsonObject>
#include <QFutureWatcher>
#include <atomic>
#include <memory>

class LocalWiki : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(LocalModels* models READ modelDownloads CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QVariantList pages READ pages NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList hits READ hits NOTIFY changed)
    Q_PROPERTY(QVariantMap draft READ draft NOTIFY draftChanged)
    Q_PROPERTY(QString preferences READ preferences NOTIFY libraryChanged)
public:
    LocalWiki(const QString& path,const QString& executable,LocalModels* models,QObject* parent=nullptr);
    ~LocalWiki() override;
    bool ready() const;
    LocalModels* modelDownloads() const {return models;}
    bool busy() const {return phase!=Idle;}
    QString status() const {return message;}
    QString error() const {return problem;}
    QVariantList pages() const {return store.pages();}
    QVariantList hits() const {return matches;}
    QVariantMap draft() const {return currentDraft;}
    QString preferences() const {return store.preferences();}
    Q_INVOKABLE bool collect(const QVariantList& sources);
    Q_INVOKABLE bool loadPage(const QString& id);
    Q_INVOKABLE QVariantList revisions(const QString& id) const {return store.revisions(id);}
    Q_INVOKABLE bool restoreRevision(const QString& id,int revision);
    Q_INVOKABLE bool generate(const QString& title,const QString& body);
    Q_INVOKABLE bool saveDraft(const QString& title,const QString& body);
    Q_INVOKABLE bool savePreferences(const QString& text);
    Q_INVOKABLE bool search(const QString& question,bool answer=false);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void discard();
    Q_INVOKABLE bool removePage(const QString& id);
    void refreshFromSync(const QStringList& ids);
signals:
    void changed(); void libraryChanged(); void draftChanged();
private:
    enum Phase {Idle,Indexing,QueryEmbedding,Searching,Generating};
    bool fail(const QString& text);
    bool available();
    void start(const QString& model,const QJsonObject& request);
    void finished(int code,QProcess::ExitStatus status);
    void indexNext();
    void retrieve(const QVariantList& vector);
    void answer();
    QString systemPrompt() const;
    WikiStore store;
    QString database,executable,message,problem,question;
    LocalModels* models;
    QVariantMap currentDraft;
    QVariantList incoming,matches,indexQueue,indexChunks;
    int indexed=0;
    bool wantsAnswer=false,cancelled=false;
    Phase phase=Idle;
    QProcess worker;
    QTimer deadline;
    QByteArray output,requestBytes;
    QFutureWatcher<QVariantMap> searchWatcher;
    std::shared_ptr<std::atomic_bool> searchCancelled=std::make_shared<std::atomic_bool>(false);
    const QString embeddingModel="qwen3-embedding-0.6b-q8-370f27d7";
};
