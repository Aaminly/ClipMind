#include "MacClipboard.h"
#include <QUrl>
QString fileDisplayUrl(const QByteArray& fileUrl) {
    auto* value=[[NSString alloc] initWithBytes:fileUrl.constData() length:fileUrl.size() encoding:NSUTF8StringEncoding];
    NSURL* url=value ? [NSURL URLWithString:value] : nil;
    NSURL* path=url.filePathURL;
    return path && path.isFileURL ? QString::fromNSString(path.absoluteString) : QString();
}
NSArray* sharingItems(const Clip& clip, QString& error) {
    error.clear(); NSMutableArray* items=[NSMutableArray array];
    for(const auto& part:clip.parts) {
        if(part.contains("public.file-url") || part.contains("text/uri-list")) {
            const auto data=part.value("text/uri-list",part.value("public.file-url"));
            bool added=false;
            for(const auto& line:data.split('\n')) {
                if(line.trimmed().isEmpty() || line.startsWith('#')) continue;
                const auto url=QUrl::fromEncoded(line.trimmed());
                if(!url.isValid() || url.isRelative()) {error="分享的地址无效"; return @[];}
                [items addObject:[NSURL URLWithString:[NSString stringWithUTF8String:url.toString(QUrl::FullyEncoded).toUtf8().constData()]]]; added=true;
            }
            if(!added) {error="没有可分享的文件"; return @[];} continue;
        }
        NSData* imageData=nil;
        for(const auto& type:{"public.png","image/png","public.tiff","image/tiff","public.jpeg","image/jpeg","com.compuserve.gif","image/gif"}) if(part.contains(type)) {
            const auto data=part.value(type); imageData=[NSData dataWithBytes:data.constData() length:data.size()]; break;
        }
        if(imageData) {NSImage* image=[[NSImage alloc] initWithData:imageData]; if(!image) {error="图片数据无法读取"; return @[];} [items addObject:image]; continue;}
        const auto rtf=part.value("text/rtf",part.value("public.rtf"));
        const auto html=part.value("text/html",part.value("public.html"));
        if(!rtf.isEmpty() || !html.isEmpty()) {
            const auto data=!rtf.isEmpty()?rtf:safeTextHtml(QString::fromUtf8(html)).toUtf8();
            NSData* bytes=[NSData dataWithBytes:data.constData() length:data.size()];
            NSAttributedString* rich=!rtf.isEmpty()?[[NSAttributedString alloc] initWithRTF:bytes documentAttributes:nil]:[[NSAttributedString alloc] initWithHTML:bytes options:@{NSCharacterEncodingDocumentOption:@(NSUTF8StringEncoding)} documentAttributes:nil];
            if(!rich) {error="富文本数据无法读取"; return @[];}
            const auto plain=part.value("text/plain",part.value("public.utf8-plain-text"));
            // Qt's safe HTML wrapper adds a paragraph terminator; preserve the clipboard's explicit text.
            if(!plain.isEmpty() && QString::fromNSString(rich.string)==QString::fromUtf8(plain)+"\n")
                rich=[rich attributedSubstringFromRange:NSMakeRange(0,rich.length-1)];
            [items addObject:rich]; continue;
        }
        const auto text=part.value("text/plain",part.value("public.utf8-plain-text"));
        if(!text.isEmpty()) {[items addObject:[[NSString alloc] initWithBytes:text.constData() length:text.size() encoding:NSUTF8StringEncoding] ?: @""]; continue;}
        error="所选内容包含系统不能分享的格式"; return @[];
    }
    if(items.count==0) error="请选择可分享的内容";
    return items;
}

NSArray<NSPasteboardItem*>* pasteboardItems(const Clip& clip, QString& error) {
    error.clear(); NSMutableArray<NSPasteboardItem*>* result=[NSMutableArray array];
    const QMap<QString,QString> aliases={{"text/plain","public.utf8-plain-text"},{"text/html","public.html"},{"text/rtf","public.rtf"},{"image/png","public.png"},{"image/tiff","public.tiff"},{"image/jpeg","public.jpeg"},{"image/gif","com.compuserve.gif"}};
    for(const auto& part:clip.parts) {
        if(part.isEmpty()) {error="剪贴板项目为空"; return @[];}
        NSPasteboardItem* item=[[NSPasteboardItem alloc] init];
        for(auto it=part.cbegin();it!=part.cend();++it) {
            auto typeName=aliases.value(it.key(),it.key());
            if(typeName.contains('/')) typeName="com.trolltech.anymime."+typeName.replace("/","--");
            NSString* type=[NSString stringWithUTF8String:typeName.toUtf8().constData()];
            if(![item setData:[NSData dataWithBytes:it.value().constData() length:it.value().size()] forType:type]) {error="系统拒绝写入剪贴板格式"; return @[];}
        }
        if(part.contains("text/uri-list")) {
            bool added=false;
            for(const auto& line:part.value("text/uri-list").split('\n')) {
                if(line.trimmed().isEmpty() || line.startsWith('#')) continue;
                const auto url=QUrl::fromEncoded(line.trimmed());
                if(!url.isValid() || url.isRelative()) {error="地址无效"; return @[];}
                NSPasteboardItem* entry=added?[[NSPasteboardItem alloc] init]:item;
                [entry setString:[NSString stringWithUTF8String:url.toString(QUrl::FullyEncoded).toUtf8().constData()] forType:url.isLocalFile()?NSPasteboardTypeFileURL:NSPasteboardTypeURL];
                [result addObject:entry]; added=true;
            }
            if(!added) {error="地址列表为空"; return @[];}
        } else [result addObject:item];
    }
    if(result.count==0) error="没有可用的剪贴板内容";
    return result;
}
