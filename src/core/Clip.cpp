#include "Clip.h"
#include <QDataStream>
#include <QIODevice>

#include <QCryptographicHash>
#include <QRegularExpression>
#include <QUrl>
#include <QTextDocument>
#include <QTextBlock>
#include <QTextFragment>

QByteArray encodeParts(const QVector<ClipPart>& parts) {
    QByteArray bytes; QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_8);
    stream << quint32(0x41494331) << parts; return bytes;
}
QVector<ClipPart> decodeParts(const QByteArray& bytes) {
    if (bytes.size() > 64 * 1024 * 1024) return {};
    QDataStream stream(bytes); stream.setVersion(QDataStream::Qt_6_8);
    quint32 magic = 0; QVector<ClipPart> parts;
    stream >> magic;
    if (magic != 0x41494331) return {};
    quint32 itemCount = 0; stream >> itemCount;
    if (itemCount > 1024) return {};
    auto lengthAllowed = [&](quint32 maximum, bool allowNull) {
        const auto position = stream.device()->pos();
        quint32 length = 0; stream >> length;
        const bool valid = stream.status() == QDataStream::Ok &&
            ((allowNull && length == 0xffffffff) ||
             (length <= maximum && length <= stream.device()->bytesAvailable()));
        stream.device()->seek(position); return valid;
    };
    for (quint32 i = 0; i < itemCount; ++i) {
        quint32 typeCount = 0; stream >> typeCount;
        if (typeCount == 0 || typeCount > 256) return {};
        ClipPart part;
        for (quint32 j = 0; j < typeCount; ++j) {
            QString type; QByteArray data;
            if (!lengthAllowed(4096, false)) return {};
            stream >> type;
            if (type.isEmpty() || part.contains(type) || !lengthAllowed(64 * 1024 * 1024, true)) return {};
            stream >> data; part.insert(type, data);
        }
        parts.append(part);
    }
    return stream.status() == QDataStream::Ok && stream.atEnd() ? parts : QVector<ClipPart>{};
}
QByteArray fingerprint(const Clip& clip) {
    return QCryptographicHash::hash(encodeParts(clip.parts), QCryptographicHash::Sha256);
}
bool captureAllowed(const QStringList& types, const QString& sourceId, const QStringList& excluded, bool ignoreConfidential, bool ignoreTransient) {
    static const QStringList privateApps = {"com.apple.Passwords", "com.agilebits.onepassword7", "com.1password.1password", "com.bitwarden.desktop", "1Password.exe", "Bitwarden.exe", "KeePass.exe", "KeePassXC.exe"};
    if (privateApps.contains(sourceId, Qt::CaseInsensitive) || excluded.contains(sourceId, Qt::CaseInsensitive)) return false;
    for (const auto& type : types)
        if ((ignoreConfidential && (type.contains("ConcealedType", Qt::CaseInsensitive) || type.contains("ExcludeClipboardContentFromMonitorProcessing", Qt::CaseInsensitive))) || (ignoreTransient && type.contains("TransientType", Qt::CaseInsensitive))) return false;
    return !types.isEmpty();
}
QString classifyText(const QString& text) {
    const auto s = text.trimmed();
    static const QRegularExpression color("^#?[0-9a-fA-F]{6}$"), letter("[a-fA-F]");
    if (color.match(s).hasMatch() && (s.startsWith('#') || letter.match(s).hasMatch())) return "color";
    QUrl url(s);
    if (url.isValid() && !url.host().isEmpty() && (url.scheme() == "https" || url.scheme() == "http")) return "link";
    return "text";
}

QString safeTextHtml(const QString& html) {
    QTextDocument document; document.setHtml(html); QString output;
    for(auto block=document.begin();block.isValid();block=block.next()) {
        output+="<p>";
        for(auto it=block.begin();!it.atEnd();++it) {
            auto fragment=it.fragment(); const auto format=fragment.charFormat();
            if(format.isImageFormat()) continue;
            QString style;
            if(format.fontWeight()>=QFont::Bold) style+="font-weight:700;";
            if(format.fontItalic()) style+="font-style:italic;";
            if(format.fontUnderline()) style+="text-decoration:underline;";
            if(format.fontStrikeOut()) style+="text-decoration:line-through;";
            output+="<span style=\""+style+"\">"+fragment.text().toHtmlEscaped()+"</span>";
        }
        output+="</p>";
    }
    return output;
}
