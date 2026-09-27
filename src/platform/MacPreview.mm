#include "DesktopBridge.h"
#include "MacClipboard.h"
#include "core/ClipboardFormats.h"
#include <QWindow>
#include <QGuiApplication>
#include <QPointer>
#include <QBuffer>
#include <QMimeData>
#include <QUrl>
#include <QTransform>
#import <QuickLookUI/QuickLookUI.h>

static NSString* ns(const QString& value) { return value.toNSString(); }
@interface ClipboardImageCanvas : NSClipView
@end
@implementation ClipboardImageCanvas
- (NSRect)constrainBoundsRect:(NSRect)bounds {
    bounds=[super constrainBoundsRect:bounds];NSSize size=self.documentView.frame.size;
    if(size.width<bounds.size.width) bounds.origin.x=(size.width-bounds.size.width)/2;
    if(size.height<bounds.size.height) bounds.origin.y=(size.height-bounds.size.height)/2;
    return bounds;
}
- (void)drawRect:(NSRect)dirty {
    BOOL dark=[[self.effectiveAppearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameDarkAqua,NSAppearanceNameAqua]] isEqualToString:NSAppearanceNameDarkAqua];
    static NSColor* lightPattern=nil;static NSColor* darkPattern=nil;
    NSColor* pattern=dark?darkPattern:lightPattern;
    if(!pattern) {
        NSImage* image=[NSImage imageWithSize:NSMakeSize(16,16) flipped:NO drawingHandler:^BOOL(NSRect rect) {
            [[NSColor colorWithWhite:dark?0.17:0.91 alpha:1] setFill];NSRectFill(rect);
            [[NSColor colorWithWhite:dark?0.20:0.95 alpha:1] setFill];NSRectFill(NSMakeRect(0,0,8,8));NSRectFill(NSMakeRect(8,8,8,8));return YES;
        }];
        pattern=[NSColor colorWithPatternImage:image];if(dark)darkPattern=pattern;else lightPattern=pattern;
    }
    [pattern setFill];NSRectFill(dirty);
}
@end

@interface ClipboardPreview : NSViewController <NSPopoverDelegate>
@property(nonatomic) NSPopover* popover;
@property(nonatomic,weak) NSView* anchor;
@property(nonatomic) NSScrollView* scroll;
@property(nonatomic) NSTextField* heading;
@property(nonatomic) NSTextField* footer;
@property(nonatomic) NSTextField* fileSize;
@property(nonatomic) QLPreviewView* quickLook;
@property(nonatomic) NSSharingServicePicker* sharing;
@property(nonatomic) id keyMonitor;
@property(nonatomic,assign) DesktopBridge* bridge;
@property(nonatomic,copy) NSString* clipId;
@property(nonatomic) NSArray* shareItems;
@property(nonatomic) NSMenu* boards;
@end
@implementation ClipboardPreview
- (void)loadView {
    self.view=[[NSView alloc] initWithFrame:NSMakeRect(0,0,600,400)];
    self.view.accessibilityRole=NSAccessibilityPopoverRole;self.view.accessibilityLabel=@"内容预览";
    self.popover=[NSPopover new];self.popover.contentViewController=self;
    self.popover.behavior=NSPopoverBehaviorApplicationDefined;self.popover.delegate=self;
    self.popover.animates=YES;
    self.heading=[NSTextField labelWithString:@""];self.heading.frame=NSMakeRect(38,366,400,22);
    self.heading.autoresizingMask=NSViewWidthSizable|NSViewMinYMargin;
    self.heading.font=[NSFont systemFontOfSize:13 weight:NSFontWeightMedium];[self.view addSubview:self.heading];
    NSArray* symbols=@[@"xmark",@"pin",@"square.and.arrow.up",@"pencil"];
    NSArray* labels=@[@"关闭",@"固定",@"分享",@"编辑"];
    for(NSUInteger i=0;i<symbols.count;i++) {
        NSButton* button=[NSButton buttonWithImage:[NSImage imageWithSystemSymbolName:symbols[i] accessibilityDescription:labels[i]] target:self action:@selector(action:)];
        button.tag=i;button.bordered=NO;button.accessibilityLabel=labels[i];
        button.frame=NSMakeRect(i==0?6:600-32*(4-i),366,28,24);
        button.autoresizingMask=NSViewMinYMargin|(i==0?NSViewMaxXMargin:NSViewMinXMargin);
        [self.view addSubview:button];
    }
    self.scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(6,30,588,330)];
    self.scroll.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
    self.scroll.drawsBackground=NO;self.scroll.hasVerticalScroller=YES;self.scroll.hasHorizontalScroller=YES;
    self.scroll.autohidesScrollers=YES;[self.view addSubview:self.scroll];
    self.footer=[NSTextField labelWithString:@""];self.footer.frame=NSMakeRect(12,7,576,17);
    self.footer.autoresizingMask=NSViewWidthSizable;self.footer.font=[NSFont systemFontOfSize:11];
    self.footer.textColor=NSColor.secondaryLabelColor;self.footer.lineBreakMode=NSLineBreakByTruncatingMiddle;[self.view addSubview:self.footer];
    self.fileSize=[NSTextField labelWithString:@""];self.fileSize.frame=NSMakeRect(480,7,108,17);
    self.fileSize.autoresizingMask=NSViewMinXMargin;self.fileSize.alignment=NSTextAlignmentRight;
    self.fileSize.font=[NSFont systemFontOfSize:11];self.fileSize.textColor=NSColor.secondaryLabelColor;
    [self.view addSubview:self.fileSize];
}
- (void)action:(NSButton*)sender {
    if(!self.bridge) return;
    if(sender.tag==0) {self.bridge->closePreview();return;}
    if(sender.tag==1) { [self.boards popUpMenuPositioningItem:nil atLocation:NSMakePoint(0,0) inView:sender];return; }
    if(sender.tag==2) {
        self.sharing=[[NSSharingServicePicker alloc] initWithItems:self.shareItems];
        [self.sharing showRelativeToRect:sender.bounds ofView:sender preferredEdge:NSRectEdgeMinY];return;
    }
    emit self.bridge->previewAction(QString::fromNSString(self.clipId),"edit");
}
- (void)boardAction:(NSMenuItem*)sender {
    if(self.bridge) emit self.bridge->previewAction(QString::fromNSString(self.clipId),QString::fromNSString(sender.representedObject));
}
- (void)popoverWillClose:(NSNotification*)notification {
    if(self.bridge) emit self.bridge->previewClosed();
}
- (void)popoverDidClose:(NSNotification*)notification {
    if(self.keyMonitor) {[NSEvent removeMonitor:self.keyMonitor];self.keyMonitor=nil;}
    [self.quickLook close];[self.quickLook removeFromSuperview];self.quickLook=nil;self.scroll.documentView=nil;self.shareItems=nil;
}
@end

bool DesktopBridge::showPreview(const Clip& clip,QWindow* window,const QRectF& rect,bool dark,const QVariantList& boards) {
    if(!window || clip.id.isEmpty() || clip.parts.isEmpty() || QGuiApplication::platformName()!="cocoa") return false;
    ClipboardPreview* controller=(__bridge ClipboardPreview*)previewNative;
    if(!controller) {
        controller=[ClipboardPreview new];controller.bridge=this;[controller view];
        previewNative=(__bridge_retained void*)controller;
    }
    [controller.quickLook close];[controller.quickLook removeFromSuperview];controller.quickLook=nil;
    controller.scroll.hidden=NO;
    NSView* anchor=(__bridge NSView*)reinterpret_cast<void*>(window->winId());
    controller.anchor=anchor;controller.clipId=ns(clip.id);
    const auto itemSize=DesktopBridge::itemSizeText(clip);
    controller.fileSize.stringValue=ns(itemSize);
    controller.footer.frame=NSMakeRect(12,7,controller.view.bounds.size.width-(itemSize.isEmpty()?24:132),17);
    controller.scroll.magnification=1;controller.scroll.allowsMagnification=NO;
    controller.scroll.contentView=[[NSClipView alloc] initWithFrame:controller.scroll.contentView.frame];controller.scroll.contentView.drawsBackground=NO;
    controller.view.appearance=[NSAppearance appearanceNamed:dark?NSAppearanceNameDarkAqua:NSAppearanceNameAqua];
    controller.boards=[NSMenu new];
    for(const auto& entry:boards) {
        auto board=entry.toMap();NSMenuItem* item=[controller.boards addItemWithTitle:ns(board.value("name").toString()) action:@selector(boardAction:) keyEquivalent:@""];
        item.target=controller;item.representedObject=ns("board:"+board.value("id").toString());
        item.state=clip.boardId==board.value("id").toString()?NSControlStateValueOn:NSControlStateValueOff;
    }
    NSMenuItem* create=[controller.boards addItemWithTitle:@"创建收藏夹…" action:@selector(boardAction:) keyEquivalent:@""];
    create.target=controller;create.representedObject=@"createBoard";
    QString shareError;controller.shareItems=sharingItems(clip,shareError);
    std::unique_ptr<QMimeData> mime;
    NSSize size=NSMakeSize(600,400);
    NSView* document=nil;
    // The existing bounded decoder also handles a single local image file.
    QSize originalSize;QImage image=clipboardPreview(clip,QSize(4096,4096),&originalSize);
    if(!image.isNull()) {
        QByteArray bytes;QBuffer buffer(&bytes);buffer.open(QIODevice::WriteOnly);image.save(&buffer,"PNG");
        NSImage* picture=[[NSImage alloc] initWithData:[NSData dataWithBytes:bytes.constData() length:bytes.size()]];
        const CGFloat scale=anchor.window.backingScaleFactor;
        NSSize imageSize=NSMakeSize(originalSize.width()/scale,originalSize.height()/scale);
        NSImageView* view=[[NSImageView alloc] initWithFrame:NSMakeRect(0,0,imageSize.width,imageSize.height)];
        view.image=picture;view.imageScaling=NSImageScaleProportionallyUpOrDown;view.accessibilityLabel=@"图片预览";
        controller.scroll.contentView=[[ClipboardImageCanvas alloc] initWithFrame:controller.scroll.contentView.frame];
        document=view;size=NSMakeSize(qBound(360.0,imageSize.width+12,1280.0),qBound(180.0,imageSize.height+70,760.0));
        controller.heading.stringValue=@"图片";
        controller.footer.stringValue=[NSString stringWithFormat:@"%d × %d",originalSize.width(),originalSize.height()];
        controller.scroll.allowsMagnification=YES;controller.scroll.minMagnification=0.25;controller.scroll.maxMagnification=4;
    } else if((mime=portableMime(clip)) && (mime->urls().size()==1 || clip.kind=="link")) {
        QUrl url=mime->urls().size()==1?mime->urls().first():QUrl(clip.text.trimmed());
        if(clip.kind=="file" && clip.parts.size()==1) {
            const auto resolved=fileDisplayUrl(clip.parts.first().value("public.file-url"));
            if(!resolved.isEmpty()) url=QUrl(resolved);
        }
        if(url.isLocalFile() || url.scheme()=="https" || url.scheme()=="http") {
            controller.quickLook=[[QLPreviewView alloc] initWithFrame:NSMakeRect(0,0,588,330) style:QLPreviewViewStyleNormal];
            controller.quickLook.previewItem=url.toNSURL();controller.quickLook.autostarts=NO;
            document=controller.quickLook;size=NSMakeSize(760,240);
            const auto name=url.fileName().startsWith("id=")?QStringLiteral("文件"):url.fileName();
            controller.heading.stringValue=ns(clip.kind=="file"?name:QStringLiteral("链接"));
            controller.footer.stringValue=ns(clip.kind=="file"?name:url.host());
        }
    }
    if(!document) {
        auto* text=[[NSTextView alloc] initWithFrame:NSMakeRect(0,0,588,330)];
        text.editable=NO;text.selectable=YES;text.drawsBackground=NO;text.textContainerInset=NSMakeSize(12,12);
        text.font=[NSFont systemFontOfSize:14];text.textColor=NSColor.labelColor;
        text.verticallyResizable=YES;text.horizontallyResizable=NO;text.autoresizingMask=NSViewWidthSizable;
        text.textContainer.widthTracksTextView=YES;
        if(controller.shareItems.count==1 && [controller.shareItems[0] isKindOfClass:NSAttributedString.class])
            [text.textStorage setAttributedString:controller.shareItems[0]];
        else text.string=ns(clip.text);
        // Preview uses the surface theme; original attributed clipboard data stays unchanged.
        text.textColor=NSColor.labelColor;
        [text.textStorage removeAttribute:NSBackgroundColorAttributeName range:NSMakeRange(0,text.textStorage.length)];
        document=text;controller.heading.stringValue=clip.kind=="file"?@"文件":@"文本";
        NSArray* words=[text.string componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        NSUInteger wordCount=0;for(NSString* word in words) if(word.length) wordCount++;
        controller.footer.stringValue=[NSString stringWithFormat:@"%lu 个字符 · %lu 单词 · %lu 行",text.string.length,wordCount,[text.string componentsSeparatedByString:@"\n"].count];
    }
    for(NSView* child in controller.view.subviews) if([child isKindOfClass:NSButton.class]) {
        NSButton* button=(NSButton*)child;
        if(button.tag==2) button.enabled=controller.shareItems.count>0;
        if(button.tag==3) button.enabled=!image.isNull() || clip.kind=="text" || clip.kind=="link" || clip.kind=="color";
    }
    size.width=MIN(size.width,anchor.window.screen.visibleFrame.size.width-32);
    size.height=MIN(size.height,anchor.window.screen.visibleFrame.size.height-100);
    controller.popover.contentSize=size;
    if(controller.quickLook) {
        controller.scroll.documentView=nil;controller.scroll.hidden=YES;
        controller.quickLook.frame=NSMakeRect(6,30,controller.view.bounds.size.width-12,controller.view.bounds.size.height-70);
        controller.quickLook.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
        [controller.view addSubview:controller.quickLook];
    } else controller.scroll.documentView=document;
    NSRect target=NSMakeRect(rect.x(),anchor.isFlipped?rect.y():anchor.bounds.size.height-rect.y(),rect.width(),1);
    if(controller.popover.shown) {controller.popover.positioningRect=target;}
    else [controller.popover showRelativeToRect:target ofView:anchor preferredEdge:anchor.isFlipped?NSRectEdgeMinY:NSRectEdgeMaxY];
    // Native focus makes selectable content and accessibility available; navigation is routed to the shelf.
    [controller.view.window makeKeyWindow];
    if(!controller.keyMonitor) {
        __weak ClipboardPreview* weak=controller;
        controller.keyMonitor=[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent*(NSEvent* event) {
            ClipboardPreview* preview=weak;
            if(!preview.popover.shown || !preview.bridge) return event;
            if(event.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption)) return event;
            if(event.keyCode==49 || event.keyCode==53) {preview.bridge->closePreview();return nil;}
            if(event.keyCode==123 || event.keyCode==124) {emit preview.bridge->previewNavigate(event.keyCode==123?-1:1);return nil;}
            return event;
        }];
    }
    return true;
}
bool DesktopBridge::nativePreviewActive() const {return NSApp.active && previewVisible();}
bool DesktopBridge::previewVisible() const {return [(__bridge ClipboardPreview*)previewNative popover].shown;}
bool DesktopBridge::previewContains(const QPoint& position) const {
    ClipboardPreview* controller=(__bridge ClipboardPreview*)previewNative;
    NSWindow* window=controller.view.window;
    if(!controller.popover.shown || !window) return false;
    auto contains=[&](auto&& self,NSWindow* candidate)->bool {
        NSRect frame=candidate.frame;
        if(QRectF(frame.origin.x,NSMaxY(NSScreen.screens.firstObject.frame)-NSMaxY(frame),frame.size.width,frame.size.height).contains(position)) return true;
        for(NSWindow* child in candidate.childWindows) if(self(self,child)) return true;
        return false;
    };
    return contains(contains,window);
}
void DesktopBridge::closePreview() {
    NSPopover* popover=[(__bridge ClipboardPreview*)previewNative popover];
    // Finish closing before another click/Space can reopen this same popover.
    const BOOL animates=popover.animates;
    popover.animates=NO;
    [popover close];
    popover.animates=animates;
}
void DesktopBridge::destroyPreview() {
    ClipboardPreview* controller=(__bridge_transfer ClipboardPreview*)previewNative;previewNative=nullptr;
    [controller.popover close];controller.bridge=nullptr;
    controller.popover.contentViewController=nil;controller.popover=nil;
    NSWindowController* editor=(__bridge_transfer NSWindowController*)previewEditorNative;previewEditorNative=nullptr;
    [editor.window close];
}

@interface ClipboardImageEditor : NSWindowController <NSWindowDelegate> {
    QImage image;
    QSize originalSize;
    int turns;
}
@property(nonatomic,assign) DesktopBridge* bridge;
@property(nonatomic,copy) NSString* clipId;
@property(nonatomic) NSImageView* picture;
@property(nonatomic) NSTextField* footer;
- (void)loadImage:(const QImage&)value size:(QSize)size;
@end
@implementation ClipboardImageEditor
- (instancetype)init {
    NSPanel* panel=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,800,500) styleMask:NSWindowStyleMaskBorderless|NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
    self=[super initWithWindow:panel];if(!self)return nil;
    panel.floatingPanel=YES;panel.level=NSFloatingWindowLevel;panel.movableByWindowBackground=YES;panel.delegate=self;
    panel.opaque=NO;panel.backgroundColor=NSColor.clearColor;panel.hasShadow=YES;
    NSVisualEffectView* material=[[NSVisualEffectView alloc] initWithFrame:NSMakeRect(0,0,800,500)];
    material.material=NSVisualEffectMaterialPopover;material.state=NSVisualEffectStateActive;material.blendingMode=NSVisualEffectBlendingModeBehindWindow;
    material.wantsLayer=YES;material.layer.cornerRadius=14;material.layer.masksToBounds=YES;panel.contentView=material;
    NSButton* cancel=[NSButton buttonWithTitle:@"取消" target:self action:@selector(cancel:)];cancel.frame=NSMakeRect(8,466,54,26);cancel.autoresizingMask=NSViewMinYMargin;cancel.keyEquivalent=@"\e";[material addSubview:cancel];
    NSButton* save=[NSButton buttonWithTitle:@"保存" target:self action:@selector(save:)];save.frame=NSMakeRect(738,466,54,26);save.autoresizingMask=NSViewMinXMargin|NSViewMinYMargin;save.keyEquivalent=@"s";save.keyEquivalentModifierMask=NSEventModifierFlagCommand;[material addSubview:save];
    for(int i=0;i<2;i++) {
        NSButton* rotate=[NSButton buttonWithImage:[NSImage imageWithSystemSymbolName:i?@"rotate.right":@"rotate.left" accessibilityDescription:i?@"向右旋转":@"向左旋转"] target:self action:@selector(rotate:)];
        rotate.tag=i?1:-1;rotate.frame=NSMakeRect(368+i*36,466,28,26);rotate.bordered=NO;rotate.autoresizingMask=NSViewMinXMargin|NSViewMaxXMargin|NSViewMinYMargin;
        rotate.keyEquivalent=i?@"r":@"l";rotate.keyEquivalentModifierMask=NSEventModifierFlagCommand;[material addSubview:rotate];
    }
    NSScrollView* scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(6,30,788,430)];scroll.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
    scroll.contentView=[[ClipboardImageCanvas alloc] initWithFrame:scroll.contentView.frame];
    scroll.drawsBackground=NO;scroll.hasHorizontalScroller=YES;scroll.hasVerticalScroller=YES;scroll.autohidesScrollers=YES;
    scroll.allowsMagnification=YES;scroll.minMagnification=0.25;scroll.maxMagnification=4;[material addSubview:scroll];
    self.picture=[NSImageView new];self.picture.imageScaling=NSImageScaleProportionallyUpOrDown;scroll.documentView=self.picture;
    self.footer=[NSTextField labelWithString:@""];self.footer.frame=NSMakeRect(12,7,750,17);self.footer.font=[NSFont systemFontOfSize:11];self.footer.textColor=NSColor.secondaryLabelColor;[material addSubview:self.footer];
    [panel center];return self;
}
- (void)loadImage:(const QImage&)value size:(QSize)size {image=value;originalSize=size;turns=0;[self render];}
- (void)render {
    auto rotated=image.transformed(QTransform().rotate(turns*90));QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);rotated.save(&buffer,"PNG");
    self.picture.image=[[NSImage alloc] initWithData:[NSData dataWithBytes:png.constData() length:png.size()]];
    auto size=turns%2?originalSize.transposed():originalSize;const auto scale=self.window.backingScaleFactor;
    self.picture.frame=NSMakeRect(0,0,size.width()/scale,size.height()/scale);
    self.footer.stringValue=[NSString stringWithFormat:@"%d × %d",size.width(),size.height()];
}
- (void)rotate:(NSButton*)sender {turns=(turns+(int)sender.tag+4)%4;[self render];}
- (void)windowWillClose:(NSNotification*)notification {image=QImage();self.picture.image=nil;}
- (void)cancel:(id)sender {[self.window close];}
- (void)save:(id)sender {if(self.bridge) emit self.bridge->previewRotateRequested(QString::fromNSString(self.clipId),turns);}
@end
bool DesktopBridge::editPreviewImage(const Clip& clip,bool dark) {
    QSize original;auto image=clipboardPreview(clip,QSize(2048,2048),&original);
    if(image.isNull()) return false;
    ClipboardImageEditor* editor=(__bridge ClipboardImageEditor*)previewEditorNative;
    if(!editor) {editor=[ClipboardImageEditor new];editor.bridge=this;previewEditorNative=(__bridge_retained void*)editor;}
    editor.clipId=ns(clip.id);editor.window.appearance=[NSAppearance appearanceNamed:dark?NSAppearanceNameDarkAqua:NSAppearanceNameAqua];
    const auto scale=editor.window.backingScaleFactor;
    [editor.window setContentSize:NSMakeSize(qBound(360.0,original.width()/scale+12,1280.0),qBound(180.0,original.height()/scale+70,760.0))];
    [editor.window center];
    [editor loadImage:image size:original];closePreview();[editor showWindow:nil];[editor.window makeKeyAndOrderFront:nil];return true;
}
void DesktopBridge::finishPreviewEdit(const QString& error) {
    NSWindow* window=[(__bridge ClipboardImageEditor*)previewEditorNative window];
    if(error.isEmpty()) {[window close];return;}
    if(window.visible) {NSAlert* alert=[NSAlert new];alert.messageText=@"无法保存图片";alert.informativeText=ns(error);[alert beginSheetModalForWindow:window completionHandler:nil];}
}
