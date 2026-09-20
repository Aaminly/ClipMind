#include "SyncRecord.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUrl>
#include <limits>

namespace ClipSync {
bool validId(const QString& id) {
    static const QRegularExpression pattern("^[A-Za-z0-9_-]{1,128}$");
    return pattern.match(id).hasMatch();
}
bool eligible(const Clip& clip) {
    if(clip.kind=="file" || clip.kind=="data" || clip.parts.isEmpty()) return false;
    bool supported=false;
    for(const auto& part:clip.parts) for(auto it=part.begin();it!=part.end();++it) {
        const auto type=it.key().toLower();
        if(type.contains("file-url") || type.contains("filepromise") || type.contains("file-promise") || type.contains("promised") || type.contains("filenames") || type.contains("bookmark")) return false;
        if(type=="text/uri-list" || type=="public.url") {
            for(const auto& line:it.value().split('\n')) {
                if(line.trimmed().isEmpty() || line.startsWith('#')) continue;
                const auto url=QUrl::fromEncoded(line.trimmed());
                if(!url.isValid() || !QStringList{"https","http","mailto"}.contains(url.scheme())) return false;
            }
            supported=true;continue;
        }
        const bool known=QStringList{"text/plain","public.utf8-plain-text","public.utf16-plain-text","text/html","public.html","text/rtf","public.rtf","image/png","public.png","image/tiff","public.tiff","image/jpeg","public.jpeg","image/gif","public.gif","com.compuserve.gif"}.contains(type);
        if(!known)return false;
        supported=true;
    }
    return supported;
}
QJsonObject encodeClock(const Clock& value) {
    QJsonObject object;for(auto it=value.begin();it!=value.end();++it) object[it.key()]=QString::number(it.value());return object;
}
Clock decodeClock(const QJsonObject& object) {
    Clock result;for(auto it=object.begin();it!=object.end();++it) result[it.key()]=it.value().toString().toULongLong();return result;
}
QJsonObject encode(const Record& record) {
    QJsonObject fields;
    for(auto it=record.fields.begin();it!=record.fields.end();++it) {
        const auto& f=it.value();fields[it.key()]=QJsonObject{{"value",f.value},{"sequence",QString::number(f.stamp.sequence)},{"device",f.stamp.device},{"seen",encodeClock(f.stamp.seen)}};
    }
    return {{"schema",1},{"type",record.type},{"id",record.id},{"fields",fields}};
}
std::optional<Record> decode(const QJsonObject& object,QString* error) {
    auto fail=[&](const QString& message)->std::optional<Record>{if(error)*error=message;return {};};
    if(error)error->clear();
    Record record;record.type=object["type"].toString();record.id=object["id"].toString();
    if(object["schema"]!=1 || !QStringList{"clip","board","wiki","revision"}.contains(record.type) || !validId(record.id) || !object["fields"].isObject()) return fail("不支持或损坏的同步记录");
    const auto fields=object["fields"].toObject();if(fields.isEmpty() || fields.size()>16) return fail("同步字段数量无效");
    for(auto it=fields.begin();it!=fields.end();++it) {
        if(!QStringList{"title","content","membership","created","source","deleted","position","color","page"}.contains(it.key()) || !it.value().isObject()) return fail("未知同步字段");
        const auto obj=it.value().toObject();bool ok=false;const auto seq=obj["sequence"].toString().toULongLong(&ok);
        if(!ok || !seq || seq>=quint64(std::numeric_limits<qint64>::max()) || !validId(obj["device"].toString()) || !obj.contains("value") || !obj["seen"].isObject() || obj["seen"].toObject().size()>1024) return fail("同步版本无效");
        const auto seen=obj["seen"].toObject();
        for(auto c=seen.begin();c!=seen.end();++c) {bool valid=false;auto n=c.value().toString().toULongLong(&valid);if(!validId(c.key()) || !valid || n>=quint64(std::numeric_limits<qint64>::max()))return fail("同步因果版本无效");}
        if(it.key()=="deleted" && !obj["value"].isBool())return fail("删除状态无效");
        record.fields[it.key()]={obj["value"],{seq,obj["device"].toString(),decodeClock(seen)}};
    }
    return record;
}
Clock clock(const Record& record) {
    Clock result;for(const auto& field:record.fields) {
        result[field.stamp.device]=qMax(result.value(field.stamp.device),field.stamp.sequence);
        for(auto it=field.stamp.seen.begin();it!=field.stamp.seen.end();++it) result[it.key()]=qMax(result.value(it.key()),it.value());
    }return result;
}
QByteArray digest(const Record& record) {return QCryptographicHash::hash(QJsonDocument(encode(record)).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256);}
MergeResult merge(const Record& local,const Record& incoming) {
    if(local.id.isEmpty())return {incoming,{},{}};
    if(local.id!=incoming.id || local.type!=incoming.type)return {{},{},"同步记录身份不匹配"};
    MergeResult result{local,{},{}};
    for(auto it=incoming.fields.begin();it!=incoming.fields.end();++it) {
        if(!result.record.fields.contains(it.key())) {result.record.fields[it.key()]=it.value();continue;}
        auto& a=result.record.fields[it.key()];const auto b=it.value();
        if(a.stamp.device==b.stamp.device && a.stamp.sequence==b.stamp.sequence) {
            if(a.value!=b.value)result.error="同一同步版本包含不同内容";
            continue;
        }
        const bool after=b.stamp.seen.value(a.stamp.device)>=a.stamp.sequence || (a.stamp.device==b.stamp.device && b.stamp.sequence>a.stamp.sequence);
        const bool before=a.stamp.seen.value(b.stamp.device)>=b.stamp.sequence || (a.stamp.device==b.stamp.device && a.stamp.sequence>b.stamp.sequence);
        bool choose=after || (!before && std::pair(b.stamp.sequence,b.stamp.device)>std::pair(a.stamp.sequence,a.stamp.device));
        if(!after && !before && a.value!=b.value) {
            if(it.key()=="deleted")choose=b.value.toBool(); // Concurrent delete wins over restore.
            if(it.key()=="content") {
                auto losing=choose?local:incoming;
                const auto& stamp=choose?a.stamp:b.stamp;
                const auto key=local.type+"/"+local.id+"/"+stamp.device+"/"+QString::number(stamp.sequence);
                losing.id="conflict-"+QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(),QCryptographicHash::Sha256).toHex());
                result.conflicts.append(losing);
            }
        }
        if(choose)a=b;
    }
    return result;
}
}
