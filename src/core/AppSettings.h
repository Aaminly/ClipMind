#pragma once
#include <QObject>
#include <QVariantMap>
#include <QSettings>
class AppSettings : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap values READ values NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    explicit AppSettings(const QString& path,QObject* parent=nullptr);
    QVariantMap values() const { return current; }
    QString error() const { return message; }
    Q_INVOKABLE bool setValue(const QString& key,const QVariant& value);
    Q_INVOKABLE bool setExcludedApps(const QStringList& apps) {return setValue("excludedApps",apps);}
    Q_INVOKABLE bool setValues(const QVariantMap& values);
    Q_INVOKABLE QVariantMap shortcutDefaults() const;
    Q_INVOKABLE QString shortcutSettingsConflict(const QVariantMap& changes) const;
    Q_INVOKABLE QString keySequence(int key,int modifiers) const;
    Q_INVOKABLE QString shortcutLabel(const QString& sequence) const;
    Q_INVOKABLE QString shortcutConflict(const QString& sequence,const QString& setting) const;
    static QString validateShortcut(const QString& sequence);
signals:
    void changed();
private:
    QString settingsPath;
    QVariantMap current;
    QString message;
};
