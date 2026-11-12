#include <QQmlComponent>
#include <QElapsedTimer>
#include "core/HistoryModel.h"
#include "core/ClipboardFormats.h"
#include "core/AppSettings.h"
#include "core/AiClient.h"
#include "core/LocalWiki.h"
#include "core/HistoryIntelligence.h"
#include "platform/DesktopBridge.h"
#ifdef Q_OS_MACOS
#include "platform/MacSettings.h"
#include "core/ICloudSync.h"
#endif
#include <QApplication>
#include <QTranslator>
#include <QFontDatabase>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickImageProvider>
#include <QImageReader>
#include <QBuffer>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QSystemTrayIcon>
#include <QMenu>
#include <QMenuBar>
#include <QIcon>
#include <QScreen>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTimer>
#include <QDateTime>
#include <QCache>
#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

static QElapsedTimer startupClock;
static bool startupProfile=false;
static void startupMark(const char* stage) {if(startupProfile) qInfo()<<"STARTUP"<<stage<<startupClock.elapsed();}

// The UI is Chinese; translate Qt's native standard buttons as well.
class StandardButtonTranslator : public QTranslator {
public:
    bool isEmpty() const override { return false; }
    QString translate(const char* context,const char* source,const char*,int) const override {
        if(QByteArrayView(context)=="QPlatformTheme") {
            if(QByteArrayView(source)=="OK") return QStringLiteral("确定");
            if(QByteArrayView(source)=="Cancel") return QStringLiteral("取消");
        }
        return {};
    }
};
class SourceIcons : public QQuickImageProvider {
public:
    SourceIcons():QQuickImageProvider(QQuickImageProvider::Image),cache(100) {}
    QImage requestImage(const QString& id,QSize* size,const QSize&) override {
        QElapsedTimer work;work.start();
        const auto key=QUrl::fromPercentEncoding(id.toUtf8());
        if(!cache.contains(key)) cache.insert(key,new QImage(DesktopBridge::sourceIcon(key)));
        auto image=*cache.object(key); if(size) *size=image.size();
        if(startupProfile) qInfo()<<"STARTUP icon_ms"<<work.elapsed();return image;
    }
private: QCache<QString,QImage> cache;
};
class ClipImages : public QQuickImageProvider {
public:
    explicit ClipImages(QString path,HistoryModel* model):QQuickImageProvider(QQuickImageProvider::Image),path(std::move(path)),model(model) {}
    QImage requestImage(const QString& id,QSize* size,const QSize& requested) override {
        QElapsedTimer work;work.start();
        HistoryStore store(path,true);QSize original;
        const auto clipId=id.section('?',0,0);const int revision=id.section("?v=",1).toInt();
        const auto clip=store.get(clipId);
        auto image=clipboardPreview(clip,requested,&original);
        const auto itemSize=DesktopBridge::itemSizeText(clip);
        QMetaObject::invokeMethod(model,[model=model,clipId,original,itemSize,revision] {model->setImageDimensions(clipId,original,revision);model->setItemSize(clipId,itemSize,revision);});
        if(startupProfile) qInfo()<<"STARTUP thumbnail_ms"<<work.elapsed();
        if(size) *size=image.size();return image;
    }
private: QString path; HistoryModel* model;
};
int main(int argc,char** argv) {
    DesktopBridge::configureRendering();
    startupClock.start();startupProfile=!qEnvironmentVariableIsEmpty("AICLIPBOARD_PROFILE_DATA");
    #ifdef Q_OS_UNIX
    umask(0077);
    #endif
    #ifdef Q_OS_MACOS
    QQuickStyle::setStyle("macOS");
#else
    QQuickStyle::setStyle("Windows");
#endif
    QApplication app(argc,argv);startupMark("application");
    StandardButtonTranslator buttonTranslator;app.installTranslator(&buttonTranslator);
#ifdef Q_OS_MACOS
    app.setFont(QFont("Helvetica Neue"));
#else
    app.setFont(QFont("Segoe UI"));
#endif
    app.setOrganizationName("AITools"); app.setApplicationName("AIClipboard"); app.setApplicationVersion("0.1.0");
    // Keep the storage identity stable for existing history, settings and MCP clients.
    app.setApplicationDisplayName("ClipMind");
    const QIcon brandIcon(":/brand/ClipMind.ico");
    app.setWindowIcon(brandIcon);
    app.setQuitOnLastWindowClosed(false);
    const bool smoke=app.arguments().contains("--smoke-test");
    const bool glassCheck=app.arguments().contains("--glass-check");
    const bool designPreview=app.arguments().contains("--design-preview") || glassCheck;
    const bool isolated=smoke || designPreview || startupProfile;
    QImageReader::setAllocationLimit(64);
    QTemporaryDir testDir;
    QString directory=startupProfile?qEnvironmentVariable("AICLIPBOARD_PROFILE_DATA"):isolated?testDir.path():QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if(!QDir().mkpath(directory)) { qCritical("Cannot create application data directory"); return 1; }
#ifdef Q_OS_UNIX
    if(!QFile::setPermissions(directory,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner)) {
        qCritical("Cannot secure application data directory"); return 1;
    }
#endif
    QLockFile lock(directory+"/application.lock");
    if(!lock.tryLock(100)) { qWarning("ClipMind is already running; use your configured shortcut or the tray icon"); return 2; }
    DesktopBridge desktop;
    const QString path=directory+"/history.sqlite";
    HistoryModel history(path,isolated?nullptr:&desktop);startupMark("model_constructed");
    if(smoke) {
        history.createText("这是一段没有换行的剪贴板文本，用来验证标题截断以后正文仍然完整保留并且自动换行显示。");
        QImage image(1536,768,QImage::Format_RGB32); image.fill(QColor("#7155d9"));
        QByteArray png; QBuffer buffer(&png); buffer.open(QIODevice::WriteOnly); image.save(&buffer,"PNG");
        Clip clip; clip.kind="image"; clip.title="图片自检"; clip.source="Smoke test"; clip.parts={{{"image/png",png}}};
        history.capture(clip);
    }
    if(designPreview) {
        const QStringList titles={"产品想法","山间日落.png","交互设计参考","代码片段","产品草案.pdf","周五会议纪要"};
        const QStringList texts={"把常用内容，放在伸手可及的地方。\n少一点切换，多一点专注。","图片预览验证","figma.com\n一组值得收藏的交互细节。","const theme = 'light';\nconst radius = 12;","file:///design-fixture/产品草案.pdf","项目进度与下周安排\n确认设计评审时间。"};
        const QStringList apps={"备忘录","照片","Chrome","VS Code","Finder","文本"};
        const QStringList ids={"com.apple.Notes","com.apple.Photos","com.google.Chrome","com.microsoft.VSCode","com.apple.finder",""};
        const QList<int> ages={2,3,12,12,60,120};
        for(int i=0;i<6;i++) {
            Clip c; c.title=titles[i]; c.text=texts[i]; c.source=apps[i]; c.sourceId=ids[i]; c.kind=i==4?"file":i==2?"link":"text";
            c.created=QDateTime::currentMSecsSinceEpoch()-ages[i]*60000-i; c.parts={{{"public.utf8-plain-text",c.text.toUtf8()}}}; history.capture(c);
        }
    }
    AppSettings preferences(directory+"/settings.ini");
    AiClient aiClient(directory+"/ai.json");
    LocalModels localModels(directory+"/models");
    LocalWiki localWiki(directory+"/wiki.sqlite",QCoreApplication::applicationDirPath()+
#ifdef Q_OS_WIN
        "/ClipMindLocalInference.exe"
#else
        "/ClipMindLocalInference"
#endif
        ,&localModels);
    HistoryIntelligence intelligence(directory+"/history.sqlite",QCoreApplication::applicationDirPath()+
#ifdef Q_OS_WIN
        "/ClipMindLocalInference.exe"
#else
        "/ClipMindLocalInference"
#endif
        ,&localModels);
    intelligence.setEnabled(preferences.values().value("semanticHistory").toBool());
    auto intelligenceContext=[&] {intelligence.setContext(history.query(),history.boardId(),history.kindFilter(),history.pinnedOnly());};
    auto suspendIntelligence=[&] {intelligence.setSuspended(history.paused()||localWiki.busy());};
    QObject::connect(&history,&HistoryModel::filterChanged,&intelligence,intelligenceContext);
    QObject::connect(&history,&HistoryModel::contentsChanged,&intelligence,&HistoryIntelligence::historyChanged);
    QObject::connect(&intelligence,&HistoryIntelligence::resultsReady,&history,&HistoryModel::appendSemanticResults);
    QObject::connect(&history,&HistoryModel::pausedChanged,&intelligence,suspendIntelligence);
    QObject::connect(&localWiki,&LocalWiki::changed,&intelligence,suspendIntelligence);
    QObject::connect(&preferences,&AppSettings::changed,&intelligence,[&] {
        const bool enabled=preferences.values().value("semanticHistory").toBool();
        if(enabled!=intelligence.enabled()) {intelligence.setEnabled(enabled);history.refresh(true);}
    });
    if(smoke && app.arguments().contains("--light")) preferences.setValue("theme","light");
    if(designPreview) preferences.setValue("theme",app.arguments().contains("--dark")?"dark":"light");
    auto applyTheme=[&] {
        const auto theme=preferences.values().value("theme").toString();
        app.styleHints()->setColorScheme(theme=="dark" ? Qt::ColorScheme::Dark : theme=="light" ? Qt::ColorScheme::Light : Qt::ColorScheme::Unknown);
    };
    if(!isolated) preferences.setValue("launchAtLogin",desktop.launchAtLogin());
    applyTheme();
    QObject::connect(&preferences,&AppSettings::changed,&app,applyTheme);
    history.applyPreferences(preferences.values());
    suspendIntelligence();intelligenceContext();
    QObject::connect(&preferences,&AppSettings::changed,&history,[&] { history.applyPreferences(preferences.values()); });
    QObject::connect(&history,&HistoryModel::pausedChanged,&preferences,[&] {
        if(preferences.values().value("capturePaused").toBool()!=history.paused()) preferences.setValue("capturePaused",history.paused());
    });
    QTimer maintenance;
    QObject::connect(&maintenance,&QTimer::timeout,&history,[&] {
        auto values=preferences.values(); auto until=values.value("pauseUntil").toLongLong();
        if(until>0 && QDateTime::currentMSecsSinceEpoch()>=until) { preferences.setValue("pauseUntil",qint64(0)); preferences.setValue("capturePaused",false); }
        history.applyPreferences(preferences.values());
    });
    maintenance.start(60000);
    startupMark("preferences");
#ifdef Q_OS_MACOS
    ICloudSync cloudSync(directory,&preferences);
    MacSettings nativeSettings(&preferences,&history,&aiClient,&desktop,QCoreApplication::applicationDirPath()+"/AIClipboardMCP");
    nativeSettings.setSyncService(&cloudSync);
    QObject::connect(&cloudSync,&ICloudSync::historyChanged,&history,&HistoryModel::refreshFromSync);
    QObject::connect(&cloudSync,&ICloudSync::wikiChanged,&localWiki,&LocalWiki::refreshFromSync);
    if(!isolated && preferences.values().value("icloudSync").toBool())QTimer::singleShot(0,&cloudSync,[&cloudSync]{cloudSync.requestEnabled(true);});
#endif
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("systemUiFont",QFontDatabase::systemFont(QFontDatabase::GeneralFont));
    engine.rootContext()->setContextProperty("mcpCommand",QCoreApplication::applicationDirPath()+
#ifdef Q_OS_WIN
        "/AIClipboardMCP.exe"
#else
        "/AIClipboardMCP"
#endif
    );
#ifdef Q_OS_MACOS
    engine.rootContext()->setContextProperty("nativeSettings",isolated ? static_cast<QObject*>(nullptr) : &nativeSettings);
#endif
    engine.rootContext()->setContextProperty("aiClient",&aiClient);
    engine.rootContext()->setContextProperty("localWiki",&localWiki);
    engine.rootContext()->setContextProperty("historyIntelligence",&intelligence);
    engine.rootContext()->setContextProperty("history",&history);
    engine.rootContext()->setContextProperty("preferences",&preferences);
    engine.rootContext()->setContextProperty("desktop",isolated ? static_cast<QObject*>(nullptr) : &desktop);
    engine.addImageProvider("clips",new ClipImages(path,&history));
    engine.addImageProvider("sources",new SourceIcons);
    engine.loadFromModule("AIClipboard","Main");startupMark("qml_loaded");
    if(engine.rootObjects().isEmpty()) return 1;
    auto* window=qobject_cast<QQuickWindow*>(engine.rootObjects().first()); if(!window) return 1;
    window->setProperty("panelMotionEnabled",!smoke);
    QQuickWindow* glassBackdrop=nullptr;
    if(glassCheck) {
        QQmlComponent backdrop(&engine);
        backdrop.setData(R"(import QtQuick
Window {
    flags: Qt.Tool | Qt.WindowStaysOnTopHint | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    width: 2560; height: 324; color: "white"
    Row { anchors.fill: parent
        Repeater { model: ["#ea6357","#ffd861","#54c8a2","#599cec","#9873cf","white","#1c263a","white"]
            Rectangle { required property string modelData; width: parent.width/8; height: parent.height; color: modelData }
        }
    }
    Repeater { model: 4; Rectangle { required property int index; y: index*80; width: parent.width; height: 10; color: "#15171b" } }
})",QUrl());
        glassBackdrop=qobject_cast<QQuickWindow*>(backdrop.create());
        if(!glassBackdrop) return 1;
        glassBackdrop->QObject::setParent(&app);
    }
    auto show=[window,&history,glassBackdrop] {
        history.refresh();
        QScreen* screen=QGuiApplication::screenAt(QCursor::pos()); if(!screen) screen=QGuiApplication::primaryScreen();
        const QRect area=screen->geometry();
        window->setWidth(area.width()); window->setHeight(324);
        window->setX(area.x());
        if(glassBackdrop) {glassBackdrop->setGeometry(window->geometry());glassBackdrop->show();}
        QMetaObject::invokeMethod(window,"presentPanel",Q_ARG(QVariant,area.y()+area.height()-window->height())); DesktopBridge::applyMaterial(window); window->raise(); window->requestActivate();
        QMetaObject::invokeMethod(window,"focusSearch");
    };
    auto* settingsWindow=window->findChild<QWindow*>("settingsWindow");
    if(settingsWindow) QObject::connect(settingsWindow,&QWindow::visibleChanged,settingsWindow,[settingsWindow](bool visible) {
        if(visible) DesktopBridge::applyMaterial(settingsWindow);
    });
    QObject::connect(&preferences,&AppSettings::changed,window,[window,settingsWindow] {
        QTimer::singleShot(0,window,[window,settingsWindow] {
            DesktopBridge::applyMaterial(window);
            if(settingsWindow && settingsWindow->isVisible()) DesktopBridge::applyMaterial(settingsWindow);
        });
    });
    QObject::connect(&desktop,&DesktopBridge::activated,&app,show);
    QObject::connect(&desktop,&DesktopBridge::shortcutTriggered,window,[&] {desktop.togglePanel(window);});
    QObject::connect(&desktop,&DesktopBridge::pointerPressed,window,[window](const QPoint& position) {DesktopBridge::dismissOnOutsidePress(window,position);});
    QObject::connect(&desktop,&DesktopBridge::nextRequested,&history,[&] {if(!history.pasteNext()) desktop.requestShow();});
    QObject::connect(&app,&QGuiApplication::applicationStateChanged,&app,[&](Qt::ApplicationState state) {
        QMetaObject::invokeMethod(window,"handleApplicationState",Q_ARG(QVariant,int(state)));
        if(state==Qt::ApplicationActive && !window->isVisible() && !window->property("settingsVisible").toBool()) desktop.requestShow();
    });
    auto applyWindowSharing=[&] {
        if(isolated || !desktop.supportsWindowSharing()) return;
        const bool allow=preferences.values().value("showDuringSharing").toBool();
        for(auto* view:QGuiApplication::allWindows()) if(view->isVisible() && !DesktopBridge::setWindowSharing(view,allow)) history.setStatus("无法更新屏幕捕获保护");
    };
    QObject::connect(&preferences,&AppSettings::changed,&desktop,applyWindowSharing);
    for(auto* view:QGuiApplication::allWindows()) QObject::connect(view,&QWindow::visibleChanged,&desktop,applyWindowSharing);
    applyWindowSharing();
    auto applyCaptureContext=[&] {
        desktop.setCaptureContext(QGuiApplication::applicationState()==Qt::ApplicationActive && (window->isVisible() || window->property("settingsVisible").toBool()),preferences.values().value("backgroundCapture").toBool());
    };
    QObject::connect(&preferences,&AppSettings::changed,&desktop,applyCaptureContext);
    QObject::connect(window,&QWindow::visibleChanged,&desktop,applyCaptureContext);
    QObject::connect(&app,&QGuiApplication::applicationStateChanged,&desktop,applyCaptureContext);
    if(auto* settings=window->findChild<QWindow*>("settingsWindow")) QObject::connect(settings,&QWindow::visibleChanged,&desktop,applyCaptureContext);
    QObject::connect(&history,&HistoryModel::itemCaptured,&desktop,[&] {if(!isolated && preferences.values().value("soundEnabled").toBool()) desktop.playCaptureSound();});
#ifdef Q_OS_MACOS
    QObject::connect(&nativeSettings,&MacSettings::visibleChanged,&desktop,applyCaptureContext);
#endif
    applyCaptureContext();
    QObject::connect(&desktop,&DesktopBridge::sharingFinished,window,[window] {window->setProperty("sharingActive",false);});
    QObject::connect(&history,&HistoryModel::hideRequested,window,[window] {DesktopBridge::hidePanel(window);});
#ifdef Q_OS_MACOS
    QMenuBar nativeMenus;
    auto* editMenu=nativeMenus.addMenu("编辑");
    auto* settingsAction=editMenu->addAction("设置…",window,[window] {QMetaObject::invokeMethod(window,"openSettings");});
    settingsAction->setMenuRole(QAction::PreferencesRole); settingsAction->setShortcut(QKeySequence::Preferences);
    editMenu->addAction("打开剪贴板",&desktop,&DesktopBridge::requestShow);
    editMenu->addAction("辅助功能权限…",&desktop,&DesktopBridge::openAccessibilitySettings);
    editMenu->addAction("复制所选记录",window,[window,&history] {QVariant ids; QMetaObject::invokeMethod(window,"selectedItems",Q_RETURN_ARG(QVariant,ids)); history.copyItems(ids.toStringList());});
    editMenu->addAction("粘贴所选记录",window,[window,&history] {QVariant ids; QMetaObject::invokeMethod(window,"selectedItems",Q_RETURN_ARG(QVariant,ids)); history.pasteItems(ids.toStringList());});
    editMenu->addAction("分享所选记录…",window,[window] {QMetaObject::invokeMethod(window,"shareSelection");});
#endif
    QIcon trayIcon=brandIcon;
#ifdef Q_OS_MACOS
    trayIcon=QIcon(":/brand/clipmind-tray.png");
    trayIcon.setIsMask(true);
#endif
    QSystemTrayIcon tray{trayIcon};
    QMenu menu; menu.addAction("打开 ClipMind",&desktop,&DesktopBridge::requestShow);
#ifdef Q_OS_MACOS
    menu.addAction("辅助功能权限…",&desktop,&DesktopBridge::openAccessibilitySettings);
#endif
    auto* pause=menu.addAction("暂停记录"); pause->setCheckable(true);
    QObject::connect(pause,&QAction::toggled,&history,&HistoryModel::setPaused);
    QObject::connect(&history,&HistoryModel::pausedChanged,pause,[&] { pause->setChecked(history.paused()); });
    menu.addSeparator(); menu.addAction("退出 ClipMind",&app,&QApplication::quit); tray.setContextMenu(&menu);
    QObject::connect(&tray,&QSystemTrayIcon::activated,&desktop,[&](auto reason){ if(reason==QSystemTrayIcon::Trigger) desktop.requestShow(); });
    if(!isolated) { tray.show(); desktop.start(); if(!desktop.setShortcut(preferences.values().value("stackShortcut").toString(),true)) history.setStatus(desktop.lastError()); if(preferences.values().value("shortcut").toString()!="Ctrl+Alt+V" && !desktop.setShortcut(preferences.values().value("shortcut").toString())) history.setStatus(desktop.lastError()); }
    if(startupProfile) {
        QObject::connect(window,&QQuickWindow::frameSwapped,&app,[&] {
            static bool first=true;if(first) {first=false;startupMark("first_frame");}
            static bool complete=false;
            if(!complete && history.rowCount()) {
                auto pending=[&](auto&& self,QQuickItem* item)->bool {
                    if(item->objectName()=="clipImage" && item->isVisible() && item->mapRectToScene(QRectF(0,0,item->width(),item->height())).intersects(QRectF(0,0,window->width(),window->height())) && item->property("status").toInt()==2) return true;
                    for(auto* child:item->childItems()) if(self(self,child)) return true;
                    return false;
                };
                if(!pending(pending,window->contentItem())) {complete=true;startupMark("visible_content_frame");}
            }
            if(window->property("profileReopening").toBool()) {window->setProperty("profileReopening",false);startupMark("reopen_frame");}
        });
        QObject::connect(&history,&HistoryModel::totalChanged,&app,[&] {if(history.rowCount()) startupMark("rows_ready");});
        QTimer::singleShot(1500,&app,[&] {window->hide();});
        QTimer::singleShot(1600,&app,[&] {window->setProperty("profileReopening",true);startupMark("reopen_begin");show();startupMark("reopen_returned");});
        QTimer::singleShot(2500,&app,[&] {startupMark("finished");app.quit();});
    }
    show();startupMark("show_returned");
    if(smoke) QTimer::singleShot(800,&app,[&]{
        const auto* toolbar=window->findChild<QQuickItem*>("shelfToolbar");
        const auto* controls=window->findChild<QQuickItem*>("toolbarControls");
        const auto* list=window->findChild<QQuickItem*>("historyList");
        const qreal scale=window->property("designScale").toDouble();
        qInfo()<<"Geometry"<<window->size()<<scale<<(toolbar?toolbar->height():-1)<<(controls?controls->x():-1)<<(controls?controls->width():-1)<<(toolbar?toolbar->width():-1);
        qInfo()<<"Window alpha buffer"<<window->format().alphaBufferSize()<<window->color();
        const auto rendered=window->grabWindow();
        const auto scaleFactor=rendered.devicePixelRatio();
        const auto blank=rendered.pixelColor(qRound(12*scaleFactor),qRound(20*scaleFactor));
        qInfo()<<"QML backdrop alpha"<<blank.alpha();
        const bool clearBackdrop=window->property("dark").toBool() ? blank.alpha()<40 : blank.alpha()==0;
        qInfo()<<"Smoke identity/icons"<<app.applicationDisplayName()<<app.applicationName()<<window->title()
               <<!brandIcon.pixmap(32,32).isNull()<<!trayIcon.pixmap(22,22).isNull();
        qInfo()<<"Smoke list"<<(list?list->property("spacing"):QVariant())<<(list?list->height():-1)
               <<window->isVisible()<<history.rowCount();
        bool ok=app.applicationDisplayName()=="ClipMind" && app.applicationName()=="AIClipboard"
            && !brandIcon.pixmap(32,32).isNull() && !trayIcon.pixmap(22,22).isNull()
            && window->title()=="ClipMind" && clearBackdrop && window->format().alphaBufferSize()>=8 && window->height()==324 && toolbar && controls && list
            && qAbs(toolbar->height()-60)<0.01
            && qAbs(controls->x()+controls->width()/2-toolbar->width()/2)<0.01
            && qAbs(list->property("spacing").toDouble()-24)<0.01 && list->height()==240 && window->findChild<QObject*>("shelfToolbar") && !window->findChild<QObject*>("actionFooter") && window->isVisible() && history.rowCount()==2 && window->findChild<QObject*>("historyList") && QMetaObject::invokeMethod(window,"focusSearch");
        auto imageReady = [](auto&& self, QQuickItem* item) -> bool {
            if(item->objectName()=="clipImage" && item->property("status").toInt()==1) {
                auto* metadata=item->parentItem()->parentItem()->findChild<QQuickItem*>("clipMetadata");
                return metadata && metadata->isVisible() && metadata->property("text").toString()=="1536 × 768";
            }
            for(auto* child:item->childItems()) if(self(self,child)) return true;
            return false;
        };
        auto textVisible = [scale](auto&& self,QQuickItem* item) -> bool {
            if(item->objectName()=="clipBody" && item->isVisible() && !item->property("text").toString().isEmpty()) return qAbs(item->property("lineHeight").toDouble()-33*scale)<0.01 && item->property("font").value<QFont>().pixelSize()==qRound(21*scale);
            for(auto* child:item->childItems()) if(self(self,child)) return true;
            return false;
        };
        ok=ok && textVisible(textVisible,window->contentItem()) && engine.rootContext()->contextProperty("desktop").value<QObject*>()==nullptr;
        bool previewReady=imageReady(imageReady,window->contentItem());
        qInfo() << "Smoke image preview:" << previewReady << "TIFF:" << QImageReader::supportedImageFormats().contains("tiff");
        ok = ok && previewReady && QImageReader::supportedImageFormats().contains("tiff");
        ok=ok && QMetaObject::invokeMethod(window,"captureContext",Q_ARG(QVariant,1));
        if(!ok) {qInfo("QML smoke: FAIL"); app.exit(1); return;}
        QObject::connect(&history,&HistoryModel::totalChanged,&app,[&] {
            QTimer::singleShot(0,&app,[&] {
                if(history.rowCount()!=3 || history.loading()) return;
                const bool selected=window->property("selectedId").toString()==history.idAt(0) && window->property("menuItemId").toString()!=history.idAt(0) && !window->property("menuItemId").toString().isEmpty();
                qInfo("QML smoke: %s",selected?"PASS":"FAIL"); app.exit(selected?0:1);
            });
        });
        history.createText("更新选择验证");
        QTimer::singleShot(3500,&app,[&] {qCritical("QML smoke timed out waiting for refreshed selection"); app.exit(1);});
    });
    return app.exec();
}
