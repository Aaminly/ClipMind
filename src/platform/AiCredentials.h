#pragma once
#include <QString>
namespace AiCredentials {
    bool write(const QString& id,const QString& key);
    bool read(const QString& id,QString* key);
    bool remove(const QString& id);
}
