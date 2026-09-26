#include "ClipboardFormats.h"
#include <QBuffer>
#include <QImage>
#include <QImageReader>
#include <QUrl>
#include <QTextDocument>
#include <QTextCursor>
#include <QTextDocumentFragment>
std::unique_ptr<QMimeData> portableMime(const Clip& clip) {
    auto mime=std::make_unique<QMimeData>(); QList<QUrl> urls;
    const QMap<QString,QString> aliases={{"public.utf8-plain-text","text/plain"},{"public.html","text/html"},{"public.rtf","text/rtf"},{"public.png","image/png"},{"public.tiff","image/tiff"},{"public.jpeg","image/jpeg"},{"public.gif","image/gif"}};
    if(clip.parts.size()>1) {
        bool files=true,text=true,rich=false;
        for(const auto& part:clip.parts) {
            const bool file=part.contains("public.file-url") || part.contains("text/uri-list");
            files &= file;
            if(file) text=false;
            text &= part.contains("text/plain") || part.contains("public.utf8-plain-text") || part.contains("text/html") || part.contains("public.html");
            rich |= part.contains("text/html") || part.contains("public.html");
            // RTF without an HTML representation cannot be merged losslessly by Qt.
            if((part.contains("text/rtf") || part.contains("public.rtf")) && !part.contains("text/html") && !part.contains("public.html")) text=false;
            for(auto it=part.cbegin();it!=part.cend();++it) if(aliases.value(it.key(),it.key()).startsWith("image/")) text=false;
        }
        if(!files) {
            if(!text) return {};
            QTextDocument document; QTextCursor cursor(&document); QStringList plain;
            for(const auto& part:clip.parts) {
                const auto html=part.value("text/html",part.value("public.html"));
                const auto raw=part.value("text/plain",part.value("public.utf8-plain-text"));
                if(!plain.isEmpty()) cursor.insertBlock();
                if(!html.isEmpty()) cursor.insertFragment(QTextDocumentFragment::fromHtml(QString::fromUtf8(html)));
                else cursor.insertText(QString::fromUtf8(raw));
                if(!raw.isEmpty()) plain.append(QString::fromUtf8(raw));
                else { QTextDocument fragment; fragment.setHtml(QString::fromUtf8(html)); plain.append(fragment.toPlainText()); }
            }
            mime->setText(plain.join("\n"));
            if(rich) mime->setHtml(document.toHtml());
            return mime;
        }
    }
    for(const auto& part:clip.parts) {
        for(auto it=part.cbegin();it!=part.cend();++it) {
            if(!mime->hasFormat(it.key())) mime->setData(it.key(),it.value());
            const auto type=aliases.value(it.key(),it.key());
            if(!mime->hasFormat(type)) mime->setData(type,it.value());
            if(it.key()=="public.file-url") {auto url=QUrl::fromEncoded(it.value()); if(url.isLocalFile() && !urls.contains(url)) urls.append(url);}
            if(it.key()=="text/uri-list") for(const auto& line:it.value().split('\n')) {auto url=QUrl::fromEncoded(line.trimmed()); if(url.isValid() && !url.isEmpty() && !line.startsWith('#') && !urls.contains(url)) urls.append(url);}
        }
    }
    if(!urls.isEmpty()) mime->setUrls(urls);
    if(!clip.text.isEmpty() && clip.kind!="image" && !mime->hasText() && urls.isEmpty()) mime->setText(clip.text);
    for(const auto& type:{"image/png","image/tiff","image/jpeg","image/gif"}) {
        if(!mime->hasFormat(type)) continue;
        auto image=QImage::fromData(mime->data(type)); if(!image.isNull()) {mime->setImageData(image); break;}
    }
    return mime;
}
Clip fromMime(const QMimeData& mime) {
    Clip c; ClipPart part; qint64 size=0;
    for(const auto& format:mime.formats()) {auto data=mime.data(format); size+=data.size(); if(size>64*1024*1024) return {}; if(!data.isEmpty()) part.insert(format,data);}
    if(mime.hasImage() && !part.contains("image/png")) {
        auto image=qvariant_cast<QImage>(mime.imageData()); QByteArray png; QBuffer buffer(&png); buffer.open(QIODevice::WriteOnly);
        if(!image.isNull() && image.save(&buffer,"PNG")) {size+=png.size(); if(size>64*1024*1024) return {}; part["image/png"]=png;}
    }
    c.text=mime.text(); c.kind=mime.hasUrls()?"file":mime.hasImage()?"image":classifyText(c.text);
    c.title=c.text.simplified().left(100); if(c.title.isEmpty()) c.title=c.kind=="image"?"图片":"文件 / 数据";
    if(!part.isEmpty()) c.parts={part}; return c;
}

QImage clipboardPreview(const Clip& clip,const QSize& requested,QSize* originalSize) {
    auto read=[&](QImageReader& reader) {
        reader.setAutoTransform(true); const auto size=reader.size();
        if(!size.isValid() || size.width()>32768 || size.height()>32768) return QImage();
        if(originalSize) *originalSize=size;
        const auto bound=requested.isValid()?requested:QSize(480,320);
        if(size.width()>bound.width() || size.height()>bound.height()) reader.setScaledSize(size.scaled(bound,Qt::KeepAspectRatio));
        return reader.read();
    };
    for(const auto& part:clip.parts) for(const auto& type:{"public.png","public.tiff","public.jpeg","public.gif","image/png","image/tiff","image/jpeg","image/gif"}) {
        if(!part.contains(type)) continue;
        QByteArray bytes=part[type]; QBuffer buffer(&bytes); buffer.open(QIODevice::ReadOnly); QImageReader reader(&buffer);
        auto image=read(reader); if(!image.isNull()) return image;
    }
    if(clip.kind=="file" && clip.parts.size()==1) {
        const auto& part=clip.parts.first(); QList<QUrl> urls;
        for(const auto& line:part.value("text/uri-list",part.value("public.file-url")).split('\n')) {
            const auto value=line.trimmed(); if(value.isEmpty() || value.startsWith('#')) continue;
            urls.append(QUrl::fromEncoded(value));
        }
        const auto reference=urls.size()==1 && urls.first().toLocalFile().startsWith("/.file/id=");
        const auto url=reference ? QUrl(clip.text) : urls.size()==1 ? urls.first() : QUrl();
        if(url.isLocalFile() && url.host().isEmpty()) {
            QImageReader reader(url.toLocalFile()); return read(reader);
        }
    }
    return {};
}
