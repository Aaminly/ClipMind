#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "MacSettings.h"
#include "DesktopBridge.h"
#include "core/AppSettings.h"
#include "core/HistoryModel.h"
#include "core/AiClient.h"
#include "core/ICloudSync.h"
#include <QLocale>
#include <QDateTime>
#include <QKeySequence>

@interface CMSettingsDocument : NSStackView
@end
@implementation CMSettingsDocument
- (BOOL)isFlipped {return YES;}
@end

static NSString* ns(const QString& text) {return text.toNSString();}
static QString qs(NSString* text) {return QString::fromNSString(text ?: @"");}
static NSTextField* label(NSString* text,bool secondary=false) {
    auto* field=[NSTextField wrappingLabelWithString:text];
    field.font=[NSFont systemFontOfSize:secondary?11:13];
    field.textColor=secondary?NSColor.secondaryLabelColor:NSColor.labelColor;
    return field;
}
static NSStackView* stack(NSArray<NSView*>* views,NSUserInterfaceLayoutOrientation orientation=NSUserInterfaceLayoutOrientationVertical) {
    auto* result=[NSStackView stackViewWithViews:views];result.orientation=orientation;
    result.alignment=orientation==NSUserInterfaceLayoutOrientationVertical?NSLayoutAttributeLeading:NSLayoutAttributeCenterY;
    result.distribution=NSStackViewDistributionFill;result.spacing=10;return result;
}
static void fillWidth(NSView* child,NSView* parent) {
    child.translatesAutoresizingMaskIntoConstraints=NO;
    [child.widthAnchor constraintEqualToAnchor:parent.widthAnchor].active=YES;
}
static NSView* row(NSString* title,NSView* control,NSString* help=nil) {
    auto* words=stack(help?@[label(title),label(help,true)]:@[label(title)]);words.spacing=3;
    for(NSView* word in words.arrangedSubviews)fillWidth(word,words);
    auto* line=stack(@[words,control],NSUserInterfaceLayoutOrientationHorizontal);line.spacing=16;
    [words setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    [control setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    [control setContentCompressionResistancePriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    return line;
}

@class CMSettingsController;
@interface CMShortcutButton : NSButton
@property(nonatomic,weak) CMSettingsController* owner;
@property(nonatomic) BOOL recording;
- (void)stopRecording;
@end
@interface CMSettingsController : NSWindowController <NSWindowDelegate,NSTableViewDataSource,NSTableViewDelegate> {
    QVariantList conflictChoices;
}
@property(nonatomic) NSTextView* conflictText;
@property(nonatomic) NSImageView* conflictImage;
- (void)selectConflict:(NSPopUpButton*)sender;
@property(nonatomic,assign) MacSettings* bridge;
@property(nonatomic,assign) AppSettings* settings;
@property(nonatomic,assign) HistoryModel* history;
@property(nonatomic,assign) AiClient* ai;
@property(nonatomic,assign) DesktopBridge* desktop;
@property(nonatomic,assign) ICloudSync* syncService;
@property(nonatomic,copy) NSString* mcpCommand;
@property(nonatomic) NSInteger page;
@property(nonatomic) NSTableView* sidebar;
@property(nonatomic) NSTableView* excluded;
@property(nonatomic) NSViewController* detail;
@property(nonatomic) NSMutableDictionary<NSString*,NSControl*>* controls;
@property(nonatomic) NSMutableDictionary<NSString*,NSArray*>* options;
@property(nonatomic) NSTextField* feedback;
@property(nonatomic) NSView* syncActions;
@property(nonatomic) NSProgressIndicator* syncProgress;
@property(nonatomic) NSDictionary<NSString*,NSString*>* aiDraft;
- (void)buildPage;
- (void)sync;
- (void)act:(NSControl*)sender;
- (void)saveShortcut:(NSString*)key sequence:(NSString*)sequence;
@end

@implementation CMShortcutButton
- (BOOL)acceptsFirstResponder {return YES;}
- (void)stopRecording {
    if(!self.recording)return;
    self.recording=NO;self.owner.desktop->setShortcutRecording(false);[self.owner sync];
}
- (BOOL)resignFirstResponder {[self stopRecording];return [super resignFirstResponder];}
- (void)keyDown:(NSEvent*)event {
    if(!self.recording){[super keyDown:event];return;}
    if(event.isARepeat)return;
    const auto flags=event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask;
    if(event.keyCode==53){[self stopRecording];return;}
    if((event.keyCode==51 || event.keyCode==117) && !(flags & (NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption|NSEventModifierFlagShift))) {
        [self stopRecording];[self.owner saveShortcut:self.identifier sequence:@""];return;
    }
    NSString* chars=event.charactersIgnoringModifiers.uppercaseString;if(!chars.length)return;
    const unichar ch=[chars characterAtIndex:0];int key=ch;
    switch(ch) {
        case NSUpArrowFunctionKey:key=Qt::Key_Up;break;case NSDownArrowFunctionKey:key=Qt::Key_Down;break;
        case NSLeftArrowFunctionKey:key=Qt::Key_Left;break;case NSRightArrowFunctionKey:key=Qt::Key_Right;break;
        case NSHomeFunctionKey:key=Qt::Key_Home;break;case NSEndFunctionKey:key=Qt::Key_End;break;
        case NSPageUpFunctionKey:key=Qt::Key_PageUp;break;case NSPageDownFunctionKey:key=Qt::Key_PageDown;break;
        case '\r':key=Qt::Key_Return;break;case '\t':key=Qt::Key_Tab;break;
        case 0x7f:key=Qt::Key_Backspace;break;case NSDeleteFunctionKey:key=Qt::Key_Delete;break;
        default:if(ch>=NSF1FunctionKey && ch<=NSF35FunctionKey)key=Qt::Key_F1+ch-NSF1FunctionKey;
    }
    int modifiers=0;
    if(flags & NSEventModifierFlagCommand)modifiers|=Qt::ControlModifier;
    if(flags & NSEventModifierFlagControl)modifiers|=Qt::MetaModifier;
    if(flags & NSEventModifierFlagOption)modifiers|=Qt::AltModifier;
    if(flags & NSEventModifierFlagShift)modifiers|=Qt::ShiftModifier;
    const auto sequence=self.owner.settings->keySequence(key,modifiers);if(sequence.isEmpty())return;
    [self stopRecording];[self.owner saveShortcut:self.identifier sequence:ns(sequence)];
}
- (BOOL)performKeyEquivalent:(NSEvent*)event {
    if(self.recording){[self keyDown:event];return YES;}return [super performKeyEquivalent:event];
}
@end

@implementation CMSettingsController
- (void)loadWindow {
    NSWindow* window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,760,650)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable
        backing:NSBackingStoreBuffered defer:NO];
    window.identifier=@"ClipMindNativeSettings";window.title=@"ClipMind 设置";window.releasedWhenClosed=NO;window.delegate=self;
    window.minSize=NSMakeSize(700,560);window.frameAutosaveName=@"ClipMindNativeSettings";
    auto* split=[NSSplitViewController new];
    auto* side=[NSViewController new];auto* scroll=[NSScrollView new];
    self.sidebar=[NSTableView new];self.sidebar.headerView=nil;self.sidebar.rowHeight=36;
    self.sidebar.style=NSTableViewStyleSourceList;self.sidebar.dataSource=self;self.sidebar.delegate=self;
    self.sidebar.accessibilityLabel=@"设置分类";self.sidebar.allowsEmptySelection=NO;
    [self.sidebar addTableColumn:[[NSTableColumn alloc] initWithIdentifier:@"section"]];
    scroll.documentView=self.sidebar;scroll.drawsBackground=NO;side.view=scroll;
    auto* sideItem=[NSSplitViewItem sidebarWithViewController:side];sideItem.minimumThickness=175;sideItem.maximumThickness=220;sideItem.canCollapse=NO;
    self.detail=[NSViewController new];self.detail.view=[NSView new];
    [split addSplitViewItem:sideItem];[split addSplitViewItem:[NSSplitViewItem splitViewItemWithViewController:self.detail]];
    window.contentViewController=split;[window setContentSize:NSMakeSize(760,650)];self.window=window;[window center];
    [self.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:self.page] byExtendingSelection:NO];
    [self buildPage];
}
- (NSInteger)numberOfRowsInTableView:(NSTableView*)table {
    return table==self.sidebar?4:self.settings->values().value("excludedApps").toStringList().size();
}
- (NSView*)tableView:(NSTableView*)table viewForTableColumn:(NSTableColumn*)column row:(NSInteger)index {
    auto* cell=[NSTableCellView new];
    NSString* text;
    if(table==self.sidebar)text=@[@"通用",@"隐私",@"键盘快捷键",@"MCP 与 AI 工具"][index];
    else {const auto ids=self.settings->values().value("excludedApps").toStringList();text=ns(self.desktop->applicationName(ids.at(index)));}
    auto* title=[NSTextField labelWithString:text];title.translatesAutoresizingMaskIntoConstraints=NO;cell.textField=title;[cell addSubview:title];
    [title.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor].active=YES;
    [title.trailingAnchor constraintLessThanOrEqualToAnchor:cell.trailingAnchor constant:-6].active=YES;
    if(table==self.sidebar) {
        auto* icon=[NSImageView imageViewWithImage:[NSImage imageWithSystemSymbolName:@[@"gearshape",@"hand.raised",@"keyboard",@"sparkles"][index] accessibilityDescription:nil]];
        icon.translatesAutoresizingMaskIntoConstraints=NO;cell.imageView=icon;[cell addSubview:icon];
        [NSLayoutConstraint activateConstraints:@[[icon.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:8],[icon.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],[icon.widthAnchor constraintEqualToConstant:18],[icon.heightAnchor constraintEqualToConstant:18],[title.leadingAnchor constraintEqualToAnchor:icon.trailingAnchor constant:10]]];
    } else [title.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:8].active=YES;
    return cell;
}
- (void)tableViewSelectionDidChange:(NSNotification*)note {
    if(note.object==self.sidebar && self.sidebar.selectedRow>=0 && self.page!=self.sidebar.selectedRow) {
        self.page=self.sidebar.selectedRow;[self buildPage];emit self.bridge->pageChanged();
    } else if(note.object==self.excluded) self.controls[@"removeExcluded"].enabled=self.excluded.selectedRow>=0;
}
- (void)windowWillClose:(NSNotification*)note {
    [self.window makeFirstResponder:nil];self.desktop->setShortcutRecording(false);
    [self.window orderOut:nil];emit self.bridge->visibleChanged();
}
- (void)windowDidResignKey:(NSNotification*)note {[self.window makeFirstResponder:nil];}
- (NSButton*)button:(NSString*)title key:(NSString*)key {
    auto* button=[NSButton buttonWithTitle:title target:self action:@selector(act:)];
    button.identifier=key;button.accessibilityLabel=title;self.controls[key]=button;return button;
}
- (NSSwitch*)toggle:(NSString*)key label:(NSString*)title {
    auto* toggle=[NSSwitch new];toggle.target=self;toggle.action=@selector(act:);toggle.identifier=key;
    toggle.accessibilityLabel=title;self.controls[key]=toggle;return toggle;
}
- (NSPopUpButton*)menu:(NSString*)key titles:(NSArray<NSString*>*)titles values:(NSArray*)values {
    auto* menu=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [menu addItemsWithTitles:titles];menu.target=self;menu.action=@selector(act:);menu.identifier=key;
    self.controls[key]=menu;self.options[key]=values;return menu;
}
- (NSView*)toggleRow:(NSString*)title key:(NSString*)key help:(NSString*)help {
    return row(title,[self toggle:key label:title],help);
}
- (NSBox*)group:(NSString*)title rows:(NSArray<NSView*>*)rows {
    auto* box=[NSBox new];box.title=title;box.titlePosition=title.length?NSAtTop:NSNoTitle;
    box.contentViewMargins=NSMakeSize(12,12);
    auto* contents=stack(rows);contents.translatesAutoresizingMaskIntoConstraints=NO;contents.spacing=14;
    [box.contentView addSubview:contents];
    [NSLayoutConstraint activateConstraints:@[[contents.leadingAnchor constraintEqualToAnchor:box.contentView.leadingAnchor],[contents.trailingAnchor constraintEqualToAnchor:box.contentView.trailingAnchor],[contents.topAnchor constraintEqualToAnchor:box.contentView.topAnchor],[contents.bottomAnchor constraintEqualToAnchor:box.contentView.bottomAnchor]]];
    for(NSView* view in rows)fillWidth(view,contents);
    return box;
}
- (CMShortcutButton*)shortcut:(NSString*)key label:(NSString*)title {
    auto* button=[[CMShortcutButton alloc] initWithFrame:NSZeroRect];button.bezelStyle=NSBezelStyleRounded;
    button.owner=self;button.target=self;button.action=@selector(act:);button.identifier=key;button.accessibilityLabel=title;
    [button.widthAnchor constraintGreaterThanOrEqualToConstant:130].active=YES;self.controls[key]=button;return button;
}
- (NSTextField*)field:(NSString*)key placeholder:(NSString*)placeholder secure:(BOOL)secure {
    NSTextField* field=secure?[NSSecureTextField new]:[NSTextField new];field.placeholderString=placeholder;
    field.identifier=key;field.accessibilityLabel=placeholder;self.controls[key]=field;return field;
}
- (void)buildPage {
    [self.window makeFirstResponder:nil];self.desktop->setShortcutRecording(false);
    if(self.controls[@"aiEndpoint"])self.aiDraft=@{
        @"endpoint":((NSTextField*)self.controls[@"aiEndpoint"]).stringValue,
        @"model":((NSTextField*)self.controls[@"aiModel"]).stringValue,
        @"key":((NSTextField*)self.controls[@"aiKey"]).stringValue};
    self.controls=[NSMutableDictionary new];self.options=[NSMutableDictionary new];self.excluded=nil;
    self.feedback=label(@"",true);
    NSMutableArray<NSView*>* groups=[NSMutableArray new];
    if(self.page==0) {
        [groups addObject:[self group:@"" rows:@[
            [self toggleRow:@"登录时打开" key:@"launchAtLogin" help:nil],
            [self toggleRow:@"后台运行" key:@"backgroundCapture" help:nil],
            [self toggleRow:@"音效" key:@"soundEnabled" help:nil],
            row(@"外观",[self menu:@"theme" titles:@[@"跟随系统",@"浅色",@"深色"] values:@[@"system",@"light",@"dark"]])]]];
        auto* plain=[NSButton checkboxWithTitle:@"始终以纯文本粘贴" target:self action:@selector(act:)];plain.identifier=@"plainText";self.controls[@"plainText"]=plain;
        [groups addObject:[self group:@"粘贴项目" rows:@[
            row(@"粘贴到",[self menu:@"destination" titles:@[@"当前活动应用",@"系统剪贴板"] values:@[@"application",@"clipboard"]]),
            label(@"粘贴到活动应用，或先复制到系统剪贴板再手动粘贴。",true),plain]]];
        [groups addObject:[self group:@"保留历史" rows:@[
            row(@"保留时间",[self menu:@"keepDays" titles:@[@"1 天",@"1 周",@"1 个月",@"1 年",@"永久"] values:@[@1,@7,@30,@365,@0]]),
            row(@"清除未收藏的记录",[self button:@"删除历史…" key:@"clearHistory"])]]];
        auto* syncStatus=label(@"已关闭",true);syncStatus.identifier=@"syncStatus";self.controls[@"syncStatus"]=syncStatus;
        auto* syncUsage=label(@"",true);syncUsage.identifier=@"syncUsage";self.controls[@"syncUsage"]=syncUsage;
        self.syncProgress=[NSProgressIndicator new];self.syncProgress.style=NSProgressIndicatorStyleBar;
        self.syncProgress.indeterminate=NO;self.syncProgress.minValue=0;self.syncProgress.maxValue=100;
        self.syncProgress.identifier=@"syncProgress";self.syncProgress.accessibilityLabel=@"本轮同步进度";
        [self.syncProgress.heightAnchor constraintEqualToConstant:6].active=YES;
        self.syncActions=row(@"",stack(@[[self button:@"重试" key:@"syncRetry"],[self button:@"授权访问…" key:@"syncAuthorize"],[self button:@"查看冲突…" key:@"syncConflicts"]],NSUserInterfaceLayoutOrientationHorizontal));
        [groups addObject:[self group:@"同步" rows:@[
            [self toggleRow:@"iCloud 同步" key:@"icloudSync" help:@"在使用同一 Apple 账户的 Mac 之间同步文本、图片、收藏夹和 Wiki。文件和文件夹仅保留在本机。"],
            row(@"同步范围",[self menu:@"icloudScope" titles:@[@"同步所有记录",@"仅同步收藏记录"] values:@[@"all",@"favorites"]]),
            label(@"收藏包括已收藏或加入收藏夹的记录；Wiki 始终同步。切换范围不会删除已上传内容。",true),
            syncStatus,self.syncProgress,syncUsage,
            self.syncActions,
            label(@"占用你的 iCloud 储存空间。关闭只停止后续同步，不删除已上传内容。",true),
            row(@"云端数据",[self button:@"删除同步数据…" key:@"syncDelete"])]]];
    } else if(self.page==1) {
        [groups addObject:[self group:@"隐私" rows:@[
            [self toggleRow:@"在屏幕共享期间显示" key:@"showDuringSharing" help:self.desktop->supportsWindowSharing()?@"决定共享屏幕时是否展示剪贴板窗口。":@"当前 macOS 不支持可靠的屏幕捕获排除。"],
            [self toggleRow:@"生成链接预览" key:@"linkPreviews" help:@"会访问原始网址，可能影响一次性或敏感链接。"]]]];
        self.controls[@"showDuringSharing"].enabled=self.desktop->supportsWindowSharing();
        [groups addObject:[self group:@"内容过滤" rows:@[
            [self toggleRow:@"忽略机密内容" key:@"ignoreConfidential" help:@"不保存应用标记为机密的剪贴板数据。"],
            [self toggleRow:@"忽略临时内容" key:@"ignoreTransient" help:@"不保存其他应用生成的瞬时数据。"]]]];
        self.excluded=[NSTableView new];self.excluded.headerView=nil;self.excluded.rowHeight=28;
        self.excluded.dataSource=self;self.excluded.delegate=self;self.excluded.accessibilityLabel=@"忽略应用";
        [self.excluded addTableColumn:[[NSTableColumn alloc] initWithIdentifier:@"application"]];
        auto* scroll=[NSScrollView new];scroll.borderType=NSBezelBorder;scroll.hasVerticalScroller=YES;scroll.documentView=self.excluded;
        [scroll.heightAnchor constraintEqualToConstant:120].active=YES;
        auto* actions=stack(@[[self button:@"添加…" key:@"addExcluded"],[self button:@"移除" key:@"removeExcluded"]],NSUserInterfaceLayoutOrientationHorizontal);
        [groups addObject:[self group:@"忽略应用" rows:@[scroll,row(@"",actions),label(@"从系统应用选择器添加，不记录这些应用复制的内容。",true)]]];
    } else if(self.page==2) {
        [groups addObject:[self group:@"呼出窗口" rows:@[
            row(@"打开剪贴板",[self shortcut:@"shortcut" label:@"打开剪贴板快捷键"]),
            row(@"打开粘贴队列",[self shortcut:@"stackShortcut" label:@"打开粘贴队列快捷键"])]]];
        [groups addObject:[self group:@"收藏夹" rows:@[
            row(@"下一个收藏夹",[self shortcut:@"nextBoardShortcut" label:@"下一个收藏夹快捷键"]),
            row(@"上一个收藏夹",[self shortcut:@"previousBoardShortcut" label:@"上一个收藏夹快捷键"])]]];
        [groups addObject:[self group:@"粘贴修饰键" rows:@[
            row(@"快速粘贴（+ 1…9）",[self menu:@"quickPasteModifier" titles:@[@"⌘ Command",@"⌥ Option",@"⌃ Control"] values:@[@(Qt::ControlModifier),@(Qt::AltModifier),@(Qt::MetaModifier)]]),
            row(@"纯文本模式",[self menu:@"plainModifier" titles:@[@"⇧ Shift",@"⌥ Option",@"⌃ Control"] values:@[@(Qt::ShiftModifier),@(Qt::AltModifier),@(Qt::MetaModifier)]])]]];
        [groups addObject:label(@"点击快捷键后直接按键。Esc 取消，Delete 清除。\n冲突时保留原快捷键；通过校验后立即生效。",true)];
        [groups addObject:row(@"",[self button:@"恢复默认…" key:@"resetShortcuts"])];
    } else {
        auto* endpoint=[self field:@"aiEndpoint" placeholder:@"AI API 地址" secure:NO];endpoint.stringValue=self.aiDraft[@"endpoint"] ?: ns(self.ai->endpoint());
        auto* model=[self field:@"aiModel" placeholder:@"AI 模型名称" secure:NO];model.stringValue=self.aiDraft[@"model"] ?: ns(self.ai->model());
        auto* key=[self field:@"aiKey" placeholder:self.ai->hasKey()?@"已保存，留空保留":@"AI API 密钥" secure:YES];key.stringValue=self.aiDraft[@"key"] ?: @"";
        auto* actions=stack(@[[self button:@"移除密钥" key:@"clearKey"],[self button:@"保存" key:@"saveAi"]],NSUserInterfaceLayoutOrientationHorizontal);
        [groups addObject:[self group:@"AI 生成" rows:@[
            label(@"选中记录后，在右键菜单使用 AI 粘贴或多条合成。",true),
            label(@"API 地址"),endpoint,label(@"兼容 Chat Completions；可填写基础地址或完整接口地址。",true),
            label(@"模型名称"),model,label(@"API 密钥"),key,
            label(@"密钥保存在系统凭据存储中。点击生成时，仅向此地址发送所选文本和指令。",true),row(@"",actions)]]];
        [groups addObject:[self group:@"MCP 访问权限" rows:@[
            row(@"允许本机 AI 客户端",[self menu:@"mcpAccess" titles:@[@"关闭",@"只读",@"读取与新建文本"] values:@[@"disabled",@"read",@"write"]]),
            label(@"权限扩大前确认；关闭权限后，已有连接的后续请求也会被拒绝。",true)]]];
        auto* command=label(self.mcpCommand);command.selectable=YES;command.font=[NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
        [groups addObject:[self group:@"MCP 连接方式" rows:@[label(@"本机 stdio，不开放网络端口。",true),command,row(@"",[self button:@"复制路径" key:@"copyMcp"])]]];
    }
    [groups addObject:self.feedback];
    auto* content=[CMSettingsDocument stackViewWithViews:groups];content.orientation=NSUserInterfaceLayoutOrientationVertical;content.alignment=NSLayoutAttributeLeading;content.distribution=NSStackViewDistributionFill;content.spacing=20;content.edgeInsets=NSEdgeInsetsMake(24,24,24,24);
    auto* scroll=[NSScrollView new];scroll.hasVerticalScroller=YES;scroll.drawsBackground=NO;scroll.documentView=content;
    content.translatesAutoresizingMaskIntoConstraints=NO;
    [NSLayoutConstraint activateConstraints:@[[content.topAnchor constraintEqualToAnchor:scroll.contentView.topAnchor],[content.leadingAnchor constraintEqualToAnchor:scroll.contentView.leadingAnchor],[content.widthAnchor constraintEqualToAnchor:scroll.contentView.widthAnchor]]];
    for(NSView* group in groups) {
        group.translatesAutoresizingMaskIntoConstraints=NO;
        [group.widthAnchor constraintEqualToAnchor:content.widthAnchor constant:-48].active=YES;
    }
    NSView* host=self.detail.view;
    for(NSView* previous in host.subviews.copy)[previous removeFromSuperview];
    scroll.translatesAutoresizingMaskIntoConstraints=NO;[host addSubview:scroll];
    [NSLayoutConstraint activateConstraints:@[[scroll.leadingAnchor constraintEqualToAnchor:host.leadingAnchor],[scroll.trailingAnchor constraintEqualToAnchor:host.trailingAnchor],[scroll.topAnchor constraintEqualToAnchor:host.topAnchor],[scroll.bottomAnchor constraintEqualToAnchor:host.bottomAnchor]]];
    [self sync];
}
- (void)sync {
    if(!self.bridge || !self.window)return;
    const auto values=self.settings->values();const auto theme=values.value("theme").toString();
    self.window.appearance=theme=="system"?nil:[NSAppearance appearanceNamed:theme=="dark"?NSAppearanceNameDarkAqua:NSAppearanceNameAqua];
    for(NSString* key in self.controls) {
        NSControl* control=self.controls[key];const auto value=values.value(qs(key));
        if([control isKindOfClass:CMShortcutButton.class]) {
            auto* button=(CMShortcutButton*)control;
            if(!button.recording)button.title=ns(self.settings->shortcutLabel(value.toString()));
        } else if([control isKindOfClass:NSSwitch.class])((NSSwitch*)control).state=value.toBool()?NSControlStateValueOn:NSControlStateValueOff;
        else if([key isEqualToString:@"plainText"])((NSButton*)control).state=value.toBool()?NSControlStateValueOn:NSControlStateValueOff;
        else if([control isKindOfClass:NSPopUpButton.class]) {
            NSArray* choices=self.options[key];NSInteger index=-1;
            for(NSUInteger i=0;i<choices.count;i++)if(qs([choices[i] description])==value.toString()){index=i;break;}
            [(NSPopUpButton*)control selectItemAtIndex:index];
        }
    }
    [self.excluded reloadData];self.controls[@"removeExcluded"].enabled=self.excluded.selectedRow>=0;
    if(self.controls[@"icloudSync"]){
        const auto state=self.syncService?self.syncService->status():QVariantMap{};
        const auto phase=state.value("phase","off").toString();
        self.controls[@"icloudSync"].enabled=self.syncService!=nullptr && phase!="deleting";
        self.controls[@"icloudScope"].enabled=self.controls[@"icloudSync"].enabled;
        self.controls[@"syncDelete"].enabled=self.controls[@"icloudSync"].enabled;
        ((NSSwitch*)self.controls[@"icloudSync"]).state=state.value("enabled",false).toBool()?NSControlStateValueOn:NSControlStateValueOff;
        QString text=QMap<QString,QString>{{"off","已关闭"},{"preparing","正在统计同步记录…"},{"syncing","正在统计同步记录…"},{"waiting","正在等待 iCloud 确认"},{"idle","本轮同步完成"},{"error","同步已暂停"},{"deleting","正在停止同步并删除云端数据…"},{"cleared","已删除云端同步文件，同步已关闭；本地记录保留"}}.value(phase);
        const int completed=state.value("completed").toInt(),total=state.value("total").toInt();
        const bool showProgress=state.contains("total") && phase!="off" && phase!="cleared" && phase!="deleting";
        self.syncProgress.hidden=!showProgress;
        if(showProgress){
            const int percent=(phase=="idle" || phase=="syncing") && completed==total?100:(total?qMin(99,int(100LL*completed/total)):0);
            self.syncProgress.doubleValue=percent;
            text=QString("同步进度：%1% · 已完成 %2/%3 条").arg(percent).arg(completed).arg(total);
            if(phase=="idle")text+="\n本机本轮已完成，不代表其他 Mac 已接收";
            else if(phase=="waiting" && state.value("error").toString().isEmpty())text+="\n等待 iCloud 确认，已完成进度保留";
        }
        if(!state.value("error").toString().isEmpty())text+="\n"+state.value("error").toString();
        const auto time=state.value("lastProcessed").toDateTime();if(time.isValid())text+="\n最近处理："+QLocale().toString(time,QLocale::ShortFormat);
        ((NSTextField*)self.controls[@"syncStatus"]).stringValue=ns(text);
        ((NSTextField*)self.controls[@"syncUsage"]).stringValue=ns(phase=="cleared"?QString("iCloud 空间统计可能稍后更新"):state.contains("lastProcessed")?QString("%1：约 %2（本应用数据）").arg(state.value("usageComplete").toBool()?"同步数据":"已发现",QLocale().formattedDataSize(state.value("bytes").toLongLong())):QString("开启后统计同步数据占用"));
        self.controls[@"syncAuthorize"].hidden=phase!="error" || !state.value("enabled").toBool();
        self.controls[@"syncRetry"].hidden=!state.value("canRetry").toBool();
        self.controls[@"syncConflicts"].hidden=!self.syncService || self.syncService->conflicts().isEmpty();
        self.syncActions.hidden=self.controls[@"syncRetry"].hidden && self.controls[@"syncAuthorize"].hidden && self.controls[@"syncConflicts"].hidden;
    }
    self.controls[@"saveAi"].enabled=!self.ai->busy();self.controls[@"clearKey"].enabled=self.ai->hasKey() && !self.ai->busy();
}
- (void)selectConflict:(NSPopUpButton*)sender {
    const auto index=sender.indexOfSelectedItem;if(index<0 || index>=conflictChoices.size() || !self.syncService)return;
    const auto choice=conflictChoices[index].toMap(),fields=choice["record"].toMap()["fields"].toMap(),content=fields["content"].toMap()["value"].toMap();
    self.conflictText.string=ns(content.value("body",content.value("text")).toString());
    const auto bytes=self.syncService->conflictImage(choice["id"].toString());
    self.conflictImage.image=bytes.isEmpty()?nil:[[NSImage alloc] initWithData:[NSData dataWithBytes:bytes.constData() length:bytes.size()]];
    self.conflictImage.hidden=bytes.isEmpty();
}
- (void)alert:(NSString*)title message:(NSString*)message {
    auto* alert=[NSAlert new];alert.messageText=title;alert.informativeText=message;[alert addButtonWithTitle:@"好"];
    [alert beginSheetModalForWindow:self.window completionHandler:nil];
}
- (void)confirm:(NSString*)title message:(NSString*)message action:(void(^)(void))action {
    auto* alert=[NSAlert new];alert.messageText=title;alert.informativeText=message;alert.alertStyle=NSAlertStyleWarning;
    [alert addButtonWithTitle:@"取消"];[alert addButtonWithTitle:@"确认"];
    [alert beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){if(!self.bridge)return;if(response==NSAlertSecondButtonReturn)action();[self sync];}];
}
- (void)save:(NSString*)key value:(const QVariant&)value {
    if(!self.settings->setValue(qs(key),value))[self alert:@"无法保存设置" message:ns(self.settings->error())];
    [self sync];
}
- (void)saveShortcut:(NSString*)key sequence:(NSString*)sequence {
    const auto setting=qs(key),value=qs(sequence);
    auto error=self.settings->shortcutConflict(value,setting);
    if(!error.isEmpty()){[self alert:@"快捷键冲突" message:ns(error)];return;}
    const auto old=self.settings->values().value(setting).toString();const bool global=setting=="shortcut" || setting=="stackShortcut";
    if(!self.desktop->setShortcut(value,setting=="stackShortcut",!global)){[self alert:@"无法设置快捷键" message:ns(self.desktop->lastError())];return;}
    if(!self.settings->setValue(setting,value)) {
        error=self.settings->error();
        if(global && !self.desktop->setShortcut(old,setting=="stackShortcut"))error+="；"+self.desktop->lastError();
        [self alert:@"无法保存快捷键" message:ns(error)];
    }
    [self sync];
}
- (void)act:(NSControl*)sender {
    NSString* key=sender.identifier;
    if([key isEqualToString:@"icloudSync"]){if(self.syncService)self.syncService->requestEnabled(((NSSwitch*)sender).state==NSControlStateValueOn);[self sync];return;}
    if([key isEqualToString:@"icloudScope"]){
        const auto index=((NSPopUpButton*)sender).indexOfSelectedItem;
        if(self.syncService && index>=0 && index<2)self.syncService->setScope(index==0?"all":"favorites");[self sync];return;
    }
    if([key isEqualToString:@"syncDelete"]){
        if(!self.syncService)return;
        [self confirm:@"删除 iCloud 中的同步数据？" message:@"将停止本机同步，并删除 iCloud 中 ClipMind 的记录、收藏夹、Wiki 和附件。本机历史和 Wiki 保留，删除后同步保持关闭。\n\n请先关闭其他 Mac 上的 ClipMind 同步，否则它们可能重新上传。此操作无法撤销。" action:^{if(self.syncService)self.syncService->deleteCloudData();}];return;
    }
    if([key isEqualToString:@"syncAuthorize"]){if(self.syncService)self.syncService->authorizeAccess();return;}
    if([key isEqualToString:@"syncRetry"]){if(self.syncService)self.syncService->retry();return;}
    if([key isEqualToString:@"syncConflicts"]){
        const auto choices=self.syncService?self.syncService->conflicts():QVariantList{};if(choices.isEmpty())return;
        conflictChoices=choices;
        auto* alert=[NSAlert new];alert.messageText=@"同步冲突版本";alert.informativeText=@"原内容已保留。选择一个版本，恢复为新记录；现有内容不被覆盖。";
        auto* menu=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(0,0,360,28) pullsDown:NO];
        for(const auto& choice:choices){const auto fields=choice.toMap()["record"].toMap()["fields"].toMap();
            auto title=fields["title"].toMap()["value"].toString();if(title.isEmpty())title=fields["content"].toMap()["value"].toMap()["title"].toString();
            [menu addItemWithTitle:ns((title.isEmpty()?QString("冲突版本"):title).left(80))];}
        auto* scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(0,0,360,160)];scroll.hasVerticalScroller=YES;
        self.conflictText=[[NSTextView alloc] initWithFrame:NSMakeRect(0,0,360,160)];self.conflictText.editable=NO;self.conflictText.richText=NO;
        self.conflictText.textColor=NSColor.labelColor;self.conflictText.backgroundColor=NSColor.textBackgroundColor;
        self.conflictText.autoresizingMask=NSViewWidthSizable;self.conflictText.textContainer.widthTracksTextView=YES;scroll.documentView=self.conflictText;
        [scroll.widthAnchor constraintEqualToConstant:360].active=YES;[scroll.heightAnchor constraintEqualToConstant:160].active=YES;
        self.conflictImage=[[NSImageView alloc] initWithFrame:NSMakeRect(0,0,360,180)];self.conflictImage.imageScaling=NSImageScaleProportionallyDown;
        [self.conflictImage.widthAnchor constraintEqualToConstant:360].active=YES;[self.conflictImage.heightAnchor constraintEqualToConstant:180].active=YES;
        menu.target=self;menu.action=@selector(selectConflict:);[self selectConflict:menu];
        alert.accessoryView=stack(@[menu,scroll,self.conflictImage]);[alert addButtonWithTitle:@"恢复为新记录"];[alert addButtonWithTitle:@"取消"];
        [alert beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
            self.conflictText=nil;self.conflictImage=nil;
            if(response!=NSAlertFirstButtonReturn || !self.bridge || !self.syncService)return;
            const auto index=menu.indexOfSelectedItem;if(index>=0 && index<choices.size()){const auto item=choices[index].toMap();self.syncService->restoreConflict(item["type"].toString(),item["id"].toString());}
        }];return;
    }
    if([sender isKindOfClass:CMShortcutButton.class]) {
        auto* recorder=(CMShortcutButton*)sender;[self.window makeFirstResponder:recorder];
        recorder.recording=YES;recorder.title=@"按下快捷键…";self.desktop->setShortcutRecording(true);return;
    }
    [self.window makeFirstResponder:nil];
    if([key isEqualToString:@"addExcluded"]) {
        auto* picker=[NSOpenPanel openPanel];picker.canChooseFiles=YES;picker.canChooseDirectories=NO;picker.allowsMultipleSelection=NO;picker.allowedContentTypes=@[UTTypeApplicationBundle];picker.directoryURL=[NSURL fileURLWithPath:@"/Applications"];
        [picker beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
            if(!self.bridge || response!=NSModalResponseOK)return;
            NSString* identifier=[NSBundle bundleWithURL:picker.URL].bundleIdentifier;
            if(!identifier.length){[self alert:@"无法添加应用" message:@"所选应用没有有效的应用标识。"];return;}
            auto apps=self.settings->values().value("excludedApps").toStringList();if(!apps.contains(qs(identifier)))apps.append(qs(identifier));
            [self save:@"excludedApps" value:apps];
        }];return;
    }
    if([key isEqualToString:@"removeExcluded"]) {
        auto apps=self.settings->values().value("excludedApps").toStringList();const auto index=self.excluded.selectedRow;
        if(index>=0 && index<apps.size()){apps.removeAt(index);[self.excluded deselectAll:nil];[self save:@"excludedApps" value:apps];}return;
    }
    if([key isEqualToString:@"copyMcp"]){self.desktop->copyText(qs(self.mcpCommand));self.feedback.stringValue=@"已复制路径";return;}
    if([key isEqualToString:@"saveAi"]) {
        auto* address=(NSTextField*)self.controls[@"aiEndpoint"];auto* model=(NSTextField*)self.controls[@"aiModel"];auto* secret=(NSTextField*)self.controls[@"aiKey"];
        if(self.ai->saveConfiguration(qs(address.stringValue),qs(model.stringValue),qs(secret.stringValue))){self.aiDraft=nil;address.stringValue=ns(self.ai->endpoint());model.stringValue=ns(self.ai->model());secret.stringValue=@"";secret.placeholderString=self.ai->hasKey()?@"已保存，留空保留":@"AI API 密钥";self.feedback.stringValue=@"已保存";}
        else [self alert:@"无法保存 AI 配置" message:ns(self.ai->error())];return;
    }
    if([key isEqualToString:@"clearKey"]) {
        if(self.ai->clearKey()){self.aiDraft=nil;((NSTextField*)self.controls[@"aiKey"]).stringValue=@"";self.feedback.stringValue=@"已移除密钥";}
        else [self alert:@"无法移除密钥" message:ns(self.ai->error())];return;
    }
    if([key isEqualToString:@"clearHistory"]) {
        NSString* message=self.settings->values().value("icloudSync").toBool()?@"删除全部未收藏历史记录，并同步删除其他设备上的对应记录。收藏夹内容保留，此操作无法撤销。":@"删除全部未收藏历史记录。收藏夹内容保留。若曾启用 iCloud 同步，删除会在下次同步时传播到其他设备。此操作无法撤销。";
        [self confirm:@"删除历史？" message:message action:^{if(!self.history->clearHistory())[self alert:@"无法删除历史" message:ns(self.history->status())];}];return;
    }
    if([key isEqualToString:@"resetShortcuts"]) {
        [self confirm:@"恢复默认快捷键？" message:@"将替换当前的快捷键和粘贴修饰键。" action:^{
            const auto defaults=self.settings->shortcutDefaults(),old=self.settings->values();auto error=self.settings->shortcutSettingsConflict(defaults);
            if(!error.isEmpty()){[self alert:@"快捷键冲突" message:ns(error)];return;}
            if(!self.desktop->setShortcuts(defaults.value("shortcut").toString(),defaults.value("stackShortcut").toString())){[self alert:@"无法设置快捷键" message:ns(self.desktop->lastError())];return;}
            if(!self.settings->setValues(defaults)) {
                error=self.settings->error();if(!self.desktop->setShortcuts(old.value("shortcut").toString(),old.value("stackShortcut").toString()))error+="；"+self.desktop->lastError();
                [self alert:@"无法保存快捷键" message:ns(error)];
            }
        }];return;
    }
    QVariant value;
    if([sender isKindOfClass:NSPopUpButton.class]) {
        const NSInteger index=((NSPopUpButton*)sender).indexOfSelectedItem;if(index<0)return;
        id option=self.options[key][index];value=[option isKindOfClass:NSNumber.class]?QVariant([option intValue]):QVariant(qs(option));
    } else if([sender isKindOfClass:NSSwitch.class])value=((NSSwitch*)sender).state==NSControlStateValueOn;
    else value=((NSButton*)sender).state==NSControlStateValueOn;
    if([key isEqualToString:@"launchAtLogin"]) {
        if(self.desktop->setLaunchAtLogin(value.toBool()))[self save:key value:value];
        else {[self alert:@"无法更新登录启动" message:ns(self.desktop->lastError())];[self sync];}return;
    }
    if([key isEqualToString:@"quickPasteModifier"] || [key isEqualToString:@"plainModifier"]) {
        auto error=self.settings->shortcutSettingsConflict({{qs(key),value}});
        if(!error.isEmpty()){[self alert:@"快捷键冲突" message:ns(error)];[self sync];return;}
    }
    NSString* message=nil;
    if([key isEqualToString:@"keepDays"] && value.toInt()!=0 && value!=self.settings->values().value("keepDays"))message=[NSString stringWithFormat:@"设置后将删除超过 %d 天的未收藏记录；收藏夹内容保留，此操作无法撤销。",value.toInt()];
    else if([key isEqualToString:@"showDuringSharing"] && value.toBool())message=@"开启后，屏幕共享或录制可能包含剪贴板内容。是否允许？";
    else if([key isEqualToString:@"linkPreviews"] && value.toBool())message=@"开启后将访问新复制链接的原始网址以读取页面标题，可能触发一次性链接。不会发送其他历史内容。是否允许？";
    else if([key isEqualToString:@"ignoreConfidential"] && !value.toBool())message=@"关闭后会记录应用标记为机密的数据。内置密码应用排除仍然保留。是否关闭？";
    else if([key isEqualToString:@"mcpAccess"] && value.toString()!="disabled")message=[NSString stringWithFormat:@"允许你配置的本机 AI 客户端读取全部未删除记录的文本及收藏夹信息。%@\n客户端使用本机 stdio 连接，不开放网络端口。关闭权限后，已有连接的后续请求也会被拒绝。",value.toString()=="write"?@"另允许新建文本。":@"不允许新建文本。"];
    if(message){[self sync];[self confirm:@"确认设置变更" message:message action:^{[self save:key value:value];}];}
    else [self save:key value:value];
}
@end

MacSettings::MacSettings(AppSettings* settings,HistoryModel* history,AiClient* ai,DesktopBridge* desktop,const QString& command,QObject* parent):QObject(parent) {
    auto* native=[[CMSettingsController alloc] initWithWindow:nil];native.bridge=this;native.settings=settings;native.history=history;native.ai=ai;native.desktop=desktop;native.mcpCommand=ns(command);
    controller=(__bridge_retained void*)native;
    connect(settings,&AppSettings::changed,this,&MacSettings::refresh);
    connect(ai,&AiClient::changed,this,&MacSettings::refresh);
    connect(ai,&AiClient::configurationChanged,this,&MacSettings::refresh);
}
MacSettings::~MacSettings(){auto* native=(__bridge_transfer CMSettingsController*)controller;native.bridge=nullptr;if(native.window){native.window.delegate=nil;[native.window makeFirstResponder:nil];if(native.window.attachedSheet)[native.window endSheet:native.window.attachedSheet returnCode:NSAlertFirstButtonReturn];[native.window orderOut:nil];}native.desktop->setShortcutRecording(false);}
bool MacSettings::visible() const {auto* native=(__bridge CMSettingsController*)controller;return native.isWindowLoaded && native.window.visible;}
int MacSettings::page() const {return ((__bridge CMSettingsController*)controller).page;}
void MacSettings::setPage(int page) {
    if(page<0 || page>3 || page==this->page())return;
    auto* native=(__bridge CMSettingsController*)controller;native.page=page;
    if(native.window){[native.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:page] byExtendingSelection:NO];[native buildPage];}
    emit pageChanged();
}
void MacSettings::show(){auto* native=(__bridge CMSettingsController*)controller;if(!native.window)[native loadWindow];native.settings->setValue("launchAtLogin",native.desktop->launchAtLogin());[native showWindow:nil];[native sync];[native.window makeKeyAndOrderFront:nil];[NSApp activateIgnoringOtherApps:YES];emit visibleChanged();}
void MacSettings::hide(){auto* native=(__bridge CMSettingsController*)controller;if(!native.window)return;[native.window makeFirstResponder:nil];[native.window orderOut:nil];emit visibleChanged();}
void MacSettings::refresh(){[(__bridge CMSettingsController*)controller sync];}
void MacSettings::setSyncService(ICloudSync* service){
    auto* native=(__bridge CMSettingsController*)controller;
    if(native.syncService)disconnect(native.syncService,nullptr,this,nullptr);
    native.syncService=service;
    if(service){connect(service,&ICloudSync::changed,this,&MacSettings::refresh);connect(service,&QObject::destroyed,this,[this]{auto* c=(__bridge CMSettingsController*)controller;c.syncService=nullptr;refresh();});}
    refresh();
}
