#pragma once
#include <QObject>
class AppSettings;
class HistoryModel;
class AiClient;
class DesktopBridge;
class ICloudSync;

class MacSettings final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool visible READ visible NOTIFY visibleChanged)
    Q_PROPERTY(int page READ page WRITE setPage NOTIFY pageChanged)
public:
    MacSettings(AppSettings* settings,HistoryModel* history,AiClient* ai,DesktopBridge* desktop,const QString& mcpCommand,QObject* parent=nullptr);
    ~MacSettings() override;
    bool visible() const;
    int page() const;
    void setPage(int page);
    Q_INVOKABLE void show();
    Q_INVOKABLE void hide();
    void refresh();
    void setSyncService(ICloudSync* service);
signals:
    void visibleChanged();
    void pageChanged();
private:
    void* controller=nullptr;
};
