#pragma once
#include <QByteArray>
#include <QMap>
#include <QString>
#include <QVector>

using ClipPart = QMap<QString, QByteArray>;
struct Clip {
    QString id, title, text, source, sourceId, kind, boardId;
    qint64 created = 0;
    qint64 sizeBytes = 0;
    bool pinned = false;
    QVector<ClipPart> parts;
};
QByteArray encodeParts(const QVector<ClipPart>& parts);
QVector<ClipPart> decodeParts(const QByteArray& bytes);
QByteArray fingerprint(const Clip& clip);
bool captureAllowed(const QStringList& types, const QString& sourceId, const QStringList& excluded = {}, bool ignoreConfidential = true, bool ignoreTransient = true);
QString classifyText(const QString& text);

QString safeTextHtml(const QString& html);
