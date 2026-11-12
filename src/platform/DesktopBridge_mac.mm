#include <QCursor>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "DesktopBridge.h"
#include "core/AppSettings.h"
#include "MacClipboard.h"
#include <QDateTime>
#include <QDeadlineTimer>
#include <QImage>
#include <QKeySequence>
#include <QUrl>
#include <QBuffer>
#include <utility>
#import <Vision/Vision.h>
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#import <ServiceManagement/ServiceManagement.h>
#import <Carbon/Carbon.h>
#import <ApplicationServices/ApplicationServices.h>

@interface ClipboardMaterialView : NSVisualEffectView
@end
@implementation ClipboardMaterialView
- (NSView*)hitTest:(NSPoint)point {return nil;}
@end

API_AVAILABLE(macos(26.0))
@interface ClipboardGlassView : NSGlassEffectView
@property CGFloat panelCornerRadius;
@end
static constexpr CGFloat glassOverflow=16;
@implementation ClipboardGlassView
- (NSView*)hitTest:(NSPoint)point {return nil;}
- (void)layout {
    [super layout];
    CAShapeLayer* mask=(CAShapeLayer*)self.layer.mask;
    if(!mask) {mask=[CAShapeLayer layer];self.layer.mask=mask;}
    CGPathRef path=CGPathCreateWithRoundedRect(NSInsetRect(self.bounds,glassOverflow,glassOverflow),self.panelCornerRadius,self.panelCornerRadius,nullptr);
    mask.path=path;CGPathRelease(path);
}
@end

@interface ClipboardSharingDelegate : NSObject <NSSharingServicePickerDelegate>
@property(nonatomic,assign) DesktopBridge* bridge;
@end
@implementation ClipboardSharingDelegate
- (void)sharingServicePicker:(NSSharingServicePicker*)picker didChooseSharingService:(NSSharingService*)service {
    if(_bridge) emit _bridge->sharingFinished();
}
@end

@interface ClipboardDragSource : NSObject <NSDraggingSource>
@property(nonatomic,assign) DesktopBridge* bridge;
@property(nonatomic,weak) NSView* sourceView;
@end
@implementation ClipboardDragSource
- (NSDragOperation)draggingSession:(NSDraggingSession*)session sourceOperationMaskForDraggingContext:(NSDraggingContext)context {return NSDragOperationCopy;}
- (void)draggingSession:(NSDraggingSession*)session endedAtPoint:(NSPoint)point operation:(NSDragOperation)operation {
    // Qt's source view restores the mouse release that Cocoa consumes during native dragging.
    if([_sourceView respondsToSelector:@selector(draggingSession:endedAtPoint:operation:)])
        [(id<NSDraggingSource>)_sourceView draggingSession:session endedAtPoint:point operation:operation];
    if(_bridge) emit _bridge->dragFinished();
}
@end

@interface AccessibilityGuideButton : NSButton
@end
@implementation AccessibilityGuideButton
- (BOOL)acceptsFirstMouse:(NSEvent*)event {return YES;}
@end

@interface AccessibilityDragIconView : NSImageView <NSDraggingSource,NSWindowDelegate>
@property(nonatomic,strong) NSURL* bundleURL;
@property(nonatomic) NSPoint pressPoint;
+ (NSURL*)validApplicationURL:(NSURL*)root executableURL:(NSURL*)executable;
@end
@implementation AccessibilityDragIconView
+ (NSURL*)validApplicationURL:(NSURL*)root executableURL:(NSURL*)executable {
    root=root.URLByStandardizingPath; executable=executable.URLByStandardizingPath;
    BOOL directory=NO;
    if(!root.fileURL || ![root.pathExtension.lowercaseString isEqualToString:@"app"] ||
       ![NSFileManager.defaultManager fileExistsAtPath:root.path isDirectory:&directory] || !directory ||
       !executable.fileURL || ![NSFileManager.defaultManager isExecutableFileAtPath:executable.path]) return nil;
    NSArray<NSString*>* base=root.path.pathComponents;
    NSArray<NSString*>* path=executable.path.pathComponents;
    if(path.count<=base.count) return nil;
    for(NSUInteger i=0;i<base.count;++i) if(![base[i] isEqualToString:path[i]]) return nil;
    return root;
}
- (BOOL)acceptsFirstMouse:(NSEvent*)event {return YES;}
- (void)mouseDown:(NSEvent*)event {self.pressPoint=[self convertPoint:event.locationInWindow fromView:nil];}
- (void)mouseDragged:(NSEvent*)event {
    if(!self.bundleURL) return;
    const NSPoint point=[self convertPoint:event.locationInWindow fromView:nil];
    if(hypot(point.x-self.pressPoint.x,point.y-self.pressPoint.y)<3) return;
    NSDraggingItem* item=[[NSDraggingItem alloc] initWithPasteboardWriter:self.bundleURL];
    [item setDraggingFrame:self.bounds contents:self.image];
    [self beginDraggingSessionWithItems:@[item] event:event source:self];
}
- (NSDragOperation)draggingSession:(NSDraggingSession*)session sourceOperationMaskForDraggingContext:(NSDraggingContext)context {return NSDragOperationCopy;}
- (void)draggingSession:(NSDraggingSession*)session endedAtPoint:(NSPoint)point operation:(NSDragOperation)operation {
    if(operation!=NSDragOperationNone) [self.window orderOut:nil];
}
- (BOOL)ignoreModifierKeysForDraggingSession:(NSDraggingSession*)session {return YES;}
- (void)hideGuide:(id)sender {[self.window orderOut:nil];}
- (BOOL)windowShouldClose:(NSWindow*)sender {[sender orderOut:nil];return NO;}
@end

struct MacState {
    EventHotKeyRef hotkey = nullptr;
    EventHotKeyRef nextHotkey = nullptr;
    EventHandlerRef handler = nullptr;
    pid_t target = 0;
    pid_t pasteTarget = 0;
    pid_t lastExternal = 0;
    NSSharingServicePicker* picker = nil;
    ClipboardSharingDelegate* sharingDelegate = nil;
    id activationObserver = nil;
    id mouseObserver = nil;
    id globalMouseObserver = nil;
    NSEvent* lastDragEvent = nil;
    ClipboardDragSource* dragSource = nil;
    NSPanel* accessibilityGuide = nil;
};
static bool currentAccessibilityAccess() {return AXIsProcessTrusted();}
DesktopBridge::PermissionAccessor DesktopBridge::accessibilityAccess=currentAccessibilityAccess;
void DesktopBridge::resetPermissionAccessors() {
    accessibilityAccess=currentAccessibilityAccess;
}
static QString string(NSString* s) { return s ? QString::fromUtf8(s.UTF8String) : QString(); }
static NSString* nativeString(const QString& s) { return [NSString stringWithUTF8String:s.toUtf8().constData()]; }
static OSStatus hotkeyHandler(EventHandlerCallRef, EventRef event, void* user) {
    EventHotKeyID id; if(GetEventParameter(event,kEventParamDirectObject,typeEventHotKeyID,nullptr,sizeof(id),nullptr,&id)!=noErr) return eventNotHandledErr;
    auto* bridge=static_cast<DesktopBridge*>(user); if(id.id==2) bridge->requestNext(); else bridge->shortcutTriggered(); return noErr;
}
DesktopBridge::DesktopBridge(QObject* parent): QObject(parent), native(new MacState) {
    connect(&timer,&QTimer::timeout,this,&DesktopBridge::poll);
    connect(this,&DesktopBridge::pointerPressed,this,&DesktopBridge::closePreview);
    auto* state=static_cast<MacState*>(native);
    state->globalMouseObserver=[NSEvent addGlobalMonitorForEventsMatchingMask:(NSEventMaskLeftMouseDown|NSEventMaskRightMouseDown|NSEventMaskOtherMouseDown) handler:^(NSEvent* event) {
        const CGPoint point=CGEventGetLocation(event.CGEvent);
        emit pointerPressed(QPoint(qRound(point.x),qRound(point.y)));
    }];
    state->mouseObserver=[NSEvent addLocalMonitorForEventsMatchingMask:(NSEventMaskLeftMouseDown|NSEventMaskLeftMouseDragged|NSEventMaskRightMouseDown|NSEventMaskOtherMouseDown) handler:^NSEvent*(NSEvent* event) {
        if(event.type==NSEventTypeLeftMouseDown || event.type==NSEventTypeLeftMouseDragged) state->lastDragEvent=[event copy];
        // Native menu tracking events have no window; let the menu finish normally.
        if(event.type!=NSEventTypeLeftMouseDragged && event.window) {
            const NSPoint point=[event.window convertPointToScreen:event.locationInWindow];
            const QPoint position(qRound(point.x),qRound(NSMaxY(NSScreen.screens.firstObject.frame)-point.y));
            if(!previewContains(position)) emit pointerPressed(position);
        }
        return event;
    }];
    state->activationObserver=[NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:NSWorkspaceDidActivateApplicationNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification* notification) {
        NSRunningApplication* app=notification.userInfo[NSWorkspaceApplicationKey];
        if(app.processIdentifier!=NSProcessInfo.processInfo.processIdentifier) state->lastExternal=app.processIdentifier;
    }];
}
DesktopBridge::~DesktopBridge() {
    destroyPreview();
    auto* s=static_cast<MacState*>(native);
    if(s->hotkey) UnregisterEventHotKey(s->hotkey);
    if(s->nextHotkey) UnregisterEventHotKey(s->nextHotkey);
    if(s->handler) RemoveEventHandler(s->handler);
    if(s->mouseObserver) [NSEvent removeMonitor:s->mouseObserver];
    if(s->globalMouseObserver) [NSEvent removeMonitor:s->globalMouseObserver];
    if(s->activationObserver) [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:s->activationObserver];
    [s->accessibilityGuide orderOut:nil]; s->accessibilityGuide.contentView=nil;
    [s->accessibilityGuide close]; s->accessibilityGuide=nil;
    s->sharingDelegate.bridge=nullptr; s->dragSource.bridge=nullptr;
    delete s;
}
void DesktopBridge::start() {
    auto* s=static_cast<MacState*>(native);
    generation=[NSPasteboard generalPasteboard].changeCount;
    EventTypeSpec event={kEventClassKeyboard,kEventHotKeyPressed};
    OSStatus status=InstallApplicationEventHandler(hotkeyHandler,1,&event,this,&s->handler);
    if(status==noErr && !setShortcut(shortcut)) emit problem(error);
    if(status!=noErr) emit problem(QStringLiteral("快捷键注册失败（%1），请从菜单栏打开").arg(status));
    timer.start(180);
}
void DesktopBridge::setPaused(bool value) { paused=value; generation=[NSPasteboard generalPasteboard].changeCount; }
void DesktopBridge::requestShow() {
    auto* s=static_cast<MacState*>(native);
    auto* app=NSWorkspace.sharedWorkspace.frontmostApplication;
    if(app.processIdentifier!=NSProcessInfo.processInfo.processIdentifier) s->target=app.processIdentifier;
    else if(s->lastExternal) s->target=s->lastExternal;
    emit activated();
}
void DesktopBridge::poll() {
    @autoreleasepool {
        NSPasteboard* board=NSPasteboard.generalPasteboard;
        auto current=board.changeCount;
        if(current==generation) return;
        generation=current;
        if(paused || (!backgroundCapture && !captureActive)) return;
        if (@available(macOS 15.4, *)) {
            if(board.accessBehavior==NSPasteboardAccessBehaviorAlwaysDeny) {
                emit problem("系统已禁止读取剪贴板，请在系统设置中检查 ClipMind 的剪贴板权限"); return;
            }
        }
        auto* app=NSWorkspace.sharedWorkspace.frontmostApplication;
        QStringList types; for(NSString* type in board.types) types.append(string(type));
        if(!captureAllowed(types,string(app.bundleIdentifier),excludedApps,ignoreConfidential,ignoreTransient)) return;
        Clip clip; clip.source=string(app.localizedName); clip.sourceId=string(app.bundleIdentifier);
        clip.created=QDateTime::currentMSecsSinceEpoch(); clip.kind="data";
        qint64 size=0;
        for(NSPasteboardItem* item in board.pasteboardItems) {
            ClipPart part;
            for(NSString* type in item.types) {
                NSData* data=[item dataForType:type]; if(!data) continue;
                size+=data.length;
                if(size>64*1024*1024) { emit problem("单条剪贴板超过 64 MiB，未保存"); return; }
                part.insert(string(type),QByteArray(static_cast<const char*>(data.bytes),data.length));
            }
            if(!part.isEmpty()) clip.parts.append(part);
        }
        if(board.changeCount!=current) return; // Never persist a mixture of two clipboard generations.
        clip.text=string([board stringForType:NSPasteboardTypeString]);
        if(types.contains("public.file-url")) {
            clip.kind="file";
            for(const auto& part:clip.parts) if(part.contains("public.file-url")) {
                clip.text=fileDisplayUrl(part.value("public.file-url"));
                clip.title=QUrl(clip.text).fileName();
                break;
            }
        }
        else if(types.contains("public.png") || types.contains("public.tiff") || types.contains("public.jpeg") || types.contains("public.gif")) clip.kind="image";
        else if(!clip.text.isEmpty()) clip.kind=classifyText(clip.text);
        if(clip.title.isEmpty()) clip.title=clip.text.simplified().left(100);
        if(clip.title.isEmpty()) clip.title=clip.kind=="image"?"图片":clip.kind=="file"?"文件":"剪贴板内容";
        if(!clip.parts.isEmpty()) emit captured(clip);
    }
}
bool DesktopBridge::write(const Clip& clip,bool plain) {
    error.clear();
    @autoreleasepool {
        if(clip.parts.isEmpty() || (plain && clip.text.isEmpty())) { error="该记录没有可复制的内容或纯文本"; return false; }
        Clip output=clip;
        if(plain) output.parts={{{"text/plain",clip.text.toUtf8()}}};
        NSArray<NSPasteboardItem*>* items=pasteboardItems(output,error);
        if(!error.isEmpty()) return false;
        auto* board=NSPasteboard.generalPasteboard;
        [board clearContents]; BOOL ok=[board writeObjects:items]; generation=board.changeCount;
        if(!ok) error="写入系统剪贴板失败"; return ok;
    }
}
static NSURL* accessibilityBundleURL() {
    NSBundle* bundle=NSBundle.mainBundle;
    return [AccessibilityDragIconView validApplicationURL:bundle.bundleURL executableURL:bundle.executableURL];
}
void DesktopBridge::showAccessibilityGuide() {
    @autoreleasepool {
        auto* s=static_cast<MacState*>(native);
        if(!s->accessibilityGuide) {
            const NSRect rect=NSMakeRect(0,0,360,250);
            auto* panel=[[NSPanel alloc] initWithContentRect:rect
                                                  styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskNonactivatingPanel
                                                    backing:NSBackingStoreBuffered defer:NO];
            panel.title=@"开启 ClipMind 辅助功能";
            panel.identifier=@"ClipMindAccessibilityGuide";
            panel.releasedWhenClosed=NO;
            panel.hidesOnDeactivate=NO;
            panel.becomesKeyOnlyIfNeeded=YES;
            panel.level=NSFloatingWindowLevel;

            auto* content=[[NSView alloc] initWithFrame:rect];
            panel.contentView=content;
            auto* title=[NSTextField labelWithString:@"将 ClipMind 拖入辅助功能列表"];
            title.font=[NSFont systemFontOfSize:16 weight:NSFontWeightSemibold];
            title.alignment=NSTextAlignmentCenter;
            auto* detail=[NSTextField wrappingLabelWithString:@"列表已有 ClipMind 时直接开启；没有时，将下方图标拖入列表。权限变更后请先保存未完成内容，退出并重新打开 ClipMind。"];
            detail.textColor=NSColor.secondaryLabelColor;
            detail.alignment=NSTextAlignmentCenter;
            auto* icon=[[AccessibilityDragIconView alloc] initWithFrame:NSZeroRect];
            icon.identifier=@"ClipMindAccessibilityDragIcon";
            icon.accessibilityLabel=@"可拖动的 ClipMind 应用";
            icon.imageScaling=NSImageScaleProportionallyUpOrDown;
            icon.bundleURL=accessibilityBundleURL();
            icon.image=icon.bundleURL ? [NSWorkspace.sharedWorkspace iconForFile:icon.bundleURL.path]
                                      : [NSImage imageWithSystemSymbolName:@"exclamationmark.triangle" accessibilityDescription:nil];
            icon.alphaValue=icon.bundleURL ? 1 : .45;
            auto* status=[NSTextField labelWithString:icon.bundleURL ? @"拖动图标到系统设置的辅助功能列表" : @"当前运行程序不是可拖动的 ClipMind.app"];
            status.textColor=icon.bundleURL ? NSColor.secondaryLabelColor : NSColor.systemRedColor;
            status.alignment=NSTextAlignmentCenter;
            auto* cancel=[[AccessibilityGuideButton alloc] initWithFrame:NSZeroRect];
            cancel.title=@"取消"; cancel.bezelStyle=NSBezelStyleRounded;
            cancel.identifier=@"ClipMindAccessibilityCancel"; cancel.target=icon; cancel.action=@selector(hideGuide:);
            for(NSView* view in @[title,detail,icon,status,cancel]) {view.translatesAutoresizingMaskIntoConstraints=NO;[content addSubview:view];}
            [NSLayoutConstraint activateConstraints:@[
                [title.topAnchor constraintEqualToAnchor:content.topAnchor constant:22],
                [title.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:24],
                [title.trailingAnchor constraintEqualToAnchor:content.trailingAnchor constant:-24],
                [detail.topAnchor constraintEqualToAnchor:title.bottomAnchor constant:8],
                [detail.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:28],
                [detail.trailingAnchor constraintEqualToAnchor:content.trailingAnchor constant:-28],
                [icon.topAnchor constraintEqualToAnchor:detail.bottomAnchor constant:14],
                [icon.centerXAnchor constraintEqualToAnchor:content.centerXAnchor],
                [icon.widthAnchor constraintEqualToConstant:80],
                [icon.heightAnchor constraintEqualToConstant:80],
                [status.topAnchor constraintEqualToAnchor:icon.bottomAnchor constant:8],
                [status.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:20],
                [status.trailingAnchor constraintEqualToAnchor:content.trailingAnchor constant:-20],
                [cancel.topAnchor constraintGreaterThanOrEqualToAnchor:status.bottomAnchor constant:6],
                [cancel.centerXAnchor constraintEqualToAnchor:content.centerXAnchor],
                [cancel.bottomAnchor constraintEqualToAnchor:content.bottomAnchor constant:-12]
            ]];
            panel.delegate=icon;
            s->accessibilityGuide=panel;
        }
        NSScreen* screen=NSScreen.mainScreen ?: NSScreen.screens.firstObject;
        if(screen) {
            const NSRect visible=screen.visibleFrame;
            [s->accessibilityGuide setFrameTopLeftPoint:NSMakePoint(NSMaxX(visible)-s->accessibilityGuide.frame.size.width-24,NSMaxY(visible)-24)];
        }
        [s->accessibilityGuide orderFrontRegardless];
    }
}
void DesktopBridge::openAccessibilitySettings() {
    showAccessibilityGuide();
    if(![NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"]]) {
        error="请打开系统设置 → 隐私与安全性 → 辅助功能"; emit problem(error);
    }
}
bool DesktopBridge::ensurePastePermission() {
    if(accessibilityAccess()) return true;
    error="ClipMind 尚未获得辅助功能权限，未执行粘贴；可从菜单栏打开“辅助功能权限…”";
    return false;
}
bool DesktopBridge::canPaste() {
    error.clear(); auto* s=static_cast<MacState*>(native);
    if(!ensurePastePermission()) return false;
    auto* target=[NSRunningApplication runningApplicationWithProcessIdentifier:s->target];
    if(!target || target.terminated) { error="没有可返回的应用，请从目标应用用快捷键呼出"; return false; }
    return true;
}
bool DesktopBridge::activatePasteTarget() {
    error.clear();
    if(!ensurePastePermission()) return false;
    auto* s=static_cast<MacState*>(native);
    auto* target=[NSRunningApplication runningApplicationWithProcessIdentifier:s->target];
    s->pasteTarget=s->target;
    if(![target activateWithOptions:0]) {s->pasteTarget=0;error="无法激活目标应用";return false;}
    return true;
}
bool DesktopBridge::isPasteMenuShortcut(const QString& command,quint64 modifiers,bool enabled) {
    return enabled && command.compare("v",Qt::CaseInsensitive)==0 && modifiers==kAXMenuItemModifierNone;
}
namespace {
struct PasteMenuSearch {AXUIElementRef item=nullptr;int visited=0;bool timedOut=false;bool limited=false;AXError failure=kAXErrorSuccess;QDeadlineTimer deadline{600};};

static CFTypeRef copyAXAttribute(AXUIElementRef element,CFStringRef attribute,PasteMenuSearch& search) {
    const qint64 remaining=search.deadline.remainingTime();
    if(remaining<=0) {search.timedOut=true;return nullptr;}
    AXUIElementSetMessagingTimeout(element,qMin<qint64>(remaining,50)/1000.0);
    CFTypeRef value=nullptr;
    const AXError result=AXUIElementCopyAttributeValue(element,attribute,&value);
    if(search.deadline.hasExpired()) {if(value) CFRelease(value);search.timedOut=true;return nullptr;}
    if(result==kAXErrorSuccess) return value;
    if(result!=kAXErrorNoValue && result!=kAXErrorAttributeUnsupported && search.failure==kAXErrorSuccess) search.failure=result;
    return nullptr;
}
static void findPasteMenuItem(AXUIElementRef element,int depth,PasteMenuSearch& search) {
    if(search.item || search.deadline.hasExpired()) {search.timedOut=search.deadline.hasExpired();return;}
    if(depth>6 || ++search.visited>128) {search.limited=true;return;}
    auto role=static_cast<CFStringRef>(copyAXAttribute(element,kAXRoleAttribute,search));
    if(role && CFGetTypeID(role)==CFStringGetTypeID() && CFEqual(role,kAXMenuItemRole)) {
        auto command=static_cast<CFStringRef>(copyAXAttribute(element,kAXMenuItemCmdCharAttribute,search));
        auto modifiers=static_cast<CFNumberRef>(copyAXAttribute(element,kAXMenuItemCmdModifiersAttribute,search));
        auto enabled=static_cast<CFBooleanRef>(copyAXAttribute(element,kAXEnabledAttribute,search));
        long long modifierValue=-1;
        if(modifiers && CFGetTypeID(modifiers)==CFNumberGetTypeID()) CFNumberGetValue(modifiers,kCFNumberLongLongType,&modifierValue);
        const bool isEnabled=enabled && CFGetTypeID(enabled)==CFBooleanGetTypeID() && CFBooleanGetValue(enabled);
        if(command && CFGetTypeID(command)==CFStringGetTypeID() && DesktopBridge::isPasteMenuShortcut(string((__bridge NSString*)command),modifierValue,isEnabled))
            search.item=(AXUIElementRef)CFRetain(element);
        if(command) CFRelease(command);if(modifiers) CFRelease(modifiers);if(enabled) CFRelease(enabled);
    }
    if(role) CFRelease(role);
    if(search.item) return;
    auto children=static_cast<CFArrayRef>(copyAXAttribute(element,kAXChildrenAttribute,search));
    if(!children || CFGetTypeID(children)!=CFArrayGetTypeID()) {if(children) CFRelease(children);return;}
    for(CFIndex i=0;i<CFArrayGetCount(children) && !search.item;++i) {
        auto child=static_cast<AXUIElementRef>(const_cast<void*>(CFArrayGetValueAtIndex(children,i)));
        if(child && CFGetTypeID(child)==AXUIElementGetTypeID()) findPasteMenuItem(child,depth+1,search);
    }
    CFRelease(children);
}
static bool pressPasteMenuItem(pid_t pid,QString& error) {
    PasteMenuSearch search;
    AXUIElementRef app=AXUIElementCreateApplication(pid);
    auto menu=static_cast<AXUIElementRef>(copyAXAttribute(app,kAXMenuBarAttribute,search));
    if(menu && CFGetTypeID(menu)==AXUIElementGetTypeID()) findPasteMenuItem(menu,0,search);
    if(menu) CFRelease(menu);CFRelease(app);
    if(!search.item) {
        error=search.timedOut ? "读取目标应用菜单超时，未执行粘贴"
                             : search.failure!=kAXErrorSuccess ? QStringLiteral("读取目标应用菜单失败（%1），未执行粘贴").arg(search.failure)
                             : search.limited ? "目标应用菜单超出安全查找范围，未执行粘贴"
                                              : "目标应用没有可用的粘贴菜单，未执行粘贴";
        return false;
    }
    if(search.deadline.hasExpired()) {CFRelease(search.item);error="读取目标应用菜单超时，未执行粘贴";return false;}
    auto* target=[NSRunningApplication runningApplicationWithProcessIdentifier:pid];
    if(!target || target.terminated || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=pid || !AXIsProcessTrusted()) {
        CFRelease(search.item);error="执行前目标应用或辅助功能状态已改变，未执行粘贴";return false;
    }
    const AXError result=AXUIElementPerformAction(search.item,kAXPressAction);
    CFRelease(search.item);
    if(result!=kAXErrorSuccess) {error=QStringLiteral("粘贴菜单执行结果未确认（%1），为避免重复粘贴未自动重试").arg(result);return false;}
    return true;
}
}
bool DesktopBridge::sendPaste() {
    auto* s=static_cast<MacState*>(native);
    const pid_t pid=std::exchange(s->pasteTarget,0);
    error.clear();
    if(!ensurePastePermission()) return false;
    auto* target=[NSRunningApplication runningApplicationWithProcessIdentifier:pid];
    if(!target || target.terminated) {error="目标应用已关闭，未发送粘贴";return false;}
    const pid_t frontmost=NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
    if(!pasteTargetIsFrontmost(pid,frontmost)) {error="目标应用未处于前台，未发送粘贴";return false;}
    if(!accessibilityAccess()) {error="ClipMind 的辅助功能权限已改变，未执行粘贴";return false;}
    return pressPasteMenuItem(pid,error);
}

QImage DesktopBridge::sourceIcon(const QString& sourceId) {
    @autoreleasepool {
        NSImage* icon=nil;const bool file=sourceId.startsWith("filetype:");
        if(file) {
            const auto extension=sourceId.mid(9);
            if(extension.size()>16 || extension.contains('/') || extension.contains('\\')) return {};
            UTType* type=[UTType typeWithFilenameExtension:nativeString(extension)] ?: UTTypeData;
            icon=[NSWorkspace.sharedWorkspace iconForContentType:type];
        } else {
            auto* url=[NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:nativeString(sourceId)];
            if(!url) return {};
            icon=[NSWorkspace.sharedWorkspace iconForFile:url.path];
        }
        if(!icon) return {};
        // Render only the pixels displayed; TIFFRepresentation encodes every large icon representation.
        const int edge=file?256:80;
        NSBitmapImageRep* bitmap=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nil pixelsWide:edge pixelsHigh:edge bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:edge*4 bitsPerPixel:32];
        if(!bitmap) return {};
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap];
        [icon drawInRect:NSMakeRect(0,0,edge,edge) fromRect:NSZeroRect operation:NSCompositingOperationCopy fraction:1 respectFlipped:NO hints:@{NSImageHintInterpolation:@(NSImageInterpolationHigh)}];
        [NSGraphicsContext restoreGraphicsState];
        return QImage(bitmap.bitmapData,edge,edge,bitmap.bytesPerRow,QImage::Format_RGBA8888_Premultiplied).copy();
    }
}

bool DesktopBridge::setShortcut(const QString& sequence,bool stack,bool validateOnly) {
    if(auto message=AppSettings::validateShortcut(sequence); !message.isEmpty()) {error=message; return false;}
    auto* s=static_cast<MacState*>(native); error.clear();
    auto& hotkey=stack ? s->nextHotkey : s->hotkey;
    auto& configured=stack ? stackShortcut : shortcut;
    if(hotkey && configured==sequence) return true;
    if(sequence.isEmpty() && validateOnly) return true;
    if(sequence.isEmpty()) { if(hotkey) UnregisterEventHotKey(hotkey); hotkey=nullptr; configured.clear(); return true; }
    const QKeySequence parsed(sequence,QKeySequence::PortableText);
    if(parsed.count()!=1) {error="快捷键必须是一个组合"; return false;}
    const auto key=parsed[0].key(); const auto modifiers=parsed[0].keyboardModifiers();

    auto source=TISCopyCurrentKeyboardLayoutInputSource();
    auto data=source ? static_cast<CFDataRef>(TISGetInputSourceProperty(source,kTISPropertyUnicodeKeyLayoutData)) : nullptr;
    const QMap<int,int> special={{Qt::Key_Left,kVK_LeftArrow},{Qt::Key_Right,kVK_RightArrow},{Qt::Key_Up,kVK_UpArrow},{Qt::Key_Down,kVK_DownArrow},{Qt::Key_Space,kVK_Space},{Qt::Key_Tab,kVK_Tab},{Qt::Key_Return,kVK_Return},{Qt::Key_Backspace,kVK_Delete},{Qt::Key_Delete,kVK_ForwardDelete},{Qt::Key_Home,kVK_Home},{Qt::Key_End,kVK_End},{Qt::Key_PageUp,kVK_PageUp},{Qt::Key_PageDown,kVK_PageDown}};
    const int functionKeys[]={kVK_F1,kVK_F2,kVK_F3,kVK_F4,kVK_F5,kVK_F6,kVK_F7,kVK_F8,kVK_F9,kVK_F10,kVK_F11,kVK_F12,kVK_F13,kVK_F14,kVK_F15,kVK_F16,kVK_F17,kVK_F18,kVK_F19,kVK_F20};
    int code=key>=Qt::Key_F1 && key<=Qt::Key_F20 ? functionKeys[key-Qt::Key_F1] : special.value(key,-1);
    if(data && code<0) {
        auto layout=reinterpret_cast<const UCKeyboardLayout*>(CFDataGetBytePtr(data));
        for(int candidate=0;candidate<128;++candidate) {
            UInt32 dead=0; UniChar chars[4]; UniCharCount length=0;
            auto result=UCKeyTranslate(layout,candidate,kUCKeyActionDown,0,LMGetKbdType(),kUCKeyTranslateNoDeadKeysBit,&dead,4,&length,chars);
            if(result==noErr && length==1 && QChar(chars[0]).toUpper()==QChar(int(key))) {code=candidate; break;}
        }
    }
    if(source) CFRelease(source);
    if(code<0) {error="当前键盘布局无法映射此快捷键"; return false;}
    UInt32 nativeModifiers=0;
    if(modifiers & Qt::ControlModifier) nativeModifiers|=cmdKey;
    if(modifiers & Qt::AltModifier) nativeModifiers|=optionKey;
    if(modifiers & Qt::ShiftModifier) nativeModifiers|=shiftKey;
    if(modifiers & Qt::MetaModifier) nativeModifiers|=controlKey;
    CFArrayRef hotkeys=nullptr;
    if(CopySymbolicHotKeys(&hotkeys)!=noErr) {error="无法检查系统快捷键，原快捷键保持不变"; return false;}
    bool reserved=false;
    for(NSDictionary* item in (__bridge NSArray*)hotkeys) {
        if([item[(__bridge NSString*)kHISymbolicHotKeyEnabled] boolValue] && [item[(__bridge NSString*)kHISymbolicHotKeyCode] intValue]==code && [item[(__bridge NSString*)kHISymbolicHotKeyModifiers] unsignedIntValue]==nativeModifiers) {reserved=true; break;}
    }
    if(hotkeys) CFRelease(hotkeys);
    if(reserved) {error="该组合已被系统快捷键使用，请在系统设置中检查键盘快捷键；原快捷键保持不变"; return false;}
    EventHotKeyRef replacement=nullptr;
    auto result=RegisterEventHotKey(code,nativeModifiers,{'AICP',stack ? 2u : 1u},GetApplicationEventTarget(),0,&replacement);
    if(result!=noErr) {error=QString("快捷键被占用或不可注册（%1），原快捷键保留").arg(result); return false;}
    if(validateOnly) {UnregisterEventHotKey(replacement); return true;}
    if(hotkey) UnregisterEventHotKey(hotkey); hotkey=replacement; configured=sequence; return true;
}

QPair<QString,QString> DesktopBridge::recognize(const QImage& image) {
    if(image.isNull()) return {{},"图片不可用"};
    @autoreleasepool {
        const auto scaled=image.width()>4096 || image.height()>4096 ? image.scaled(4096,4096,Qt::KeepAspectRatio,Qt::SmoothTransformation) : image;
        QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly);
        if(!scaled.save(&buffer,"PNG")) return {{},"无法解码图片"};
        NSData* data=[NSData dataWithBytes:bytes.constData() length:bytes.size()];
        VNRecognizeTextRequest* request=[[VNRecognizeTextRequest alloc] init];
        request.recognitionLevel=VNRequestTextRecognitionLevelAccurate;
        request.recognitionLanguages=@[@"zh-Hans",@"en-US"]; request.usesLanguageCorrection=YES;
        VNImageRequestHandler* handler=[[VNImageRequestHandler alloc] initWithData:data options:@{}];
        NSError* error=nil;
        if(![handler performRequests:@[request] error:&error]) return {{},string(error.localizedDescription)};
        QStringList lines;
        for(VNRecognizedTextObservation* observation in request.results) {
            VNRecognizedText* candidate=[observation topCandidates:1].firstObject;
            if(candidate) lines.append(string(candidate.string));
        }
        return {lines.join("\n"),{}};
    }
}

void DesktopBridge::requestNext() {
    auto* s=static_cast<MacState*>(native); auto* app=NSWorkspace.sharedWorkspace.frontmostApplication;
    if(app.processIdentifier!=NSProcessInfo.processInfo.processIdentifier) s->target=app.processIdentifier;
    emit nextRequested();
}
bool DesktopBridge::setStackEnabled(bool enabled) {
    if(enabled) return setShortcut(stackShortcut,true);
    auto saved=stackShortcut; auto result=setShortcut("",true); stackShortcut=saved; return result;
}

// The material is below Qt's transparent content view, so it never receives input.
#include <QWindow>
#include <QGuiApplication>
void DesktopBridge::applyMaterial(QWindow* window) {
    if(QGuiApplication::platformName() != "cocoa") return;
    if(NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) window->setProperty("panelMotionEnabled",false);
    NSView* content=(__bridge NSView*)reinterpret_cast<void*>(window->winId());
    NSWindow* nativeWindow=content.window;
    nativeWindow.hidesOnDeactivate=NO;
    nativeWindow.opaque=NO; nativeWindow.backgroundColor=NSColor.clearColor;
    nativeWindow.hasShadow=NO;
    if(window->flags().testFlag(Qt::WindowStaysOnTopHint)) {
        nativeWindow.level=CGWindowLevelForKey(kCGDockWindowLevelKey)+1;
        nativeWindow.ignoresMouseEvents=NO;
        nativeWindow.acceptsMouseMovedEvents=YES;
    }
    const CGFloat radius=window->property("cornerRadius").isValid() ? window->property("cornerRadius").toDouble() : 20.0;
    if(@available(macOS 26.0,*)) {
        ClipboardGlassView* glass=nil;
        for(NSView* child in content.subviews) if([child isKindOfClass:ClipboardGlassView.class]) {glass=(ClipboardGlassView*)child;break;}
        if(!glass) {
            glass=[[ClipboardGlassView alloc] initWithFrame:content.bounds];
            glass.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
            [content addSubview:glass positioned:NSWindowBelow relativeTo:nil];
        }
        // Keep Regular's blur/tint, but crop its reflective rim outside the visible panel.
        glass.frame=NSInsetRect(content.bounds,-glassOverflow,-glassOverflow);
        glass.style=NSGlassEffectViewStyleRegular;glass.cornerRadius=0;glass.panelCornerRadius=radius;
        glass.appearance=[NSAppearance appearanceNamed:window->property("dark").toBool() ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
        glass.wantsLayer=YES;glass.layer.zPosition=-1;
        glass.needsLayout=YES;[glass layoutSubtreeIfNeeded];
        window->setProperty("nativeGlass",true);
        return;
    }
    NSVisualEffectView* material=nil;
    for(NSView* child in content.subviews) if([child isKindOfClass:ClipboardMaterialView.class]) {material=(NSVisualEffectView*)child;break;}
    if(!material) {
        material=[[ClipboardMaterialView alloc] initWithFrame:content.bounds];
        material.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
        [content addSubview:material positioned:NSWindowBelow relativeTo:nil];
    }
    material.frame=content.bounds;
    material.blendingMode=NSVisualEffectBlendingModeBehindWindow;
    material.state=NSVisualEffectStateActive;
    material.material=NSVisualEffectMaterialPopover;
    material.appearance=[NSAppearance appearanceNamed:window->property("dark").toBool() ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    // Mask the native material itself; do not flatten its backdrop with layer clipping.
    const CGFloat side=2*ceil(radius)+1;
    if(!material.maskImage || material.maskImage.size.width!=side) {
        NSImage* mask=[NSImage imageWithSize:NSMakeSize(side,side) flipped:NO drawingHandler:^BOOL(NSRect rect) {
            [NSColor.blackColor setFill];[[NSBezierPath bezierPathWithRoundedRect:rect xRadius:radius yRadius:radius] fill];return YES;
        }];
        mask.capInsets=NSEdgeInsetsMake(ceil(radius),ceil(radius),ceil(radius),ceil(radius));
        mask.resizingMode=NSImageResizingModeStretch;material.maskImage=mask;
    }
    material.wantsLayer=YES;material.layer.cornerRadius=0;material.layer.masksToBounds=NO;
    // Keep the backdrop inside the content tree, underneath Qt's Metal drawable.
    material.layer.zPosition=-1;
    window->setProperty("nativeGlass",true);

}

bool DesktopBridge::share(const Clip& clip,QWindow* window,const QRectF& anchor) {
    error.clear(); if(!window || QGuiApplication::platformName()!="cocoa") {error="当前窗口不支持系统分享"; return false;}
    NSArray* items=sharingItems(clip,error); if(!error.isEmpty()) return false;
    NSView* view=(__bridge NSView*)reinterpret_cast<void*>(window->winId());
    auto* state=static_cast<MacState*>(native);
    state->picker=[[NSSharingServicePicker alloc] initWithItems:items];
    state->sharingDelegate=[[ClipboardSharingDelegate alloc] init]; state->sharingDelegate.bridge=this;
    state->picker.delegate=state->sharingDelegate;
    const NSRect target=NSMakeRect(anchor.x(),view.isFlipped?anchor.y():view.bounds.size.height-anchor.y()-anchor.height(),anchor.width(),anchor.height());
    [state->picker showRelativeToRect:target ofView:view preferredEdge:view.isFlipped?NSMinYEdge:NSMaxYEdge];
    return true;
}

bool DesktopBridge::startNativeDrag(const Clip& clip,QWindow* window) {
    error.clear();
    auto* state=static_cast<MacState*>(native);
    NSEvent* event=state->lastDragEvent;
    if(!window || !event) {error="没有收到原生鼠标拖动事件，请从卡片正文拖动"; return false;}
    if(!(QGuiApplication::mouseButtons() & Qt::LeftButton)) {error="鼠标已松开，请按住卡片拖动"; return false;}
    NSArray<NSPasteboardItem*>* items=pasteboardItems(clip,error); if(!error.isEmpty()) return false;
    NSView* view=(__bridge NSView*)reinterpret_cast<void*>(window->winId());
    if(event.window!=view.window) {error="拖动来源窗口已改变，请重试"; return false;}
    state->dragSource=[[ClipboardDragSource alloc] init]; state->dragSource.bridge=this; state->dragSource.sourceView=view;
    NSMutableArray<NSDraggingItem*>* dragging=[NSMutableArray array];
    NSPoint point=[view convertPoint:event.locationInWindow fromView:nil];
    NSInteger offset=0;
    for(NSPasteboardItem* item in items) {
        [item setString:@"local" forType:@"com.trolltech.anymime.application--x-aitools-clipboard-origin"];
        [item setString:@"drag" forType:@"com.trolltech.qt.MimeTypeName"];
        NSDraggingItem* entry=[[NSDraggingItem alloc] initWithPasteboardWriter:item];
        NSData* data=[item dataForType:NSPasteboardTypePNG] ?: [item dataForType:NSPasteboardTypeTIFF];
        NSImage* image=data?[[NSImage alloc] initWithData:data]:nil;
        if(!image) image=[NSWorkspace.sharedWorkspace iconForContentType:UTTypeData];
        [entry setDraggingFrame:NSMakeRect(point.x+offset,point.y+offset,64,64) contents:image];
        [dragging addObject:entry]; offset+=4;
    }
    [view beginDraggingSessionWithItems:dragging event:event source:state->dragSource];
    return true;
}

QString DesktopBridge::chooseExcludedApp() {
    NSOpenPanel* panel=NSOpenPanel.openPanel;
    panel.title=@"选择不记录的应用"; panel.canChooseDirectories=NO; panel.canChooseFiles=YES;
    panel.allowsMultipleSelection=NO; panel.allowedContentTypes=@[UTTypeApplicationBundle];
    if([panel runModal]!=NSModalResponseOK) return {};
    auto bundle=[NSBundle bundleWithURL:panel.URL];
    if(!bundle.bundleIdentifier) {error="无法读取所选应用的标识"; emit problem(error); return {};}
    return string(bundle.bundleIdentifier);
}
QString DesktopBridge::applicationName(const QString& sourceId) const {
    NSURL* url=[NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:nativeString(sourceId)];
    if(!url) return sourceId;
    return string([NSFileManager.defaultManager displayNameAtPath:url.path]);
}

bool DesktopBridge::launchAtLogin() const {
    if(@available(macOS 13.0,*)) return SMAppService.mainAppService.status==SMAppServiceStatusEnabled;
    return false;
}
bool DesktopBridge::setLaunchAtLogin(bool enabled) {
    error.clear();
    if(@available(macOS 13.0,*)) {
        NSError* failure=nil;
        bool ok=enabled ? [SMAppService.mainAppService registerAndReturnError:&failure] : [SMAppService.mainAppService unregisterAndReturnError:&failure];
        if(!ok) {error=string(failure.localizedDescription); return false;}
        if(enabled && !launchAtLogin()) {error="请在系统设置 → 通用 → 登录项中允许 ClipMind，然后重新打开设置查看状态"; return false;}
        return true;
    }
    error="登录启动需要 macOS 13 或更新版本"; return false;
}
void DesktopBridge::playCaptureSound() { [[NSSound soundNamed:@"Pop"] play]; }

bool DesktopBridge::supportsWindowSharing() const {if(@available(macOS 15.0,*)) return false;return true;}
bool DesktopBridge::setWindowSharing(QWindow* window,bool allow) {
    if(!window) return false;
    NSView* view=(__bridge NSView*)reinterpret_cast<void*>(window->winId());
    if(!view.window) return false;
    view.window.sharingType=allow ? NSWindowSharingReadOnly : NSWindowSharingNone;
    return true;
}
