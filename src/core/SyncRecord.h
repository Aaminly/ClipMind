#pragma once
#include "Clip.h"
#include <QJsonObject>
#include <optional>

namespace ClipSync {
using Clock = QMap<QString,quint64>;
struct Stamp { quint64 sequence=0; QString device; Clock seen; };
struct Field { QJsonValue value; Stamp stamp; };
struct Record { QString type,id; QMap<QString,Field> fields; };
struct MergeResult { Record record; QVector<Record> conflicts; QString error; };
bool eligible(const Clip& clip);
QJsonObject encode(const Record& record);
std::optional<Record> decode(const QJsonObject& object,QString* error);
MergeResult merge(const Record& local,const Record& incoming);
Clock clock(const Record& record);
QJsonObject encodeClock(const Clock& clock);
Clock decodeClock(const QJsonObject& object);
QByteArray digest(const Record& record);
bool validId(const QString& id);
}
