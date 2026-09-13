#pragma once
#include <QJsonObject>
#include <QString>
class McpServer {
public:
    explicit McpServer(QString directory):directory(std::move(directory)) {}
    QJsonObject request(const QJsonObject& message);
private:
    QString directory;
    bool initialized=false;
};
int runMcp(const QString& directory);
