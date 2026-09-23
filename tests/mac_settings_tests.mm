#import <AppKit/AppKit.h>
#include <QApplication>
#include <QtTest>
#include <QProcess>
#include "platform/MacSettings.h"
#include "platform/DesktopBridge.h"
#include "core/AppSettings.h"
#include "core/HistoryModel.h"
#include "core/AiClient.h"
#include "core/ICloudSync.h"

class MacSettingsTests : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    std::unique_ptr<AppSettings> settings;
    std::unique_ptr<HistoryModel> history;
    std::unique_ptr<AiClient> ai;
    std::unique_ptr<DesktopBridge> desktop;
    std::unique_ptr<MacSettings> panel;
    NSWindow* window=nil;
    NSControl* control(NSString* key) {
        auto find=[&](auto&& self,NSView* view)->NSControl* {
            if([view.identifier isEqualToString:key] && [view isKindOfClass:NSControl.class])return (NSControl*)view;
            for(NSView* child in view.subviews)if(auto* result=self(self,child))return result;
            return nil;
        };
        return find(find,window.contentView);
    }
    void send(NSString* key) {auto* item=control(key);[item sendAction:item.action to:item.target];QCoreApplication::processEvents();}
    void choose(NSString* key,NSInteger index) {[(NSPopUpButton*)control(key) selectItemAtIndex:index];send(key);}
    void toggle(NSString* key,BOOL on) {((NSSwitch*)control(key)).state=on?NSControlStateValueOn:NSControlStateValueOff;send(key);}
    void dismissAlert(NSModalResponse response) {[window endSheet:window.attachedSheet returnCode:response];QCoreApplication::processEvents();}
private slots:
    void syncScopeAndDeletionRequireConfirmation() {
        ICloudSync service(temp.path(),settings.get());panel->setSyncService(&service);
        auto* scope=control(@"icloudScope");QVERIFY([scope isKindOfClass:NSPopUpButton.class]);
        QCOMPARE(settings->values().value("icloudScope").toString(),QString("all"));
        choose(@"icloudScope",1);QCOMPARE(settings->values().value("icloudScope").toString(),QString("favorites"));
        QVERIFY(!settings->setValue("icloudScope","invalid"));
        QVERIFY(history->createText("local content must survive cancellation"));const int total=history->total();
        QVERIFY(control(@"syncDelete"));send(@"syncDelete");QTRY_VERIFY(window.attachedSheet);
        QCOMPARE(service.status()["phase"].toString(),QString("off"));
        dismissAlert(NSAlertFirstButtonReturn);QTRY_VERIFY(!window.attachedSheet);
        QCOMPARE(history->total(),total);QCOMPARE(service.status()["phase"].toString(),QString("off"));
    }
    void syncIsNativeAndDefaultsOff() {
        QVERIFY(settings->values().contains("icloudSync"));
        QVERIFY(!settings->values().value("icloudSync").toBool());
        auto* item=control(@"icloudSync");QVERIFY([item isKindOfClass:NSSwitch.class]);QVERIFY(!item.enabled);
        ICloudSync service(temp.path(),settings.get());panel->setSyncService(&service);QVERIFY(item.enabled);
        QVERIFY(settings->setValue("icloudSync",true));toggle(@"icloudSync",NO);QVERIFY(!settings->values().value("icloudSync").toBool());
        QCOMPARE(service.status()["phase"].toString(),QString("off"));QVERIFY(!service.status()["enabled"].toBool());
        QVERIFY(!QFile::exists(temp.filePath("icloud-publications.json")));
    }
    void init() {
        if(QGuiApplication::platformName()!="cocoa")QSKIP("Native AppKit test requires cocoa");
        settings=std::make_unique<AppSettings>(temp.filePath(QUuid::createUuid().toString()+".ini"));
        history=std::make_unique<HistoryModel>(":memory:",nullptr);
        ai=std::make_unique<AiClient>(temp.filePath(QUuid::createUuid().toString()+".json"));
        desktop=std::make_unique<DesktopBridge>();
        const auto windowCount=NSApp.windows.count;
        panel=std::make_unique<MacSettings>(settings.get(),history.get(),ai.get(),desktop.get(),"/Applications/ClipMind.app/Contents/MacOS/AIClipboardMCP");
        QCOMPARE(NSApp.windows.count,windowCount);
        QVERIFY(!panel->visible());panel->show();QTRY_VERIFY(panel->visible());
        for(NSWindow* candidate in NSApp.windows)if([candidate.identifier isEqualToString:@"ClipMindNativeSettings"] && candidate.visible)window=candidate;
        QVERIFY(window);QTest::qWait(50);
    }
    void cleanup() {panel.reset();desktop.reset();ai.reset();history.reset();settings.reset();window=nil;}
    void nativePagesAndThemeLayout() {
        QVERIFY(window.styleMask & NSWindowStyleMaskTitled);
        QVERIFY(window.styleMask & NSWindowStyleMaskClosable);
        QVERIFY([window.contentViewController isKindOfClass:NSSplitViewController.class]);
        auto* split=(NSSplitViewController*)window.contentViewController;
        QCOMPARE(split.splitViewItems.count,NSUInteger(2));
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            for(int page=0;page<4;page++) {
                panel->setPage(page);[window layoutIfNeeded];QTest::qWait(50);
                auto* detail=split.splitViewItems[1].viewController.view.subviews.firstObject;QVERIFY([detail isKindOfClass:NSScrollView.class]);
                auto* scroll=(NSScrollView*)detail;auto* document=(NSStackView*)scroll.documentView;
                QVERIFY(document.frame.size.width>300);QVERIFY(document.frame.size.height>200);
                for(NSView* group in document.arrangedSubviews) {
                    QVERIFY2(group.frame.size.width<=scroll.contentSize.width,qPrintable(QString("Page %1 overflowing width").arg(page)));
                    if([group isKindOfClass:NSBox.class])QVERIFY(group.frame.size.height>40);
                }
                if(auto path=qEnvironmentVariable("CLIPBOARD_NATIVE_SETTINGS_CAPTURE");!path.isEmpty()) {
                    auto* rep=[detail bitmapImageRepForCachingDisplayInRect:detail.bounds];[detail cacheDisplayInRect:detail.bounds toBitmapImageRep:rep];
                    auto* png=[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
                    QVERIFY([png writeToFile:(path+"-"+theme+"-"+QString::number(page)+".png").toNSString() atomically:YES]);
                }
            }
        }
        panel->setPage(0);QVERIFY([control(@"soundEnabled") isKindOfClass:NSSwitch.class]);
        QVERIFY([control(@"theme") isKindOfClass:NSPopUpButton.class]);
        QVERIFY([control(@"plainText") isKindOfClass:NSButton.class]);
        panel->setPage(1);[window layoutIfNeeded];QVERIFY(control(@"addExcluded").frame.size.width<150);
        panel->setPage(3);[window layoutIfNeeded];QVERIFY(control(@"clearKey").frame.size.width<150);
        QVERIFY([control(@"aiKey") isKindOfClass:NSSecureTextField.class]);
        QSignalSpy visible(panel.get(),&MacSettings::visibleChanged);[window performClose:nil];QTRY_VERIFY(!panel->visible());QVERIFY(visible.count()>0);
        panel->show();QTRY_VERIFY(panel->visible());QCOMPARE(panel->page(),3);
    }
    void syncControlAppearance() {
        ICloudSync service(temp.path(),settings.get());panel->setSyncService(&service);
        for(const auto& theme:{QString("dark"),QString("light")}){
            QVERIFY(settings->setValue("theme",theme));panel->setPage(0);panel->refresh();[window layoutIfNeeded];
            auto* item=(NSSwitch*)control(@"icloudSync");QVERIFY(item.enabled);QVERIFY(item.accessibilityLabel.length>0);
            NSView* group=item;while(group && ![group isKindOfClass:NSBox.class])group=group.superview;QVERIFY(group);
            [group scrollRectToVisible:group.bounds];QTest::qWait(50);
            for(const auto& state:{QString("off"),QString("on"),QString("disabled")}){
                item.state=state=="on"?NSControlStateValueOn:NSControlStateValueOff;item.enabled=state!="disabled";
                if(state=="on")[window makeFirstResponder:item];QTest::qWait(40);
                if(auto path=qEnvironmentVariable("CLIPBOARD_NATIVE_SETTINGS_CAPTURE");!path.isEmpty()){
                    const auto screenshot=path+"-sync-"+theme+"-"+state+".png";
                    QCOMPARE(QProcess::execute("/usr/sbin/screencapture",{"-x","-l",QString::number(window.windowNumber),screenshot}),0);
                }
            }
            panel->refresh();QCOMPARE(item.state,NSControlStateValueOff);QVERIFY(item.enabled);
        }
    }
    void settingsPersistAndPermissionCancellation() {
        toggle(@"soundEnabled",YES);QVERIFY(settings->values().value("soundEnabled").toBool());
        choose(@"destination",1);QCOMPARE(settings->values().value("destination").toString(),QString("clipboard"));
        choose(@"theme",2);QCOMPARE(settings->values().value("theme").toString(),QString("dark"));
        choose(@"keepDays",0);QTRY_VERIFY(window.attachedSheet);dismissAlert(NSAlertFirstButtonReturn);QTRY_VERIFY(!window.attachedSheet);
        QCOMPARE(settings->values().value("keepDays").toInt(),0);
        QCOMPARE(((NSPopUpButton*)control(@"keepDays")).indexOfSelectedItem,NSInteger(4));
        panel->setPage(1);toggle(@"linkPreviews",YES);QTRY_VERIFY(window.attachedSheet);
        QVERIFY(!settings->values().value("linkPreviews").toBool());dismissAlert(NSAlertFirstButtonReturn);QTRY_VERIFY(!window.attachedSheet);
        QVERIFY(!settings->values().value("linkPreviews").toBool());
        toggle(@"linkPreviews",YES);QTRY_VERIFY(window.attachedSheet);dismissAlert(NSAlertSecondButtonReturn);
        QTRY_VERIFY(settings->values().value("linkPreviews").toBool());
        QVERIFY(settings->setExcludedApps({"com.apple.finder"}));QVERIFY(control(@"removeExcluded"));
        panel->setPage(3);choose(@"mcpAccess",2);QTRY_VERIFY(window.attachedSheet);dismissAlert(NSAlertFirstButtonReturn);
        QTRY_VERIFY(!window.attachedSheet);QCOMPARE(settings->values().value("mcpAccess").toString(),QString("disabled"));
        ((NSTextField*)control(@"aiEndpoint")).stringValue=@"https://example.com/v1";
        ((NSTextField*)control(@"aiModel")).stringValue=@"test-model";
        panel->setPage(0);panel->setPage(3);
        QCOMPARE(QString::fromNSString(((NSTextField*)control(@"aiEndpoint")).stringValue),QString("https://example.com/v1"));
        QCOMPARE(QString::fromNSString(((NSTextField*)control(@"aiModel")).stringValue),QString("test-model"));
        send(@"saveAi");
        QCOMPARE(ai->endpoint(),QString("https://example.com/v1"));QCOMPARE(ai->model(),QString("test-model"));QVERIFY(!ai->hasKey());
    }
    void closingWithConfirmationDoesNotApplyChanges() {
        panel->setPage(3);choose(@"mcpAccess",1);QTRY_VERIFY(window.attachedSheet);
        panel.reset();QTest::qWait(50);
        QCOMPARE(settings->values().value("mcpAccess").toString(),QString("disabled"));
    }
    void shortcutRecordingSavesCancelsAndRejectsConflicts() {
        panel->setPage(2);const auto old=settings->values().value("nextBoardShortcut").toString();
        auto* recorder=(NSButton*)control(@"nextBoardShortcut");send(@"nextBoardShortcut");
        auto* escape=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:window.windowNumber context:nil characters:@"\e" charactersIgnoringModifiers:@"\e" isARepeat:NO keyCode:53];
        [recorder keyDown:escape];QCOMPARE(settings->values().value("nextBoardShortcut").toString(),old);
        send(@"nextBoardShortcut");
        auto* key=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:NSEventModifierFlagCommand|NSEventModifierFlagShift timestamp:0 windowNumber:window.windowNumber context:nil characters:@"Y" charactersIgnoringModifiers:@"Y" isARepeat:NO keyCode:16];
        QVERIFY([window performKeyEquivalent:key]);QCOMPARE(settings->values().value("nextBoardShortcut").toString(),QString("Ctrl+Shift+Y"));
        recorder=(NSButton*)control(@"previousBoardShortcut");send(@"previousBoardShortcut");[recorder keyDown:key];
        QTRY_VERIFY(window.attachedSheet);QVERIFY(settings->values().value("previousBoardShortcut").toString()!="Ctrl+Shift+Y");dismissAlert(NSAlertFirstButtonReturn);
    }
};
int main(int argc,char** argv){QApplication app(argc,argv);MacSettingsTests tests;return QTest::qExec(&tests,argc,argv);}
#include "mac_settings_tests.moc"
