#include <QtTest>
#include <QWindow>
#include <QGuiApplication>
#include <utility>
#import <QuartzCore/QuartzCore.h>
#import <QuickLookUI/QuickLookUI.h>
#import <ApplicationServices/ApplicationServices.h>
#include "platform/DesktopBridge.h"
#include "platform/MacClipboard.h"
@interface AccessibilityDragIconView : NSImageView <NSDraggingSource>
@property(nonatomic,strong) NSURL* bundleURL;
+ (NSURL*)validApplicationURL:(NSURL*)root executableURL:(NSURL*)executable;
@end
namespace {
bool accessibilityAllowed=true;
bool postEventAllowed=true;
bool testAccessibilityAccess() {return accessibilityAllowed;}
bool testPostEventAccess() {return postEventAllowed;}
int settingsOpens=0;
bool testOpenAccessibilitySettings() {++settingsOpens; return true;}
}
class MacInteractionTests: public QObject {
    Q_OBJECT
private slots:
    void missingPastePermissionShowsReusableDragGuide() {
        const auto guides=[] {
            NSMutableArray<NSPanel*>* result=[NSMutableArray array];
            for(NSWindow* window in NSApp.windows)
                if([window.identifier isEqualToString:@"ClipMindAccessibilityGuide"] && [window isKindOfClass:NSPanel.class])
                    [result addObject:(NSPanel*)window];
            return result;
        };
        __weak NSPanel* guide=nil;
        @autoreleasepool {
            DesktopBridge bridge;
            bridge.showAccessibilityGuide();
            QTRY_COMPARE(guides().count,NSUInteger(1));
            NSPanel* current=guides().firstObject; guide=current; QVERIFY(current.visible);
            auto find=[](auto&& self,NSView* view)->NSView* {
                if([view.identifier isEqualToString:@"ClipMindAccessibilityDragIcon"]) return view;
                for(NSView* child in view.subviews) if(auto* hit=self(self,child)) return hit;
                return nil;
            };
            NSView* icon=find(find,current.contentView); QVERIFY(icon);
            QVERIFY([icon valueForKey:@"bundleURL"]==nil); // The test executable must not masquerade as ClipMind.app.
            NSButton* cancel=(NSButton*)find(find,current.contentView);
            for(NSView* child in current.contentView.subviews)
                if([child.identifier isEqualToString:@"ClipMindAccessibilityCancel"]) cancel=(NSButton*)child;
            QVERIFY(cancel && [cancel isKindOfClass:NSButton.class]); [cancel performClick:nil]; QVERIFY(!current.visible);
            bridge.showAccessibilityGuide();
            QTRY_COMPARE(guides().count,NSUInteger(1));
            QVERIFY(guides().firstObject==current); QVERIFY(current.visible);
            [[current standardWindowButton:NSWindowCloseButton] performClick:nil]; QVERIFY(!current.visible);
            bridge.showAccessibilityGuide(); QVERIFY(current.visible);
            [(id<NSDraggingSource>)icon draggingSession:(NSDraggingSession*)icon endedAtPoint:NSZeroPoint operation:NSDragOperationCopy];
            QVERIFY(!current.visible);
            bridge.showAccessibilityGuide(); QVERIFY(current.visible);
            [(id<NSDraggingSource>)icon draggingSession:(NSDraggingSession*)icon endedAtPoint:NSZeroPoint operation:NSDragOperationNone];
            QVERIFY(current.visible);
        }
        QTRY_VERIFY(guide==nil);
        QTRY_COMPARE(guides().count,NSUInteger(0));
    }
    void validAccessibilityApplicationUsesCopyDrag() {
        QTemporaryDir dir; QVERIFY(dir.isValid());
        const auto root=dir.filePath("ClipMind.app");
        const auto executable=root+"/Contents/MacOS/ClipMind";
        const auto outside=dir.filePath("ClipMind.app-other/Contents/MacOS/ClipMind");
        const auto makeExecutable=[](const QString& path) {
            if(!QDir().mkpath(QFileInfo(path).path())) return false;
            QFile file(path); if(!file.open(QIODevice::WriteOnly) || file.write("test")!=4) return false; file.close();
            return file.setPermissions(QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner);
        };
        QVERIFY(makeExecutable(executable)); QVERIFY(makeExecutable(outside));
        NSURL* rootURL=[NSURL fileURLWithPath:root.toNSString()];
        NSURL* executableURL=[NSURL fileURLWithPath:executable.toNSString()];
        QCOMPARE(QString::fromNSString([AccessibilityDragIconView validApplicationURL:rootURL executableURL:executableURL].path),root);
        QVERIFY([AccessibilityDragIconView validApplicationURL:rootURL executableURL:[NSURL fileURLWithPath:outside.toNSString()]]==nil);
        auto* icon=[[AccessibilityDragIconView alloc] initWithFrame:NSZeroRect];
        QCOMPARE([icon draggingSession:(NSDraggingSession*)icon sourceOperationMaskForDraggingContext:NSDraggingContextOutsideApplication],NSDragOperationCopy);
    }
    void pasteRequiresSystemPermissionToSendKeys() {
        DesktopBridge::accessibilityAccess=&testAccessibilityAccess;
        DesktopBridge::postEventAccess=&testPostEventAccess;
        const auto reset=qScopeGuard([] {DesktopBridge::resetPermissionAccessors();});
        DesktopBridge bridge;
        const auto guideVisible=[] {
            for(NSWindow* window in NSApp.windows)
                if(window.visible && [window.identifier isEqualToString:@"ClipMindAccessibilityGuide"]) return true;
            return false;
        };

        accessibilityAllowed=false;
        QVERIFY(!guideVisible());
        QVERIFY(!bridge.canPaste());
        QVERIFY(bridge.lastError().contains("辅助功能"));
        QVERIFY(!guideVisible());
        accessibilityAllowed=true;
        postEventAllowed=false;
        QVERIFY(!bridge.canPaste());
        QVERIFY(bridge.lastError().contains("发送粘贴按键"));
        QVERIFY(!guideVisible());

        postEventAllowed=true;
        QVERIFY(!bridge.canPaste());
        QVERIFY(bridge.lastError().contains("没有可返回的应用"));
    }
    void directPasteDenialOpensAuthorizationGuide() {
        DesktopBridge::accessibilityAccess=&testAccessibilityAccess;
        DesktopBridge::postEventAccess=&testPostEventAccess;
        settingsOpens=0;
        const auto opener=std::exchange(DesktopBridge::accessibilitySettingsOpener,&testOpenAccessibilitySettings);
        const auto reset=qScopeGuard([opener] {
            DesktopBridge::resetPermissionAccessors();
            DesktopBridge::accessibilitySettingsOpener=opener;
        });
        __weak NSWindow* guide=nil;
        @autoreleasepool {
            DesktopBridge bridge;
            const auto visibleGuide=[]() -> NSWindow* {
                for (NSWindow* window in NSApp.windows)
                    if (window.visible && [window.identifier isEqualToString:@"ClipMindAccessibilityGuide"]) return window;
                return nil;
            };

            accessibilityAllowed=false;
            postEventAllowed=true;
            QVERIFY(!bridge.canPaste(true));
            QCOMPARE(settingsOpens,1);
            guide=visibleGuide();
            QVERIFY(guide);
            [[guide standardWindowButton:NSWindowCloseButton] performClick:nil];
            QVERIFY(!visibleGuide());

            accessibilityAllowed=true;
            postEventAllowed=false;
            QVERIFY(!bridge.canPaste(true));
            QCOMPARE(settingsOpens,2);
            QVERIFY(visibleGuide()==guide);
            [[guide standardWindowButton:NSWindowCloseButton] performClick:nil];

            postEventAllowed=true;
            QVERIFY(!bridge.canPaste(true));
            QVERIFY(bridge.lastError().contains("没有可返回的应用"));
            QCOMPARE(settingsOpens,2);
            QVERIFY(!visibleGuide());
        }
        QTRY_VERIFY(guide==nil);
    }
    void pasteTargetMustStayFrontmost() {
        QVERIFY(DesktopBridge::pasteTargetIsFrontmost(42,42));
        QVERIFY(!DesktopBridge::pasteTargetIsFrontmost(42,0));
        QVERIFY(!DesktopBridge::pasteTargetIsFrontmost(42,43));
    }
    void filePreviewResolvesOldFinderReferenceAndFillsBody() {
        if(QGuiApplication::platformName()!="cocoa") QSKIP("Requires native Quick Look");
        QTemporaryDir dir; const auto path=dir.filePath("身份验证器 manifest.json");
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("{\"name\":\"test\"}"); file.close();
        NSURL* reference=[NSURL fileURLWithPath:path.toNSString()].fileReferenceURL; QVERIFY(reference);
        const QByteArray payload=QString::fromNSString(reference.absoluteString).toUtf8();
        Clip clip; clip.id="old-file"; clip.kind="file"; clip.title="id=6571367.112762355";
        clip.text=QString::fromUtf8(payload); clip.parts={{{"public.file-url",payload}}};
        DesktopBridge bridge; QWindow window; window.resize(800,324); window.show();
        QVERIFY(bridge.showPreview(clip,&window,QRectF(20,70,240,240),true));
        auto* native=(__bridge NSView*)reinterpret_cast<void*>(window.winId());
        QVERIFY(native.window.childWindows.count>0);
        NSView* popup=native.window.childWindows.firstObject.contentView;
        auto find=[](auto&& self,NSView* view)->QLPreviewView* {
            if([view isKindOfClass:QLPreviewView.class]) return (QLPreviewView*)view;
            for(NSView* child in view.subviews) if(auto* hit=self(self,child)) return hit;
            return nil;
        };
        QLPreviewView* quickLook=find(find,popup); QVERIFY(quickLook);
        QVERIFY(![quickLook.superview isKindOfClass:NSClipView.class]);
        QVERIFY(quickLook.frame.size.height>300);
        bool named=false;
        for(NSView* child in popup.subviews) if([child isKindOfClass:NSTextField.class])
            named |= [((NSTextField*)child).stringValue isEqualToString:@"身份验证器 manifest.json"];
        QVERIFY(named);
        const auto size=DesktopBridge::fileSizeText(clip); QVERIFY(size.contains("15"));
        bool sized=false;
        for(NSView* child in popup.subviews) if([child isKindOfClass:NSTextField.class])
            sized |= [((NSTextField*)child).stringValue isEqualToString:size.toNSString()];
        QVERIFY(sized);
        bridge.closePreview();
    }
    void finderFileReferenceDisplaysResolvedNameWithoutChangingPayload() {
        QTemporaryDir dir;
        const auto path=dir.filePath("照片 sample.PNG");
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("test"); file.close();
        NSURL* source=[NSURL fileURLWithPath:path.toNSString()];
        NSURL* reference=source.fileReferenceURL;
        QVERIFY(reference);
        const QByteArray payload=QString::fromNSString(reference.absoluteString).toUtf8();
        QCOMPARE(QUrl(fileDisplayUrl(payload)).fileName(),QString("照片 sample.PNG"));
        QCOMPARE(payload,QString::fromNSString(reference.absoluteString).toUtf8());
    }
    void panelReceivesPointerWithoutChangingDock() {
        if(QGuiApplication::platformName()!="cocoa") QSKIP("Requires native window input");
        const auto original=NSApp.presentationOptions;
        const auto restore=qScopeGuard([original] {NSApp.presentationOptions=original;});
        for(const auto baseline:{NSApplicationPresentationOptions(NSApplicationPresentationDefault),NSApplicationPresentationAutoHideDock|NSApplicationPresentationAutoHideMenuBar}) {
            NSApp.presentationOptions=baseline;
            QWindow panel; panel.setFlags(Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint);
            panel.resize(800,324); panel.create();
            auto* view=(__bridge NSView*)reinterpret_cast<void*>(panel.winId());
            view.window.ignoresMouseEvents=YES; view.window.acceptsMouseMovedEvents=NO;
            DesktopBridge::applyMaterial(&panel);
            QVERIFY(!view.window.ignoresMouseEvents); QVERIFY(view.window.acceptsMouseMovedEvents);
            panel.show(); panel.requestActivate(); QTRY_VERIFY(panel.isActive());
            QCOMPARE(NSApp.presentationOptions,baseline);
            QTRY_COMPARE(NSApp.currentSystemPresentationOptions,baseline);
            DesktopBridge::applyMaterial(&panel);
            panel.hide(); QCOMPARE(NSApp.presentationOptions,baseline);
            panel.show(); QCOMPARE(NSApp.presentationOptions,baseline);
        }
    }

    void previewUsesNativePopoverAndEventHitTesting() {
        if(QGuiApplication::platformName()!="cocoa") QSKIP("Requires native popover");
        DesktopBridge bridge; QWindow window; window.resize(800,280);
        window.setPosition(300,qMax(0,QGuiApplication::primaryScreen()->availableGeometry().bottom()-window.height()-8));window.show();
        Clip clip;clip.id="preview-test";clip.kind="text";clip.text="中文预览内容";clip.parts={{{"text/plain",clip.text.toUtf8()},{"text/html",("<p style=\"color:#000000\">"+clip.text+"</p>").toUtf8()}}};
        QSignalSpy closed(&bridge,&DesktopBridge::previewClosed);
        QVERIFY(bridge.showPreview(clip,&window,QRectF(30,45,200,220),true));
        QVERIFY(bridge.previewVisible());
        auto* native=(__bridge NSView*)reinterpret_cast<void*>(window.winId());
        QVERIFY(native.window.childWindows.count>0);
        NSWindow* popup=native.window.childWindows.firstObject;
        const NSRect cardTop=[native.window convertRectToScreen:[native convertRect:NSMakeRect(30,45,200,1) toView:nil]];
        QVERIFY(NSMidY(popup.frame)>NSMidY(cardTop));
        QVERIFY(qAbs(NSMidX(popup.frame)-NSMidX(cardTop))<80);
        auto textView=[](auto&& self,NSView* view)->NSTextView* {
            if([view isKindOfClass:NSTextView.class]) return (NSTextView*)view;
            for(NSView* child in view.subviews) if(auto* found=self(self,child)) return found;
            return nil;
        };
        auto* text=textView(textView,popup.contentView);QVERIFY(text!=nil);
        QCOMPARE(QString::fromNSString(text.string),clip.text);QVERIFY(!text.editable);QVERIFY(text.selectable);
        bool sized=false;
        for(NSView* child in popup.contentView.subviews) if([child isKindOfClass:NSTextField.class])
            sized |= [((NSTextField*)child).stringValue isEqualToString:DesktopBridge::itemSizeText(clip).toNSString()];
        QVERIFY(sized);
        const bool dark=[[text.effectiveAppearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameDarkAqua,NSAppearanceNameAqua]] isEqualToString:NSAppearanceNameDarkAqua];QVERIFY(dark);
        __block CGFloat brightness=0;
        [text.effectiveAppearance performAsCurrentDrawingAppearance:^{
            NSColor* color=[text.textStorage attribute:NSForegroundColorAttributeName atIndex:0 effectiveRange:nil];
            brightness=[color colorUsingColorSpace:NSColorSpace.genericRGBColorSpace].brightnessComponent;
        }];
        QVERIFY(brightness>0.7);
        const NSRect frame=popup.frame;
        const QPoint center(qRound(NSMidX(frame)),qRound(NSMaxY(NSScreen.screens.firstObject.frame)-NSMidY(frame)));
        QVERIFY(bridge.previewContains(center));QVERIFY(!bridge.previewContains(QPoint(-10000,-10000)));
        auto click=[](NSWindow* target,NSPoint point,NSEventType type) {
            auto up=type==NSEventTypeLeftMouseDown?NSEventTypeLeftMouseUp:type==NSEventTypeRightMouseDown?NSEventTypeRightMouseUp:NSEventTypeOtherMouseUp;
            [NSApp postEvent:[NSEvent mouseEventWithType:up location:point modifierFlags:0 timestamp:0 windowNumber:target.windowNumber context:nil eventNumber:2 clickCount:1 pressure:0] atStart:YES];
            auto* event=[NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:0 windowNumber:target.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
            [NSApp sendEvent:event];
        };
        click(popup,NSMakePoint(300,200),NSEventTypeLeftMouseDown);
        QVERIFY(bridge.previewVisible());
        for(auto type:{NSEventTypeLeftMouseDown,NSEventTypeRightMouseDown,NSEventTypeOtherMouseDown}) {
            click(native.window,NSMakePoint(10,10),type);
            QTRY_VERIFY(!bridge.previewVisible());
            QVERIFY(bridge.showPreview(clip,&window,QRectF(30,45,200,220),true));
        }
        bridge.pointerPressed(QPoint(-10000,-10000));
        QTRY_VERIFY(!bridge.previewVisible());QCOMPARE(closed.count(),4);
        QVERIFY(bridge.showPreview(clip,&window,QRectF(300,45,200,220),false));
        text=textView(textView,native.window.childWindows.firstObject.contentView);QVERIFY(text);
        QCOMPARE(QString::fromNSString(text.string),clip.text);
        [text.effectiveAppearance performAsCurrentDrawingAppearance:^{
            NSColor* color=[text.textStorage attribute:NSForegroundColorAttributeName atIndex:0 effectiveRange:nil];
            brightness=[color colorUsingColorSpace:NSColorSpace.genericRGBColorSpace].brightnessComponent;
        }];
        QVERIFY(brightness<0.3);
        bridge.closePreview();
    }

    void clipboardPanelStaysAboveDockWithoutRaisingSettings() {
        if(QGuiApplication::platformName()!="cocoa") QSKIP("Requires Cocoa window levels");
        QWindow panel; panel.setFlags(Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint);panel.resize(800,332);
        panel.show();DesktopBridge::applyMaterial(&panel);panel.raise();QCoreApplication::processEvents();
        auto* native=(__bridge NSView*)reinterpret_cast<void*>(panel.winId());
        QVERIFY(native.window.level>CGWindowLevelForKey(kCGDockWindowLevelKey));
        panel.hide();panel.show();DesktopBridge::applyMaterial(&panel);panel.raise();
        QVERIFY(native.window.level>CGWindowLevelForKey(kCGDockWindowLevelKey));
        QWindow settings;settings.setFlags(Qt::Window|Qt::FramelessWindowHint);settings.resize(680,600);settings.create();
        DesktopBridge::applyMaterial(&settings);
        auto* ordinary=(__bridge NSView*)reinterpret_cast<void*>(settings.winId());
        QVERIFY(ordinary.window.level<CGWindowLevelForKey(kCGDockWindowLevelKey));
    }

    void nativeGlassIsBehindContentAndTracksTheme() {
        if(QGuiApplication::platformName()!="cocoa") QSKIP("Requires Cocoa compositing");
        QWindow window; QSurfaceFormat format;format.setAlphaBufferSize(8);window.setFormat(format);window.resize(800,280);window.setProperty("dark",true);window.create();
        DesktopBridge::applyMaterial(&window);
        NSView* content=(__bridge NSView*)reinterpret_cast<void*>(window.winId());
        if(@available(macOS 26.0,*)) {
            NSGlassEffectView* glass=nil;
            for(NSView* view in content.subviews) if([view isKindOfClass:NSGlassEffectView.class]) glass=(NSGlassEffectView*)view;
            QVERIFY(glass!=nil);
            QVERIFY(!content.window.hasShadow);QVERIFY(!content.window.opaque);
            QVERIFY(content.window.contentView==content);QVERIFY(glass.superview==content);
            QVERIFY([glass hitTest:NSMakePoint(20,20)]==nil);
            QCOMPARE(glass.style,NSGlassEffectViewStyleRegular);
            QVERIFY([glass.layer.mask isKindOfClass:CAShapeLayer.class]);
            auto* mask=(CAShapeLayer*)glass.layer.mask;
            QVERIFY(NSEqualRects([glass convertRect:CGPathGetBoundingBox(mask.path) toView:content],content.bounds));
            QVERIFY(glass.frame.origin.x<0 && glass.frame.origin.y<0);
            QCOMPARE(glass.cornerRadius,0.0);QVERIFY(glass.tintColor==nil);
            QCOMPARE(glass.layer.zPosition,-1.0);QVERIFY(!glass.layer.masksToBounds);
            QVERIFY([glass.appearance.name isEqualToString:NSAppearanceNameDarkAqua]);
            window.setProperty("dark",false);window.resize(1000,324);QCoreApplication::processEvents();
            DesktopBridge::applyMaterial(&window);
            QVERIFY([glass.appearance.name isEqualToString:NSAppearanceNameAqua]);
            QVERIFY(NSEqualRects([glass convertRect:CGPathGetBoundingBox(mask.path) toView:content],content.bounds));
            int materialCount=0;
            for(NSView* view in content.subviews) if([view isKindOfClass:NSGlassEffectView.class] || [view isKindOfClass:NSVisualEffectView.class]) ++materialCount;
            QCOMPARE(materialCount,1);QVERIFY(window.property("nativeGlass").toBool());
            return;
        }
        NSVisualEffectView* glass=nil;
        for(NSView* view in content.subviews) if([view isKindOfClass:NSVisualEffectView.class]) glass=(NSVisualEffectView*)view;
        QVERIFY(glass!=nil);QVERIFY(!content.window.hasShadow);QVERIFY(window.property("nativeGlass").toBool());QVERIFY(content.window.contentView==content);QVERIFY(glass.superview==content);QVERIFY([glass hitTest:NSMakePoint(20,20)]==nil);QVERIFY(!content.window.opaque);
        QCOMPARE(glass.blendingMode,NSVisualEffectBlendingModeBehindWindow);
        QCOMPARE(glass.material,NSVisualEffectMaterialPopover);
        QCOMPARE(glass.frame.size.width,content.bounds.size.width);
        window.setProperty("dark",false);DesktopBridge::applyMaterial(&window);
        QVERIFY([glass.appearance.name isEqualToString:NSAppearanceNameAqua]);
        QCOMPARE(glass.material,NSVisualEffectMaterialPopover);
        window.resize(1000,280);QCoreApplication::processEvents();
        DesktopBridge::applyMaterial(&window);
        QCOMPARE(content.frame.size.width,glass.bounds.size.width);
        QVERIFY(glass.maskImage!=nil);QVERIFY(!glass.layer.masksToBounds);
    }

    void nativeDragPreservesEveryImageAndCustomFormat() {
        Clip clip; clip.parts={{{"image/png","first-image"},{"com.example.raw","one"}},{{"public.tiff","second-image"}}};
        QString error; auto items=pasteboardItems(clip,error); QVERIFY(error.isEmpty()); QCOMPARE(items.count,NSUInteger(2));
        NSData* png=[items[0] dataForType:@"public.png"];
        QCOMPARE(QByteArray((const char*)png.bytes,png.length),QByteArray("first-image"));
        NSData* raw=[items[0] dataForType:@"com.example.raw"];
        QCOMPARE(QByteArray((const char*)raw.bytes,raw.length),QByteArray("one"));
        NSData* tiff=[items[1] dataForType:@"public.tiff"];
        QCOMPARE(QByteArray((const char*)tiff.bytes,tiff.length),QByteArray("second-image"));
    }
    void uriListKeepsWebLinksAndAlternatePayloads() {
        Clip clip; clip.parts={{{"text/uri-list","https://example.com/page"},{"text/plain","Example"},{"com.example.raw","raw"}}};
        QString error; auto items=pasteboardItems(clip,error); QVERIFY2(error.isEmpty(),qPrintable(error)); QCOMPARE(items.count,NSUInteger(1));
        QCOMPARE(QString::fromUtf8([items[0] stringForType:NSPasteboardTypeURL].UTF8String),QString("https://example.com/page"));
        QCOMPARE(QString::fromUtf8([items[0] stringForType:NSPasteboardTypeString].UTF8String),QString("Example"));
        QVERIFY([items[0] dataForType:@"com.example.raw"]!=nil);
        QVERIFY([items[0] dataForType:@"com.trolltech.anymime.text--uri-list"]!=nil);
        auto shared=sharingItems(clip,error); QVERIFY2(error.isEmpty(),qPrintable(error)); QCOMPARE(shared.count,NSUInteger(1)); QVERIFY([shared[0] isKindOfClass:NSURL.class]);
    }
    void shareKeepsMixedItemsAndRichText() {
        Clip c; c.parts={{{"text/plain","one"}},{{"public.html","<b>two</b>"},{"public.utf8-plain-text","two"}},{{"public.file-url","file:///tmp/report.pdf"}}};
        QString error; NSArray* items=sharingItems(c,error);
        QVERIFY2(error.isEmpty(),qPrintable(error)); QCOMPARE(items.count,NSUInteger(3));
        QCOMPARE(QString::fromUtf8([(NSString*)items[0] UTF8String]),QString("one"));
        QVERIFY([items[1] isKindOfClass:NSAttributedString.class]);
        QCOMPARE(QString::fromUtf8([(NSAttributedString*)items[1] string].UTF8String),QString("two"));
        QVERIFY([items[2] isKindOfClass:NSURL.class]);
        QCOMPARE(QString::fromUtf8([(NSURL*)items[2] path].UTF8String),QString("/tmp/report.pdf"));
    }
    void unknownShareFormatDoesNotSilentlyDisappear() {
        Clip c; c.parts={{{"text/plain","one"}},{{"com.example.unknown","binary"}}};
        QString error; auto items=sharingItems(c,error); QCOMPARE(items.count,NSUInteger(0)); QVERIFY(!error.isEmpty());
    }
};
QTEST_MAIN(MacInteractionTests)
#include "mac_interaction_tests.moc"
