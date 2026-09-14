#pragma once
#include <QObject>
#include <QVariantList>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>

class AiClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString endpoint READ endpoint NOTIFY configurationChanged)
    Q_PROPERTY(QString model READ model NOTIFY configurationChanged)
    Q_PROPERTY(bool hasKey READ hasKey NOTIFY configurationChanged)
    Q_PROPERTY(QVariantList instructions READ instructions NOTIFY configurationChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString result READ result NOTIFY changed)
public:
    explicit AiClient(const QString& path,QObject* parent=nullptr);
    ~AiClient() override;
    QString endpoint() const {return config.value("endpoint").toString();}
    QString model() const {return config.value("model").toString();}
    bool hasKey() const {return !config.value("credential").toString().isEmpty();}
    QVariantList instructions() const;
    bool busy() const {return reply!=nullptr;}
    QString error() const {return message;}
    QString result() const {return output;}
    Q_INVOKABLE bool saveConfiguration(const QString& endpoint,const QString& model,const QString& key);
    Q_INVOKABLE bool clearKey();
    Q_INVOKABLE bool saveInstruction(const QString& name,const QString& prompt);
    Q_INVOKABLE bool removeInstruction(const QString& id);
    Q_INVOKABLE bool generate(const QVariantList& sources,const QString& instruction);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reset();
signals:
    void changed();
    void resultReady(const QString& text);
    void configurationChanged();
private:
    bool fail(const QString& error);
    bool persist(const QJsonObject& next);
    void stop(const QString& error);
    QString path,message,output;
    QJsonObject config;
    QNetworkAccessManager network;
    QNetworkReply* reply=nullptr;
    QTimer deadline;
    QByteArray response;
};
