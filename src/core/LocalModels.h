#pragma once
#include <QObject>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>
#include <QCryptographicHash>
#include <memory>

class LocalModels: public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(int progress READ progress NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString sizeText READ sizeText CONSTANT)
public:
    static QJsonArray bundledModels();
    explicit LocalModels(const QString& directory,const QJsonArray& models=bundledModels(),QObject* parent=nullptr);
    ~LocalModels() override;
    bool ready() const {return complete;}
    bool busy() const {return downloading;}
    int progress() const {return percent;}
    QString status() const {return message;}
    QString error() const {return problem;}
    QString sizeText() const {return QString::number(totalBytes/1e9,'f',2)+" GB";}
    QString filePath(const QString& role) const;
    bool roleReady(const QString& role) const;
    Q_INVOKABLE bool start();
    Q_INVOKABLE void cancel();
signals:
    void changed();
private:
    struct Model {QString role,sha256;QUrl url;qint64 bytes;};
    bool installed(const Model& model) const;
    void next();
    void receive();
    void stop(const QString& error);
    QString directory,message,problem;
    QList<Model> models;
    QNetworkAccessManager network;
    QNetworkReply* reply=nullptr;
    std::unique_ptr<QSaveFile> output;
    QCryptographicHash hash{QCryptographicHash::Sha256};
    qint64 totalBytes=0,completedBytes=0,receivedBytes=0;
    int index=0,percent=0;
    bool complete=false,downloading=false,valid=false;
};
