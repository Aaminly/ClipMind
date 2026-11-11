#include <QScopeGuard>
#include <QtTest>
#include <QQmlExpression>
#include <QApplication>
#include <QFontDatabase>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QStyleHints>
#include <QScreen>
#include <QWheelEvent>
#include <QMimeData>
#include <QQuickImageProvider>
#include "core/ClipboardFormats.h"
#include <QDragEnterEvent>
#include <QDropEvent>
#include "core/HistoryModel.h"
#include "core/AppSettings.h"
#include "core/AiClient.h"
#include "core/LocalWiki.h"
#include "core/HistoryIntelligence.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QClipboard>
#include <QCryptographicHash>
#include <QJsonArray>
#include "platform/DesktopBridge.h"
class MouseTests : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    std::unique_ptr<HistoryModel> history;
    std::unique_ptr<AppSettings> settings;
    std::unique_ptr<AiClient> ai;
    std::unique_ptr<LocalModels> localModels;
    std::unique_ptr<LocalWiki> wiki;
    std::unique_ptr<HistoryIntelligence> intelligence;
    std::unique_ptr<DesktopBridge> desktop;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow* window=nullptr;
    QQuickItem* list=nullptr;
    QQuickItem* tile(int index) {
        auto find=[&](auto&& self,QQuickItem* item)->QQuickItem* {
            if(item->property("clipId").toString()==history->idAt(index)) return item;
            for(auto* child:item->childItems()) if(auto* hit=self(self,child)) return hit;
            return nullptr;
        };
        return find(find,window->contentItem());
    }
    QQuickItem* named(const QString& name) {
        auto find=[&](auto&& self,QQuickItem* item)->QQuickItem* {
            if(item->objectName()==name) return item;
            for(auto* child:item->childItems()) if(auto* hit=self(self,child)) return hit;
            return nullptr;
        };
        return find(find,window->contentItem());
    }
    QPoint body(int index) {return tile(index)->mapToScene(QPointF(70,120)).toPoint();}
    void wheel(QPoint pos,QPoint angle,QPoint pixels={}) {
        QWheelEvent event(pos,window->mapToGlobal(pos),pixels,angle,Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QCoreApplication::sendEvent(window,&event);
        QCoreApplication::processEvents();
    }
private slots:
    void relatedAreaKeepsCardGeometryInBothThemes() {
        auto* related=named("relatedClips");QVERIFY(related);
        const QString longToken="{\n  \"id_token\": \"eyJhbGciOiJSUzI1NiIsImtpZCI6IkxvbmdVbmJyb2tlblRva2VuVGhhdE11c3ROZXZlckxlYXZlVGhlUmVsYXRlZENsaXBBcmVh\"\n}";
        const QVariantList records{QVariantMap{{"id","first"},{"title","登录请求"},{"preview",longToken},{"sourceApp","VS Code"}},QVariantMap{{"id","second"},{"title","认证处理"},{"preview","检查请求头中的令牌是否已过期"},{"sourceApp","浏览器"}}};
        related->setProperty("records",records);window->setProperty("relatedSlotReserved",true);
        QTRY_VERIFY(related->isVisible());QCOMPARE(tile(0)->width(),240.);
        const auto oneLinePreview=longToken.simplified();
        auto findText=[&](auto&& self,QQuickItem* item)->QQuickItem* {
            if(item->property("text").toString()==oneLinePreview) return item;
            for(auto* child:item->childItems()) if(auto* hit=self(self,child)) return hit;
            return nullptr;
        };
        auto* preview=findText(findText,related);QVERIFY(preview);
        const auto previewRight=preview->mapToItem(related,QPointF(preview->width(),0)).x();
        QVERIFY2(previewRight<=related->width(),qPrintable(QString("related preview ends at %1 outside width %2").arg(previewRight).arg(related->width())));
        const auto x=list->x();QVERIFY(x>=270);const auto current=list->property("currentIndex");
        for(bool dark:{true,false}) {
            settings->setValue("theme",dark?"dark":"light");
            qApp->styleHints()->setColorScheme(dark?Qt::ColorScheme::Dark:Qt::ColorScheme::Light);
            window->setColor(dark?QColor("#252729"):QColor("#f5f5f7"));QTest::qWait(40);
            QCOMPARE(list->x(),x);QCOMPARE(list->property("currentIndex"),current);
            if(auto path=qEnvironmentVariable("CLIPBOARD_RELATED_CAPTURE");!path.isEmpty()) QVERIFY(window->grabWindow().save(path+(dark?"-dark.png":"-light.png")));
        }
        related->setProperty("records",QVariantList{});QTest::qWait(20);QCOMPARE(list->x(),x);
    }
    void modelDownloadProgressAndReadinessInBothThemes() {
        QTcpServer server;QVERIFY(server.listen(QHostAddress::LocalHost));
        const QByteArray data(65536,'x');QJsonArray manifest;
        for(const auto& role:{"generation","embedding"}) manifest.append(QJsonObject{
            {"role",role},{"bytes",data.size()},
            {"sha256",QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex())},
            {"downloadUrl",QString("http://127.0.0.1:%1/%2").arg(server.serverPort()).arg(role)}});
        auto previousModels=std::move(localModels);auto previousWiki=std::move(wiki);
        localModels=std::make_unique<LocalModels>(temp.filePath("download-ui"),manifest);
        wiki=std::make_unique<LocalWiki>(temp.filePath("download-ui.sqlite"),QCoreApplication::applicationFilePath(),localModels.get());
        engine->rootContext()->setContextProperty("localWiki",wiki.get());
        QVERIFY(QMetaObject::invokeMethod(window,"openWiki",Q_ARG(QVariant,QVariant(QStringList{history->idAt(0)}))));
        auto* view=window->findChild<QQuickWindow*>("wikiWindow");QVERIFY(view);
        auto* button=view->findChild<QQuickItem*>("downloadLocalModels");QVERIFY(button);
        QVERIFY(!localModels->busy());QVERIFY(!server.hasPendingConnections());
        QVERIFY(QMetaObject::invokeMethod(button,"clicked"));QVERIFY(localModels->busy());
        auto* percent=view->findChild<QQuickItem*>("localModelPercent");QVERIFY(percent);
        auto* progress=view->findChild<QQuickItem*>("localModelProgress");QVERIFY(progress);
        auto* generate=view->findChild<QQuickItem*>("wikiGenerate");QVERIFY(generate);
        for(int i=0;i<2;i++) {
            QTRY_VERIFY(server.hasPendingConnections());auto* socket=server.nextPendingConnection();
            QTRY_VERIFY(socket->bytesAvailable()>0);socket->readAll();
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: 65536\r\nConnection: close\r\n\r\n"+data.left(32768));socket->flush();
            QTRY_VERIFY(localModels->progress()>i*50);QVERIFY(percent->isVisible());QVERIFY(progress->isVisible());
            QCOMPARE(percent->property("text").toString(),QString::number(localModels->progress())+"%");
            QVERIFY(!generate->isEnabled());QVERIFY(progress->width()>150);
            for(bool dark:{true,false}) {
                qApp->styleHints()->setColorScheme(dark?Qt::ColorScheme::Dark:Qt::ColorScheme::Light);
                view->setProperty("dark",dark);QTest::qWait(40);
                if(auto path=qEnvironmentVariable("CLIPBOARD_MODEL_CAPTURE");!path.isEmpty()) QVERIFY(view->grabWindow().save(path+(dark?"-dark.png":"-light.png")));
            }
            socket->write(data.mid(32768));socket->disconnectFromHost();
        }
        QTRY_VERIFY(localModels->ready());QVERIFY(generate->isEnabled());QVERIFY(!button->isVisible());
        QVERIFY(!percent->isVisible());QVERIFY(!wiki->draft().value("sources").toList().isEmpty());
    }
    void wikiExplainsModelDownloadBeforeAiUse() {
        QVERIFY(QMetaObject::invokeMethod(window,"openWiki",Q_ARG(QVariant,QVariant(QStringList{history->idAt(0)}))));
        auto* view=window->findChild<QQuickWindow*>("wikiWindow");QVERIFY(view);
        auto* download=view->findChild<QQuickItem*>("downloadLocalModels");QVERIFY(download);
        QVERIFY(download->isVisible());QVERIFY(download->isEnabled());
        auto* generate=view->findChild<QQuickItem*>("wikiGenerate");QVERIFY(generate);QVERIFY(!generate->isEnabled());
        auto* notice=view->findChild<QQuickItem*>("localModelNotice");QVERIFY(notice);
        QVERIFY(notice->property("text").toString().contains("检索"));
        QVERIFY(notice->property("text").toString().contains("2.47"));
        view->resize(860,620);QTest::qWait(40);
        auto* body=view->findChild<QQuickItem*>("wikiBody");QVERIFY(body);QVERIFY(body->height()>=120);
        auto* save=view->findChild<QQuickItem*>("wikiSave");QVERIFY(save);
        QVERIFY(save->mapToScene(QPointF(0,save->height())).y()<=view->height());
        for(bool dark:{true,false}) {
            qApp->styleHints()->setColorScheme(dark?Qt::ColorScheme::Dark:Qt::ColorScheme::Light);
            view->setProperty("dark",dark);QTest::qWait(40);
            if(auto path=qEnvironmentVariable("CLIPBOARD_MODEL_CAPTURE");!path.isEmpty()) QVERIFY(view->grabWindow().save(path+(dark?"-idle-dark.png":"-idle-light.png")));
        }
    }
    void init() {
        history=std::make_unique<HistoryModel>(":memory:",nullptr);
        for(int i=0;i<30;i++) QVERIFY(history->createText(QString("Mouse test record %1").arg(i)));
        settings=std::make_unique<AppSettings>(temp.filePath("settings.ini"));
        desktop=std::make_unique<DesktopBridge>();
        ai=std::make_unique<AiClient>(temp.filePath("ai.json"));
        localModels=std::make_unique<LocalModels>(temp.filePath("models"));
        wiki=std::make_unique<LocalWiki>(temp.filePath("wiki.sqlite"),qEnvironmentVariable("CLIPMIND_LOCAL_WORKER"),localModels.get());
        intelligence=std::make_unique<HistoryIntelligence>(temp.filePath("history.sqlite"),"",localModels.get());
        engine=std::make_unique<QQmlApplicationEngine>();
        engine->rootContext()->setContextProperty("aiClient",ai.get());
        engine->rootContext()->setContextProperty("localWiki",wiki.get());
        engine->rootContext()->setContextProperty("historyIntelligence",intelligence.get());
        engine->rootContext()->setContextProperty("systemUiFont",QFontDatabase::systemFont(QFontDatabase::GeneralFont));
        engine->rootContext()->setContextProperty("history",history.get());
        engine->rootContext()->setContextProperty("preferences",settings.get());
        engine->rootContext()->setContextProperty("desktop",desktop.get());
        engine->rootContext()->setContextProperty("mcpCommand",QString("/Applications/ClipMind.app/Contents/MacOS/AIClipboardMCP"));
        engine->load(QUrl::fromLocalFile(QStringLiteral(CLIPBOARD_QML_DIR "/Main.qml")));
        QVERIFY(!engine->rootObjects().isEmpty());
        window=qobject_cast<QQuickWindow*>(engine->rootObjects().first()); QVERIFY(window);
        window->setWidth(800); window->setHeight(324); window->show();
        list=window->findChild<QQuickItem*>("historyList"); QVERIFY(list);
        QTRY_VERIFY(tile(2)); QTest::qWait(30);
    }
    void cleanup() {engine.reset();intelligence.reset();wiki.reset();localModels.reset();ai.reset();settings.reset();history.reset();desktop.reset();}
    void statusToastMatchesTheme() {
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            QVERIFY(history->removeItems({history->idAt(0)}));
            auto find=[&](auto&& self,QQuickItem* item)->QQuickItem* {
                if(item->property("text").toString()==history->status()) return item;
                for(auto* child:item->childItems()) if(auto* hit=self(self,child)) return hit;
                return nullptr;
            };
            auto* text=find(find,window->contentItem());QVERIFY(text);
            auto* toast=text->parentItem();QVERIFY(toast->isVisible());
            const auto background=toast->property("color").value<QColor>();
            const auto foreground=text->property("color").value<QColor>();
            QVERIFY(theme=="dark" ? background.lightnessF()<0.25 : background.lightnessF()>0.85);
            QVERIFY(theme=="dark" ? foreground.lightnessF()>0.85 : foreground.lightnessF()<0.25);
            if(auto path=qEnvironmentVariable("CLIPMIND_TOAST_CAPTURE");!path.isEmpty()) {
                QTest::qWait(50);
                QVERIFY(window->grabWindow().save(path+"-"+theme+".png"));
            }
        }
    }
    void deleteKeysRemoveSelectedCardButPreserveSearchEditing() {
        for(auto key:{Qt::Key_Backspace,Qt::Key_Delete}) {
            const auto id=history->idAt(1);
            const int total=history->total();
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,body(1));
            QTest::keyClick(window,key);
            QCOMPARE(history->total(),total-1);
            QVERIFY(history->idAt(1)!=id);
            QVERIFY(history->canUndo());
            history->undoDelete();
            QCOMPARE(history->total(),total);
        }
        auto* search=window->findChild<QQuickItem*>("searchField");QVERIFY(search);
        search->setProperty("text","abc");search->forceActiveFocus();
        search->setProperty("cursorPosition",3);
        const int total=history->total();
        QTest::keyClick(window,Qt::Key_Backspace);
        QCOMPARE(search->property("text").toString(),QString("ab"));
        QCOMPARE(history->total(),total);
        QVERIFY(!history->canUndo());
    }
    void spaceReopensPreviewImmediatelyAfterSelectingCard() {
        if(QGuiApplication::platformName()!="cocoa") QSKIP("Requires native macOS preview");
        auto previousHistory=std::move(history);
        history=std::make_unique<HistoryModel>(":memory:",desktop.get());
        for(int i=0;i<3;i++) QVERIFY(history->createText(QString("Preview record %1").arg(i)));
        engine->rootContext()->setContextProperty("history",history.get());
        QTRY_VERIFY(tile(2));
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,body(0));
            QTest::keyClick(window,Qt::Key_Space);
            QTRY_VERIFY(desktop->previewVisible());
            QTest::qWait(300);
            for(int index:{1,2,0}) {
                desktop->pointerPressed(window->mapToGlobal(body(index)));
                QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,body(index));
                QCOMPARE(list->property("currentIndex").toInt(),index);
                QTest::keyClick(window,Qt::Key_Space);
                QTest::qWait(300);
                QVERIFY(desktop->previewVisible());
                QVERIFY(window->property("previewOpened").toBool());
            }
            desktop->closePreview();
            QTRY_VERIFY(!desktop->previewVisible());
        }
    }
    void changingSelectionClosesPreview() {
        if(QGuiApplication::platformName()!="cocoa") QSKIP("Requires native macOS preview");
        auto previousHistory=std::move(history);
        history=std::make_unique<HistoryModel>(":memory:",desktop.get());
        for(int i=0;i<3;i++) QVERIFY(history->createText(QString("Preview record %1").arg(i)));
        engine->rootContext()->setContextProperty("history",history.get());
        QTRY_VERIFY(tile(2));
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,body(1));
            for(bool native:{false,true}) for(int direction:{-1,1}) {
                QTest::keyClick(window,Qt::Key_Space);
                QVERIFY(desktop->previewVisible());
                const int expected=list->property("currentIndex").toInt()+direction;
                if(native) desktop->previewNavigate(direction);
                else QTest::keyClick(window,direction<0?Qt::Key_Left:Qt::Key_Right);
                QCOMPARE(list->property("currentIndex").toInt(),expected);
                QVERIFY(!desktop->previewVisible());
                QVERIFY(!window->property("previewOpened").toBool());
                QTest::keyClick(window,Qt::Key_Space);
                QTest::qWait(300);
                QVERIFY(desktop->previewVisible());
                desktop->closePreview();
            }
        }
    }
    void clickingOutsideClosesSpacePreview() {
        if(QGuiApplication::platformName()!="cocoa") QSKIP("Requires native macOS preview");
        auto previousHistory=std::move(history);
        history=std::make_unique<HistoryModel>(":memory:",desktop.get());
        for(int i=0;i<3;i++) QVERIFY(history->createText(QString("Preview record %1").arg(i)));
        engine->rootContext()->setContextProperty("history",history.get());
        QTRY_VERIFY(tile(2));
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,body(0));
            QTest::keyClick(window,Qt::Key_Space);
            QTRY_VERIFY(desktop->previewVisible());
            QVERIFY(window->property("previewOpened").toBool());
            QTest::keyClick(window,Qt::Key_Right);
            QTRY_COMPARE(list->property("currentIndex").toInt(),1);
            QVERIFY(!desktop->previewVisible());
            QTest::keyClick(window,Qt::Key_Space);
            QCoreApplication::processEvents();
            QVERIFY(desktop->previewVisible());
            // Exercise the native pointer signal followed by Qt delivery of the same click.
            for(const auto point:{body(2),body(2),QPoint(400,30),QPoint(4,320)}) {
                desktop->pointerPressed(window->mapToGlobal(point));
                QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,point);
                QTRY_VERIFY(!desktop->previewVisible());
                QVERIFY(!window->property("previewOpened").toBool());
                QVERIFY(window->isVisible());
                list->forceActiveFocus();
                QTest::keyClick(window,Qt::Key_Space);
                QTRY_VERIFY(desktop->previewVisible());
            }
            QCOMPARE(list->property("currentIndex").toInt(),2);
            // A queued keyboard update must not reopen a dismissed preview.
            desktop->previewNavigate(-1);
            desktop->pointerPressed(window->mapToGlobal(QPoint(4,320)));
            QTRY_VERIFY(!desktop->previewVisible());
            QTest::qWait(100);
            QVERIFY(!desktop->previewVisible());
            QTest::keyClick(window,Qt::Key_Space);
            QTRY_VERIFY(desktop->previewVisible());
            QTest::keyClick(window,Qt::Key_Space);
            QTRY_VERIFY(!desktop->previewVisible());
        }
    }
    void wikiCollectEditAndSaveInBothThemes() {
        const auto id=history->idAt(0),original=history->fullText(id);
        QVERIFY(QMetaObject::invokeMethod(window,"openWiki",Q_ARG(QVariant,QVariant(QStringList{id}))));
        auto* view=window->findChild<QQuickWindow*>("wikiWindow");QVERIFY(view);QVERIFY(view->isVisible());
        QCOMPARE(wiki->pages().size(),0);
        QVERIFY(view->property("dirty").toBool());
        auto* title=view->findChild<QQuickItem*>("wikiTitle");auto* body=view->findChild<QQuickItem*>("wikiBody");
        auto* save=view->findChild<QQuickItem*>("wikiSave");QVERIFY(title&&body&&save);
        title->setProperty("text","测试知识页");body->setProperty("text","核对后的正文 [S1]");
        QVERIFY(QMetaObject::invokeMethod(save,"clicked"));QCOMPARE(wiki->pages().size(),1);
        QVERIFY(!view->property("dirty").toBool());
        QCOMPARE(history->fullText(id),original);
        if(wiki->ready()) {
            QVERIFY(wiki->search(original.left(100)));QTRY_VERIFY_WITH_TIMEOUT(!wiki->busy(),180000);
            QVERIFY2(wiki->error().isEmpty(),qPrintable(wiki->error()));QVERIFY(!wiki->hits().isEmpty());
            QQuickItem* hit=nullptr;
            const auto findHit=[&]{QList<QQuickItem*> pending{view->contentItem()};while(!pending.isEmpty()) {auto* item=pending.takeLast();if(item->objectName()=="wikiHitPage") {hit=item;return true;}pending.append(item->childItems());}return false;};
            QTRY_VERIFY(findHit());
            QVERIFY(hit->isVisible());QVERIFY(QMetaObject::invokeMethod(hit,"clicked"));
            QCOMPARE(wiki->draft().value("title").toString(),QString("测试知识页"));
        }
        for(bool dark:{true,false}) {
            qApp->styleHints()->setColorScheme(dark?Qt::ColorScheme::Dark:Qt::ColorScheme::Light);
            view->setProperty("dark",dark);QTest::qWait(80);
            QVERIFY(body->width()>300);QVERIFY(body->height()>100);
            if(auto path=qEnvironmentVariable("CLIPBOARD_WIKI_CAPTURE");!path.isEmpty()) QVERIFY(view->grabWindow().save(path+(dark?"-dark.png":"-light.png")));
        }
        QVERIFY(wiki->collect(QVariantList{QVariantMap{{"id",id},{"title","补充资料"},{"text",original}}}));
        auto* merge=view->findChild<QQuickItem*>("wikiMerge");QVERIFY(merge);QVERIFY(merge->isEnabled());
        body->setProperty("text","不能被合并操作覆盖的手工编辑");
        QVERIFY(!merge->isEnabled());QVERIFY(view->property("dirty").toBool());
        wiki->discard();QVERIFY(wiki->draft().isEmpty());QVERIFY(!view->property("dirty").toBool());
    }
    void aiWindowGeneratesAndCopiesInBothThemes() {
        auto previousHistory=std::move(history);
        history=std::make_unique<HistoryModel>(":memory:",desktop.get());
        QVERIFY(history->createText("First source"));QVERIFY(history->createText("Second source"));
        engine->rootContext()->setContextProperty("history",history.get());
        QTcpServer server;QVERIFY(server.listen(QHostAddress::LocalHost));
        QVERIFY(ai->saveConfiguration(QString("http://127.0.0.1:%1/v1").arg(server.serverPort()),"test-model",""));
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            qApp->styleHints()->setColorScheme(theme=="dark" ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
            const auto id=history->idAt(0);const auto original=history->fullText(id);
            QVERIFY(QMetaObject::invokeMethod(window,"openAi",Q_ARG(QVariant,QVariant(QStringList{id,history->idAt(1)}))));
            auto* aiWindow=window->findChild<QQuickWindow*>("aiWindow");QVERIFY(aiWindow);QTRY_VERIFY(aiWindow->isVisible());
            QCOMPARE(aiWindow->property("sources").toList().size(),2);
            auto* generate=aiWindow->findChild<QQuickItem*>("aiGenerate");QVERIFY(generate);
            auto* output=aiWindow->findChild<QQuickItem*>("aiResult");QVERIFY(output);
            QVERIFY(QMetaObject::invokeMethod(generate,"clicked"));QTRY_VERIFY(ai->busy());
            QTRY_VERIFY(server.hasPendingConnections());auto* socket=server.nextPendingConnection();
            QTRY_VERIFY(socket->bytesAvailable()>0);socket->readAll();
            QByteArray body=R"({"choices":[{"message":{"content":"Generated result"},"finish_reason":"stop"}]})";
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: "+QByteArray::number(body.size())+"\r\nConnection: close\r\n\r\n"+body);socket->flush();socket->disconnectFromHost();
            QTRY_COMPARE(output->property("text").toString(),QString("Generated result"));
            output->setProperty("text","Edited result");
            QVERIFY(QMetaObject::invokeMethod(aiWindow,"configureRequested"));
            auto* settingsWindow=window->findChild<QQuickWindow*>("settingsWindow");QVERIFY(settingsWindow);
            QTRY_VERIFY(settingsWindow->isVisible());QVERIFY(!aiWindow->isVisible());
            settingsWindow->hide();QTRY_VERIFY(aiWindow->isVisible());
            QCOMPARE(output->property("text").toString(),QString("Edited result"));
            if(auto path=qEnvironmentVariable("CLIPBOARD_AI_CAPTURE"); !path.isEmpty()) {
                QTest::qWait(100);QVERIFY(aiWindow->grabWindow().save(path+"-"+theme+".png"));
            }
            auto* copy=aiWindow->findChild<QQuickItem*>("aiCopy");QVERIFY(copy);QVERIFY(QMetaObject::invokeMethod(copy,"clicked"));
            QCOMPARE(history->status(),QString("已复制 AI 结果"));
            if(QGuiApplication::platformName()!="offscreen") QCOMPARE(QGuiApplication::clipboard()->text(),QString("Edited result"));
            QCOMPARE(history->fullText(id),original);
            auto* savedName=aiWindow->findChild<QQuickItem*>("aiInstructionName");QVERIFY(savedName);
            savedName->setProperty("text","test "+theme);
            auto* save=aiWindow->findChild<QQuickItem*>("aiSaveInstruction");QVERIFY(save);QVERIFY(QMetaObject::invokeMethod(save,"clicked"));
            AiClient loaded(temp.filePath("ai.json"));QVERIFY(!loaded.instructions().isEmpty());
            QCOMPARE(loaded.instructions().last().toMap()["name"].toString(),QString("test "+theme));
            QVERIFY(settings->setValue("destination","clipboard"));history->applyPreferences(settings->values());
            auto* paste=aiWindow->findChild<QQuickItem*>("aiPaste");QVERIFY(paste);
            QVERIFY(QMetaObject::invokeMethod(paste,"clicked"));QTRY_VERIFY(!aiWindow->isVisible());
            QVERIFY(!aiWindow->property("awaitingPaste").toBool());
            QCOMPARE(history->fullText(id),original);
        }
    }
    void actionButtonLabelsAreVisuallyCentered() {
        if(QGuiApplication::platformName()=="offscreen") QSKIP("Requires a native painted button bezel");
        QVERIFY(QMetaObject::invokeMethod(window,"openAi",Q_ARG(QVariant,QVariant(QStringList{history->idAt(0)}))));
        auto* settingsWindow=window->findChild<QQuickWindow*>("settingsWindow");QVERIFY(settingsWindow);
        settingsWindow->setProperty("page",3);settingsWindow->show();
        for(const auto& theme:QStringList{"dark","light"}) {
            QVERIFY(settings->setValue("theme",theme));
            qApp->styleHints()->setColorScheme(theme=="dark" ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
            for(const auto& name:QStringList{"aiSettingsButton","aiSourceButton","aiGenerate","aiSaveInstruction","aiCopy","aiSaveConfiguration","copyMcpPath"}) {
                auto* button=window->findChild<QQuickItem*>(name);QVERIFY(button);
                for(int state=0;state<3;++state) {
                    button->setEnabled(state!=1);button->setProperty("down",state==2);QTest::qWait(40);
                    const auto screenshot=button->window()->grabWindow();const auto dpr=screenshot.devicePixelRatio();
                    const auto rect=button->mapRectToScene(QRectF(0,0,button->width(),button->height()));
                    const auto crop=screenshot.copy(QRect(qRound(rect.x()*dpr),qRound(rect.y()*dpr),qRound(rect.width()*dpr),qRound(rect.height()*dpr)));
                    // Compare painted ink and bezel, not the control box: native top space is transparent.
                    QMap<QRgb,int> counts;
                    for(int y=0;y<crop.height();++y) for(int x=0;x<crop.width();++x) ++counts[crop.pixel(x,y)];
                    QRgb fill=0;int count=0;
                    for(auto i=counts.begin();i!=counts.end();++i) if(i.value()>count) {count=i.value();fill=i.key();}
                    QRect bezel,ink;
                    for(int y=0;y<crop.height();++y) for(int x=0;x<crop.width();++x) {
                        const auto pixel=crop.pixel(x,y);const QRect point(x,y,1,1);
                        if(pixel==fill) bezel=bezel.united(point);
                        const auto contrast=theme=="dark" ? qGray(pixel)-qGray(fill) : qGray(fill)-qGray(pixel);
                        if(contrast>25) ink=ink.united(point);
                    }
                    QVERIFY(!bezel.isEmpty());QVERIFY(!ink.isEmpty());
                    const auto offset=(QRectF(ink).center()-QRectF(bezel).center())/dpr;
                    QVERIFY2(qAbs(offset.y())<=1 && qAbs(offset.x())<=1,
                        qPrintable(QString("%1 %2 state %3: painted offset (%4, %5)").arg(name,theme).arg(state).arg(offset.x()).arg(offset.y())));
                    if(auto path=qEnvironmentVariable("CLIPBOARD_BUTTON_CAPTURE"); !path.isEmpty())
                        QVERIFY(crop.save(path+"-"+name+"-"+theme+"-"+QString::number(state)+".png"));
                }
                button->setProperty("down",false);
            }
        }
    }
    void aiSettingsSaveAndValidateInBothThemes() {
        auto* settingsWindow=window->findChild<QQuickWindow*>("settingsWindow");QVERIFY(settingsWindow);
        settingsWindow->setProperty("page",3);settingsWindow->show();
        auto* endpoint=settingsWindow->findChild<QQuickItem*>("aiEndpoint");QVERIFY(endpoint);
        auto* model=settingsWindow->findChild<QQuickItem*>("aiModel");QVERIFY(model);
        auto* save=settingsWindow->findChild<QQuickItem*>("aiSaveConfiguration");QVERIFY(save);
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            qApp->styleHints()->setColorScheme(theme=="dark" ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
            endpoint->setProperty("text","https://example.com/v1");model->setProperty("text","test-model");
            QVERIFY(QMetaObject::invokeMethod(save,"clicked"));QCOMPARE(ai->endpoint(),QString("https://example.com/v1"));
            QCOMPARE(ai->model(),QString("test-model"));
            if(auto path=qEnvironmentVariable("CLIPBOARD_AI_CAPTURE"); !path.isEmpty()) {
                QTest::qWait(100);QVERIFY(settingsWindow->grabWindow().save(path+"-settings-"+theme+".png"));
            }
            endpoint->setProperty("text","http://example.com/v1");QVERIFY(QMetaObject::invokeMethod(save,"clicked"));
            QCOMPARE(ai->endpoint(),QString("https://example.com/v1"));QVERIFY(!ai->error().isEmpty());
        }
        settingsWindow->hide();
    }
    void quickPasteBadgesFollowHeldModifierAndWindowVisibility() {
        auto* badge=tile(0)->findChild<QQuickItem*>("quickPasteBadge"); QVERIFY(badge);
        list->forceActiveFocus(); QVERIFY(!badge->isVisible());
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            QTest::keyPress(window,Qt::Key_Control);
            QTRY_VERIFY(badge->isVisible());
            QCOMPARE(tile(0)->property("quickPasteNumber").toInt(),1);
            QCOMPARE(tile(2)->property("quickPasteNumber").toInt(),3);
            if(auto path=qEnvironmentVariable("CLIPBOARD_QUICK_PASTE_CAPTURE"); !path.isEmpty()) {
                QTest::qWait(50); QVERIFY(window->grabWindow().save(path+"-"+theme+".png"));
            }
            QTest::keyRelease(window,Qt::Key_Control); QTRY_VERIFY(!badge->isVisible());
            QKeyEvent lateRelease(QEvent::KeyRelease,Qt::Key_1,Qt::ControlModifier);
            QCoreApplication::sendEvent(window,&lateRelease);
            QVERIFY(!badge->isVisible());
        }
        QTest::keyPress(window,Qt::Key_Control); QTRY_VERIFY(badge->isVisible());
        window->hide(); window->show(); QTRY_VERIFY(!badge->isVisible());
        QTest::keyRelease(window,Qt::Key_Control);
        QVERIFY(settings->setValue("quickPasteModifier",int(Qt::AltModifier)));
        QTest::keyPress(window,Qt::Key_Control); QVERIFY(!badge->isVisible()); QTest::keyRelease(window,Qt::Key_Control);
        QTest::keyPress(window,Qt::Key_Alt); QTRY_VERIFY(badge->isVisible()); QTest::keyRelease(window,Qt::Key_Alt);
        QVERIFY(settings->setValue("quickPasteModifier",int(Qt::ControlModifier)));
    }
    void quickPasteWorksFromSearchAndUsesFilteredList() {
        QVERIFY(QMetaObject::invokeMethod(window,"openSearch"));
        auto* search=named("searchField"); QVERIFY(search->hasActiveFocus());
        QSignalSpy requested(window,SIGNAL(quickPasteRequested(int,bool))); QVERIFY(requested.isValid());
        QTest::keyClick(window,Qt::Key_2,Qt::ControlModifier);
        QTRY_COMPARE(requested.count(),1);
        QCOMPARE(requested.takeFirst(),QVariantList({1,false}));
        QTest::keyClick(window,Qt::Key_3,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_COMPARE(requested.count(),1);
        QCOMPARE(requested.takeFirst(),QVariantList({2,true}));
        search->setProperty("text","record 29"); QTRY_COMPARE(history->rowCount(),1);
        QTest::keyClick(window,Qt::Key_2,Qt::ControlModifier); QCOMPARE(requested.count(),0);
        QTest::keyClick(window,Qt::Key_1,Qt::ControlModifier); QTRY_COMPARE(requested.count(),1);
        QCOMPARE(requested.takeFirst(),QVariantList({0,false}));
        QTest::keyClick(window,Qt::Key_1); QCOMPARE(requested.count(),0);
    }
    void shortcutHintsUseCurrentPlatformAndSavedBinding() {
        QVERIFY(history->removeItems({history->idAt(0)}));
        QVERIFY(!history->status().contains(" / "));
        QVERIFY(history->status().contains(QKeySequence("Ctrl+Z").toString(QKeySequence::NativeText)));
        QVERIFY(settings->setValue("stackShortcut","Alt+K"));
        auto* next=window->findChild<QObject*>("pasteNextAction"); QVERIFY(next);
        QVERIFY(next->property("text").toString().contains(QKeySequence("Alt+K").toString(QKeySequence::NativeText)));
        QVERIFY(settings->setValue("stackShortcut","Ctrl+Alt+N"));
    }
    void brandLogoLoadsInBothThemes() {
        auto* logo=window->findChild<QQuickItem*>("brandLogo"); QVERIFY(logo);
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            QCOMPARE(logo->property("status").toInt(),1);
            QCOMPARE(logo->width(),32.0);
            QCOMPARE(window->title(),QString("ClipMind"));
        }
    }
    void fileCardsOnlyShowRealExtensions() {
        auto* card=tile(0); QVERIFY(card);
        card->setProperty("kind","file");
        auto* metadata=card->findChild<QQuickItem*>("clipMetadata"); QVERIFY(metadata);
        auto* size=card->findChild<QQuickItem*>("itemSize"); QVERIFY(size);
        card->setProperty("sizeLabel","2.5 MB");
        QCOMPARE(size->property("text").toString(),QString("2.5 MB"));
        QVERIFY(size->isVisible());
        QVERIFY(size->x()>metadata->x());
        const QList<QPair<QString,QString>> cases={
            {"11015918",""},{"README",""},{".env",""},{"report.",""},
            {"file:///.file/id=6571367.11015918",""},
            {"report.pdf","PDF"},{"REPORT.ZIP","ZIP"},{"archive.tar.gz","GZ"}
        };
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            for(const auto& [name,extension]:cases) {
                card->setProperty("title",name);
                card->setProperty("preview",name);
                QCOMPARE(metadata->property("text").toString(),extension);
                QCOMPARE(metadata->isVisible(),!extension.isEmpty());
            }
        }
    }
    void textCardsShowBytesAtBottomRight() {
        auto* card=tile(0); QVERIFY(card);
        card->setProperty("kind","text");
        card->setProperty("sizeLabel","14 B");
        auto* size=card->findChild<QQuickItem*>("itemSize"); QVERIFY(size);
        QVERIFY(size->isVisible());
        QCOMPARE(size->property("text").toString(),QString("14 B"));
        QVERIFY(size->x()>card->findChild<QQuickItem*>("clipMetadata")->x());
    }
    void imageCardsHaveThumbnailsWithoutTypeLabels() {
        class PreviewProvider:public QQuickImageProvider {
        public:
            Clip clip;
            PreviewProvider():QQuickImageProvider(Image) {}
            QImage requestImage(const QString&,QSize* size,const QSize& requested) override {auto image=clipboardPreview(clip,requested); if(size) *size=image.size(); return image;}
        };
        QImage image(80,40,QImage::Format_RGB32);image.fill(Qt::green);
        const auto path=temp.filePath("card image.png");QVERIFY(image.save(path));
        Clip clip;clip.kind="file";clip.text=QUrl::fromLocalFile(path).toString();clip.title=clip.text;clip.parts={{{"public.file-url",QUrl::fromLocalFile(path).toEncoded()}}};
        auto* provider=new PreviewProvider;provider->clip=clip;engine->addImageProvider("clips",provider);
        history->capture(clip); QTRY_VERIFY(tile(0));
        auto* thumbnail=tile(0)->findChild<QQuickItem*>("clipImage");QVERIFY(thumbnail);
        QTRY_COMPARE(thumbnail->property("status").toInt(),1);
        history->setImageDimensions(history->idAt(0),QSize(80,40));
        QVERIFY(tile(0)->findChild<QQuickItem*>("clipMetadata")->isVisible());
        QCOMPARE(tile(0)->findChild<QQuickItem*>("clipMetadata")->property("text").toString(),QString("80 × 40"));
        QPointer<QQuickItem> original=tile(0);
        QSignalSpy imageReloads(thumbnail,thumbnail->metaObject()->property(thumbnail->metaObject()->indexOfProperty("status")).notifySignal());
        QVERIFY(imageReloads.isValid());
        history->refresh(); QTest::qWait(30);
        QCOMPARE(tile(0),original.data()); QCOMPARE(thumbnail->property("status").toInt(),1);
        QVERIFY(history->createText("New capture preserves existing image")); QTest::qWait(30);
        QCOMPARE(tile(1),original.data()); QCOMPARE(thumbnail->property("status").toInt(),1);
        QCOMPARE(imageReloads.count(),0);
        tile(1)->setProperty("kind","image");
        QVERIFY(tile(1)->findChild<QQuickItem*>("clipMetadata")->isVisible());
    }
    void panelBorderUsesSubtleThemeSpecificContrast() {
        auto* frame=window->findChild<QQuickItem*>("panelFrame"); QVERIFY(frame);
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            QQmlExpression color(engine->rootContext(),frame,"border.color");
            QCOMPARE(color.evaluate().value<QColor>(),QColor(theme=="dark" ? "#16ffffff" : "#26000000"));
            QQmlExpression width(engine->rootContext(),frame,"border.width"); QCOMPARE(width.evaluate().toDouble(),1.0);
        }
    }
    void panelLeavesNativeGlassVisibleInBothThemes() {
        QVERIFY(!window->property("background").value<QObject*>());
        window->setProperty("nativeGlass",true);
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            const auto surface=window->property("surface").value<QColor>();
            QVERIFY(surface.alphaF()>=0 && surface.alphaF()<0.2);
            QCOMPARE(window->height(),324);
            if(QGuiApplication::platformName()=="cocoa") {
                QTest::qWait(30);
                const auto image=window->grabWindow();QVERIFY(!image.isNull());
                const auto dpr=image.devicePixelRatio();
                QCOMPARE(image.pixelColor(qRound(4*dpr),qRound(100*dpr)).alpha(),0);
            }
        }
    }
    void panelMotionCanReverseWithoutHidingReopenedPanel() {
        QVERIFY(QMetaObject::invokeMethod(window,"presentPanel",Q_ARG(QVariant,100)));
        QVERIFY(window->isVisible()); QVERIFY(window->y()>100);
        QTRY_COMPARE(window->y(),100);
        QVERIFY(QMetaObject::invokeMethod(window,"dismissPanel"));
        QTest::qWait(50); QVERIFY(window->isVisible()); QVERIFY(window->y()>100);
        QVERIFY(QMetaObject::invokeMethod(window,"presentPanel",Q_ARG(QVariant,100)));
        QTRY_COMPARE(window->y(),100); QTest::qWait(220); QVERIFY(window->isVisible());
        QVERIFY(QMetaObject::invokeMethod(window,"dismissPanel")); QTRY_VERIFY(!window->isVisible());
    }
    void rapidPanelTogglesAtScreenBottomRemainResponsive_data() {
        QTest::addColumn<int>("screenIndex");
        for(int i=0;i<QGuiApplication::screens().size();i++)
            QTest::newRow(qPrintable(QString("screen-%1").arg(i)))<<i;
    }
    void rapidPanelTogglesAtScreenBottomRemainResponsive() {
        QFETCH(int,screenIndex);
        window->setScreen(QGuiApplication::screens().at(screenIndex));
        const auto area=window->screen()->geometry();
        const int restY=area.y()+area.height()-window->height();
        window->setWidth(area.width());window->setX(area.x());window->hide();
        connect(desktop.get(),&DesktopBridge::activated,window,[this,restY] {
            QMetaObject::invokeMethod(window,"presentPanel",Q_ARG(QVariant,restY));
            DesktopBridge::applyMaterial(window);window->raise();window->requestActivate();
        });
        connect(qGuiApp,&QGuiApplication::applicationStateChanged,window,[this](Qt::ApplicationState state) {
            QMetaObject::invokeMethod(window,"handleApplicationState",Q_ARG(QVariant,int(state)));
            if(state==Qt::ApplicationActive && !window->isVisible()) desktop->requestShow();
        });
        QSignalSpy shows(desktop.get(),&DesktopBridge::activated);
        QElapsedTimer heartbeatClock;heartbeatClock.start();
        qint64 longestPause=0;
        QTimer heartbeat;
        connect(&heartbeat,&QTimer::timeout,window,[&] {longestPause=qMax(longestPause,heartbeatClock.restart());});
        heartbeat.start(10);
        for(int interval:{0,1,10,40,80}) {
            shows.clear();
            QEventLoop events;
            QTimer keys;
            int press=0;
            connect(&keys,&QTimer::timeout,&events,[&] {
                desktop->togglePanel(window);
                if(++press==20) {keys.stop();QTimer::singleShot(1000,&events,&QEventLoop::quit);}
            });
            keys.start(interval);events.exec();
            QCOMPARE(shows.count(),1); // Reversals must not repeat full presentation and activation.
            QVERIFY2(!window->isVisible(),qPrintable(QString("interval=%1 y=%2 closing=%3").arg(interval).arg(window->y()).arg(window->property("panelClosing").toBool())));
            desktop->togglePanel(window);
            QTRY_COMPARE_WITH_TIMEOUT(window->y(),restY,2000);
            QVERIFY(window->isVisible());
            desktop->togglePanel(window);
            QTRY_VERIFY_WITH_TIMEOUT(!window->isVisible(),2000);
        }
        qInfo()<<"Longest main-thread pause:"<<longestPause<<"ms";
        QVERIFY2(longestPause<250,qPrintable(QString("Main thread stalled for %1 ms").arg(longestPause)));
    }
    void cardDividersSplitTheGapAndContentInsetsMatch() {
        auto* first=tile(0);auto* second=tile(1);QVERIFY(first);QVERIFY(second);
        auto* divider=first->findChild<QQuickItem*>("cardDivider");QVERIFY(divider);
        const qreal split=divider->mapToScene(QPointF(divider->width()/2,0)).x();
        const qreal firstRight=first->mapToScene(QPointF(first->width(),0)).x();
        const qreal secondLeft=second->mapToScene(QPointF(0,0)).x();
        QCOMPARE(split-firstRight,12.0);QCOMPARE(secondLeft-split,12.0);
        QCOMPARE(first->mapToScene(QPointF(0,0)).x(),split-firstRight);
        for(const auto* name:{"sourceByline","cardContent"}) {
            auto* left=first->findChild<QQuickItem*>(name);auto* right=second->findChild<QQuickItem*>(name);
            QVERIFY(left);QVERIFY(right);
            const auto leftEdge=left->mapToScene(QPointF(left->width(),0)).x();
            const auto rightEdge=right->mapToScene(QPointF(0,0)).x();
            QVERIFY(qAbs((split-leftEdge)-(rightEdge-split))<0.01);
        }
    }
    void panelUsesPasteDimensionsWithoutScalingContent() {
        QCOMPARE(window->height(),324);
        QCOMPARE(list->mapToScene(QPointF(0,0)),QPointF(12,72));
        QCOMPARE(list->height(),240.0);
        QCOMPARE(window->height()-list->y()-list->height(),12.0);
        QCOMPARE(tile(0)->size(),QSizeF(240,240));
        QCOMPARE(tile(1)->mapToScene(QPointF(0,0)).x()-tile(0)->mapToScene(QPointF(0,0)).x(),264.0);
        const auto fontScale=window->property("designScale").toDouble();
        window->setWidth(1261);QTest::qWait(30);
        QCOMPARE(tile(0)->size(),QSizeF(240,240));
        QCOMPARE(window->property("designScale").toDouble(),fontScale);
    }
    void boardMenuColorRowChangesColorAndKeepsSelection() {
        const auto id=history->createBoard("Color test","#50aa70");
        window->setProperty("menuBoard",id);
        auto* menu=window->findChild<QObject*>("boardMenu"); QVERIFY(menu);
        window->setWidth(1261); QTest::qWait(30);
        auto* tab=named("boardTab_"+id); QVERIFY(tab);
        QTest::mouseClick(window,Qt::RightButton,Qt::NoModifier,tab->mapToScene(QPointF(tab->width()/2,tab->height()/2)).toPoint());
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(menu->property("x").toDouble(),tab->mapToScene(QPointF(0,tab->height())).x());
        QCOMPARE(menu->property("y").toDouble(),tab->mapToScene(QPointF(0,tab->height())).y());
        QTest::qWait(100);
        auto findColor=[&](auto&& self,QQuickItem* item,const QString& name)->QQuickItem* {
            if(item->objectName()==name) return item;
            for(auto* child:item->childItems()) if(auto* found=self(self,child,name)) return found;
            return nullptr;
        };
        auto* content=menu->property("contentItem").value<QQuickItem*>(); QVERIFY(content);
        auto* green=findColor(findColor,content,"boardColor_绿色"); QVERIFY(green);
        auto* blue=findColor(findColor,content,"boardColor_蓝色"); QVERIFY(blue);
        QVERIFY(green->property("checked").toBool());
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            QVERIFY(QMetaObject::invokeMethod(menu,"open")); QTest::qWait(100);
            QVERIFY(blue->window()); QVERIFY(blue->isVisible());
            if(auto path=qEnvironmentVariable("CLIPBOARD_BOARD_MENU_CAPTURE"); !path.isEmpty())
                QVERIFY(blue->window()->grabWindow().save(path+"-"+theme+".png"));
            QTest::mouseClick(blue->window(),Qt::LeftButton,Qt::NoModifier,blue->mapToScene(QPointF(blue->width()/2,blue->height()/2)).toPoint());
            QTRY_VERIFY(!menu->property("visible").toBool());
            QCOMPARE(history->boards().last().toMap().value("name").toString(),QString("Color test"));
            QCOMPARE(history->boards().last().toMap().value("color").toString(),QString("#5aa9f5"));
            QVERIFY(blue->property("checked").toBool()); QVERIFY(!green->property("checked").toBool());
        }
    }
    void searchTextIsVerticallyCentered() {
        QVERIFY(QMetaObject::invokeMethod(window,"openSearch"));
        auto* search=named("searchField"); QVERIFY(search);
        search->setProperty("text",QStringLiteral("精修图形"));
        QTest::qWait(50);
        const auto glyphs=QFontMetricsF(search->property("font").value<QFont>()).tightBoundingRect(search->property("text").toString());
        const auto textCenter=search->property("baselineOffset").toDouble()+glyphs.center().y();
        // The offscreen platform substitutes its own system font; check optical alignment on the native platform.
        if(QGuiApplication::platformName()!="offscreen")
            QVERIFY2(qAbs(textCenter-search->height()/2)<=1,qPrintable(QString("Text center %1, field center %2").arg(textCenter).arg(search->height()/2)));
        QCOMPARE(search->property("font").value<QFont>().family(),QFontDatabase::systemFont(QFontDatabase::GeneralFont).family());
        QVERIFY(qAbs(search->property("cursorRectangle").toRectF().center().y()-search->height()/2)<=1);
        if(auto target=qEnvironmentVariable("CLIPBOARD_SEARCH_CAPTURE"); !target.isEmpty())
            for(const auto& theme:{QString("dark"),QString("light")}) {
                QVERIFY(settings->setValue("theme",theme)); QTest::qWait(50);
                QVERIFY(window->grabWindow().save(target+"-"+theme+".png"));
            }
    }
    void typingTypeNameShowsSuggestionAndFiltersCards() {
        class PreviewProvider:public QQuickImageProvider {
        public:
            PreviewProvider():QQuickImageProvider(Image) {}
            QImage requestImage(const QString&,QSize*,const QSize&) override {QImage image(40,40,QImage::Format_RGB32);image.fill(Qt::darkCyan);return image;}
        };
        engine->addImageProvider("clips",new PreviewProvider);
        engine->addImageProvider("sources",new PreviewProvider);
        for(const auto& kind:{"data","image","color","file","link"}) {
            Clip clip; clip.kind=kind; clip.title=kind; clip.parts={{{"text/plain",kind}}};
            history->capture(clip);
        }
        QTRY_COMPARE(history->rowCount(),35);
        auto* search=named("searchField"); QVERIFY(search);
        auto* suggestion=named("searchTypeSuggestion"); QVERIFY(suggestion);
        search->forceActiveFocus();
        const QList<QPair<QString,QString>> cases={{"un","data"},{"im","image"},{"co","color"},{"fi","file"},{"li","link"},{"te","text"}};
        for(const auto& [prefix,kind]:cases) {
            search->setProperty("text",prefix);
            QTRY_COMPARE(history->kindFilter(),kind);
            QTRY_COMPARE(history->rowCount(),kind=="text" ? 30 : 1);
            QVERIFY(suggestion->isVisible());
            QCOMPARE(suggestion->property("typeName").toString(),kind=="data" ? QString("Unknown") : kind.left(1).toUpper()+kind.mid(1));
        }
        search->setProperty("text","image"); QTRY_COMPARE(history->kindFilter(),QString("image"));
        QCOMPARE(suggestion->width(),qreal(120));
        QCOMPARE(suggestion->height(),qreal(34));
        QVERIFY(named("typeSuggestionShadow"));
        QVERIFY(named("typeSuggestionShadow")->isVisible());
        if(auto target=qEnvironmentVariable("CLIPBOARD_TYPE_SEARCH_CAPTURE"); !target.isEmpty())
            for(const auto& theme:{QString("dark"),QString("light")}) {
                QVERIFY(settings->setValue("theme",theme)); QTest::qWait(50);
                QVERIFY(window->grabWindow().save(target+"-"+theme+".png"));
            }
        search->setProperty("text","ordinary");
        QTRY_COMPARE(history->kindFilter(),QString());
        QVERIFY(!suggestion->isVisible());
    }
    void sharingAnchorTracksContextCardAfterScrolling() {
        QVERIFY(window->metaObject()->indexOfMethod("shareSelection()")>=0);
        for(const qreal offset:{qreal(0),qreal(264)}) {
            list->setProperty("contentX",offset);QTest::qWait(30);
            const int index=offset==0 ? 0 : 2;
            QVERIFY(QMetaObject::invokeMethod(window,"captureContext",Q_ARG(QVariant,index)));
            QVariant anchor;
            QVERIFY(QMetaObject::invokeMethod(window,"shareAnchor",Q_RETURN_ARG(QVariant,anchor),Q_ARG(QVariant,window->property("menuItemId"))));
            const auto expected=QRectF(tile(index)->mapToItem(window->contentItem(),QPointF()),tile(index)->size());
            QCOMPARE(anchor.toRectF(),expected);
        }
    }
    void textPreviewHasNoDuplicateHeader() {
        auto* preview=window->findChild<QQuickWindow*>("textPreviewWindow");QVERIFY(preview);
        auto* toolbar=preview->findChild<QQuickItem*>("textEditingToolbar");QVERIFY(toolbar);
        auto* content=preview->findChild<QQuickItem*>("textWindowContent");QVERIFY(content);
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            QVERIFY(QMetaObject::invokeMethod(preview,"loadText",Q_ARG(QVariant,QString("Preview content"))));
            preview->show();QTest::qWait(30);
            QVERIFY(!toolbar->isVisible());
            QVERIFY(content->mapToScene(QPointF()).y()<=12);
            QCOMPARE(preview->title(),QString("预览"));
            if(auto path=qEnvironmentVariable("CLIPBOARD_TEXT_PREVIEW_CAPTURE");!path.isEmpty())
                QVERIFY(preview->grabWindow().save(path+"-"+theme+".png"));
            preview->hide();
        }
        auto* editor=window->findChild<QQuickWindow*>("textEditorWindow");QVERIFY(editor);
        editor->show();QTest::qWait(30);
        QVERIFY(editor->findChild<QQuickItem*>("textEditingToolbar")->isVisible());
        editor->hide();
    }
    void searchWithTextStaysExpandedAfterBlur() {
        auto* search=named("searchField"); QVERIFY(search);
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            QVERIFY(QMetaObject::invokeMethod(window,"openSearch"));
            search->setProperty("text","Mouse");
            list->forceActiveFocus();
            QTRY_VERIFY(!search->hasActiveFocus());
            QCOMPARE(search->width(),qreal(180));
            search->setProperty("text","");
            QTRY_COMPARE(search->width(),qreal(28));
            QVERIFY(QMetaObject::invokeMethod(window,"openSearch"));
            QCOMPARE(search->width(),qreal(180));
            QTest::keyClick(window,Qt::Key_Down);
            QTRY_COMPARE(search->width(),qreal(28));
        }
    }
    void searchLosesFocusOnOutsideClick() {
        const auto board=history->createBoard("Focus target","#4c9aff");
        QTRY_VERIFY(named("boardTab_"+board)); QTest::qWait(30);
        auto* search=named("searchField"); QVERIFY(search);
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            for(int target=0;target<4;++target) {
                search->forceActiveFocus(); QTRY_VERIFY(search->hasActiveFocus()); QTest::qWait(30);
                const auto inside=search->mapToScene(QPointF(search->width()/2,16)).toPoint();
                QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,inside);
                QVERIFY(search->hasActiveFocus());
                const auto outside=target==0 ? QPoint(15,20) : target==1
                    ? named("boardTab_"+board)->mapToScene(QPointF(25,16)).toPoint() : target==2 ? body(0) : QPoint(790,270);
                QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,outside);
                QTest::qWait(50);
                QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,outside);
                QVERIFY2(!search->hasActiveFocus(),qPrintable(theme+QString::number(target)));
                QTRY_COMPARE(search->width(),qreal(28));
                if(target==1) { QCOMPARE(history->boardId(),board); history->setBoardId(""); QTRY_VERIFY(tile(0)); }
            }
        }
    }
    void favoritesCanBeReorderedWithMouse() {
        const auto a=history->createBoard("First","#112233"), b=history->createBoard("Second","#445566");
        QCoreApplication::processEvents();
        QTRY_VERIFY(named("boardTab_"+a)); QTest::qWait(30);
        auto* first=named("boardTab_"+a);
        auto* second=named("boardTab_"+b);
        QVERIFY(first); QVERIFY(second);
        // Cross the midpoint rather than rounding a fractional center back before it.
        const QPoint from=first->mapToScene(QPointF(first->width()/2,first->height()/2)).toPoint(), to=second->mapToScene(QPointF(second->width()/2+2,second->height()/2)).toPoint();
        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,from);
        QTest::mouseMove(window,to,30);
        QTRY_VERIFY(first->property("dragShift").toDouble()>0);
        QTRY_VERIFY(second->property("dragShift").toDouble()<0);
        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,to);
        QTRY_COMPARE(history->boards().first().toMap().value("id").toString(),b);
        QCOMPARE(history->boardId(),QString());
        history->setBoardId(a);
        QCoreApplication::processEvents();
        first=named("boardTab_"+a);
        const QPoint back=first->mapToScene(QPointF(first->width()/2,first->height()/2)).toPoint();
        const QPoint edge=named("clipboardTab")->mapToScene(QPointF(5,16)).toPoint();
        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,back);
        QTest::mouseMove(window,edge,30);
        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,edge);
        QTRY_COMPARE(history->boards().first().toMap().value("id").toString(),a);
        QCOMPARE(history->boardId(),a);
        window->hide(); window->show();
        QCOMPARE(history->boards().first().toMap().value("id").toString(),a);
        QCOMPARE(history->boardId(),a);
    }
    void externalDropGoesToHoveredBoard() {
        const auto board=history->createBoard("Drop target","#112233");
        QTRY_VERIFY(named("boardTab_"+board)); QTest::qWait(30);
        const QPoint pos=named("boardTab_"+board)->mapToScene(QPointF(60,16)).toPoint();
        QMimeData mime; mime.setText("external board drop");
        QDragEnterEvent enter(pos,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier); QCoreApplication::sendEvent(window,&enter);
        QDropEvent drop(pos,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier); QCoreApplication::sendEvent(window,&drop); QCoreApplication::processEvents();
        history->setBoardId(board); QCOMPARE(history->rowCount(),1); QCOMPARE(history->fullText(history->idAt(0)),QString("external board drop"));
    }
    void clipboardHistoryIconMatchesReferenceSize() {
        if(QGuiApplication::platformName()=="offscreen") QSKIP("Requires native rendering");
        QVERIFY(settings->setValue("theme","dark"));
        QTest::qWait(80);
        auto* icon=named("clipboardHistoryIcon"); QVERIFY(icon);
        const auto image=window->grabWindow(); const auto dpr=image.devicePixelRatio();
        const auto origin=icon->mapToScene({})*dpr;
        const auto crop=image.copy(QRect(qRound(origin.x()),qRound(origin.y()),qRound(icon->width()*dpr),qRound(icon->height()*dpr)));
        QRect ink;
        for(int y=0;y<crop.height();++y) for(int x=0;x<crop.width();++x)
            if(crop.pixelColor(x,y).alpha()>128) ink=ink.united(QRect(x,y,1,1));
        // The supplied 2x Paste reference has 28 x 26 visible icon pixels.
        QVERIFY2(qAbs(ink.width()/dpr-14)<=0.5 && qAbs(ink.height()/dpr-13)<=0.5,
                 qPrintable(QString("Visible icon: %1 x %2 logical pixels").arg(ink.width()/dpr).arg(ink.height()/dpr)));
    }
    void toolbarHoverProvidesFeedbackWithoutChangingSelection() {
        const auto board=history->createBoard("Project Data","#28cd41");
        QTRY_VERIFY(named("boardTab_"+board));
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            for(const auto& name:{QString("clipboardTab"),"boardTab_"+board,QString("addBoardButton"),QString("moreButton"),QString("searchField")}) {
                history->setBoardId(name=="clipboardTab" ? board : QString());
                auto* item=named(name); QVERIFY(item);
                auto* background=item->property("background").value<QQuickItem*>(); QVERIFY(background);
                const auto selected=history->boardId();
                QTest::mouseMove(window,QPoint(15,55)); QTest::qWait(120);
                const auto geometry=QRectF(item->mapToScene({}),item->size());
                const auto normal=background->property("color").value<QColor>();
                const auto before=window->grabWindow();
                const auto capture=[&](const QString& state) {
                    const auto path=qEnvironmentVariable("CLIPBOARD_TOOLBAR_HOVER_CAPTURE");
                    if(path.isEmpty()) return;
                    const auto image=window->grabWindow();
                    const auto dpr=image.devicePixelRatio();
                    QVERIFY(image.copy(0,0,image.width(),qRound(60*dpr)).save(path+"-"+theme+"-"+(name.startsWith("boardTab_")?"board":name)+"-"+state+".png"));
                };
                capture("normal");
                QTest::mouseMove(window,geometry.center().toPoint());
                QTest::qWait(120);
                const auto hover=background->property("color").value<QColor>();
                QVERIFY2(background->isVisible() && hover!=normal,qPrintable(theme+" "+name+" has no hover feedback"));
                if(QGuiApplication::platformName()!="offscreen") {
                    const auto after=window->grabWindow();
                    const auto dpr=after.devicePixelRatio();
                    const QRect pixels(qRound(geometry.x()*dpr),qRound(geometry.y()*dpr),qRound(geometry.width()*dpr),qRound(geometry.height()*dpr));
                    QVERIFY2(before.copy(pixels)!=after.copy(pixels),qPrintable(theme+" "+name+" hover does not change rendered pixels"));
                }
                QCOMPARE(history->boardId(),selected);
                QCOMPARE(QRectF(item->mapToScene({}),item->size()),geometry);
                capture("hover");
                QTest::mouseMove(window,QPoint(15,55)); QTest::qWait(120);
                QCOMPARE(background->property("color").value<QColor>(),normal);
            }
        }
    }
    void boardTabsSwitchContentAndKeepSelectionOnReopen() {
        auto* clipboard=named("clipboardTab"); QVERIFY(clipboard);
        QVERIFY(clipboard->property("checked").toBool());
        const auto record=history->idAt(0);
        const auto board=history->createBoard("AI","#5aa9f5");
        QVERIFY(history->moveToBoard(record,board));
        QTRY_VERIFY(named("boardTab_"+board));
        auto* tab=named("boardTab_"+board);
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,tab->mapToScene(QPointF(tab->width()/2,tab->height()/2)).toPoint());
        QCOMPARE(history->boardId(),board); QCOMPARE(history->rowCount(),1); QCOMPARE(history->idAt(0),record);
        QVERIFY(tab->property("checked").toBool()); QVERIFY(!clipboard->property("checked").toBool());
        window->hide(); history->refresh(); window->show(); QTest::qWait(30);
        QCOMPARE(history->boardId(),board); QVERIFY(tab->property("checked").toBool());
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,clipboard->mapToScene(QPointF(clipboard->width()/2,clipboard->height()/2)).toPoint());
        QVERIFY(history->boardId().isEmpty()); QCOMPARE(history->rowCount(),30);
        QVERIFY(clipboard->property("checked").toBool());
        if(auto target=qEnvironmentVariable("CLIPBOARD_TOOLBAR_CAPTURE"); !target.isEmpty()) {
            history->createBoard("Data","#4dca63"); history->createBoard("Scripts","#ff4975");
            window->setWidth(1261);
            for(const auto& theme:{QString("dark"),QString("light")}) {
                QVERIFY(settings->setValue("theme",theme)); QTest::qWait(50);
                QVERIFY(window->grabWindow().save(target+"-"+theme+".png"));
            }
        }
    }
    void newBoardNameFitsWhileSelected() {
        auto* add=named("addBoardButton"); QVERIFY(add);
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,add->mapToScene(QPointF(add->width()/2,add->height()/2)).toPoint());
        const auto id=history->boards().first().toMap().value("id").toString();
        auto* name=named("boardName_"+id); QVERIFY(name);
        QTRY_VERIFY(name->hasActiveFocus());
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme)); QTest::qWait(80);
            QCOMPARE(name->property("selectedText").toString(),QString("未命名"));
            QQmlExpression first(engine->rootContext(),name,"positionToRectangle(0)");
            QQmlExpression last(engine->rootContext(),name,"positionToRectangle(text.length)");
            const auto start=first.evaluate().toRectF(),end=last.evaluate().toRectF();
            if(auto path=qEnvironmentVariable("CLIPBOARD_BOARD_EDIT_CAPTURE");!path.isEmpty()) QVERIFY(window->grabWindow().save(path+"-"+theme+".png"));
            QVERIFY2(start.left()>=0,"The selected name is scrolled under the left clip edge");
            QVERIFY2(end.right()<=name->width(),"The full name and its caret must fit inside the editor");
            QVERIFY(start.top()>=0 && start.bottom()<=name->height());
        }
    }
    void boardEditingEndsLikePaste_data() {
        QTest::addColumn<QString>("action");
        for(const auto& action:{"enter","escape","blank","tab","search","hide","empty"})
            QTest::newRow(action)<<QString(action);
    }
    void boardEditingEndsLikePaste() {
        auto* add=named("addBoardButton"); QVERIFY(add);
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,add->mapToScene(QPointF(add->width()/2,add->height()/2)).toPoint());
        QCOMPARE(history->boards().size(),1);
        const auto board=history->boards().first().toMap();
        const auto id=board.value("id").toString();
        QTRY_VERIFY(named("boardName_"+id));
        auto* name=named("boardName_"+id); QTRY_VERIFY(name->hasActiveFocus());
        QFETCH(QString,action);
        name->setProperty("text",action=="empty" ? "" : "Renamed");
        if(action=="enter" || action=="empty") QTest::keyClick(window,Qt::Key_Return);
        else if(action=="escape") QTest::keyClick(window,Qt::Key_Escape);
        else if(action=="blank") QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,QPoint(15,20));
        else if(action=="tab") {
            auto* tab=named("boardTab_"+id);
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,tab->mapToScene(QPointF(8,tab->height()/2)).toPoint());
            QTest::qWait(30);
            auto* clipboard=named("clipboardTab");
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,clipboard->mapToScene(QPointF(10,clipboard->height()/2)).toPoint());
        } else if(action=="search") {
            auto* search=named("searchField");
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,search->mapToScene(QPointF(search->width()/2,search->height()/2)).toPoint());
        } else {window->hide(); window->show();}
        QTRY_VERIFY(!named("boardName_"+id) || !named("boardName_"+id)->isVisible());
        QVERIFY(window->isVisible());
        QCOMPARE(history->boards().first().toMap().value("name").toString(),action=="escape" || action=="empty" ? QString("未命名") : QString("Renamed"));
        QCOMPARE(history->boards().first().toMap().value("color"),board.value("color"));
        QVERIFY(history->boardId().isEmpty());
    }
    void doubleClickBoardEditsAndEscapeRestoresName() {
        const auto id=history->createBoard("AI","#5aa9f5");
        QTRY_VERIFY(named("boardTab_"+id));
        auto* tab=named("boardTab_"+id);
        QTest::mouseDClick(window,Qt::LeftButton,Qt::NoModifier,tab->mapToScene(QPointF(tab->width()/2,tab->height()/2)).toPoint());
        QTRY_VERIFY(named("boardName_"+id)->hasActiveFocus());
        named("boardName_"+id)->setProperty("text","Cancelled");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!named("boardName_"+id)->isVisible());
        QCOMPARE(history->boards().first().toMap().value("name").toString(),QString("AI"));
        QVERIFY(window->isVisible());
    }
    void boardTabsStayUsableWhenNamesOverflow() {
        for(int i=0;i<12;++i) history->createBoard(QString("Long collection %1").arg(i),"#5aa9f5");
        QTest::qWait(30);
        auto* add=named("addBoardButton"); auto* tabs=named("boardTabs"); QVERIFY(add); QVERIFY(tabs);
        QVERIFY(tabs->width()<window->width());
        const auto position=add->mapToScene(QPointF(add->width()/2,add->height()/2)).toPoint();
        QVERIFY(position.x()>0 && position.x()<window->width());
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,position);
        QCOMPARE(history->boards().size(),13);
    }
    void imageGroupCanStartInternalDrag() {
        Clip first; first.kind="image"; first.title="one"; first.created=1; first.parts={{{"image/png","image-one"}}};
        auto second=first; second.title="two"; second.created=2; second.parts={{{"image/png","image-two"}}};
        history->capture(first); history->capture(second); QTRY_COMPARE(history->pendingCaptures(),0);
        QStringList observed;
        connect(history.get(),&HistoryModel::draggingChanged,this,[&] {if(!history->draggedIds().isEmpty()) observed=history->draggedIds();});
        QStringList ids;
        for(int i=0;i<history->rowCount();i++) if(history->kindAt(i)=="image") ids.append(history->idAt(i));
        QCOMPARE(ids.size(),2); history->startDragItems(ids);
        QCOMPARE(observed,ids); QVERIFY(history->draggedIds().isEmpty());
    }
    void externalActivationDismissesOnlyIdlePanel() {
        QVERIFY(window->isVisible());
        QVERIFY(QMetaObject::invokeMethod(window,"handleApplicationState",Q_ARG(QVariant,int(Qt::ApplicationInactive))));
        QVERIFY(!window->isVisible());
        window->show(); window->setProperty("sharingActive",true);
        QVERIFY(QMetaObject::invokeMethod(window,"handleApplicationState",Q_ARG(QVariant,int(Qt::ApplicationInactive))));
        QVERIFY(window->isVisible());
    }
    void draggingCardBodyStartsNativeDrag() {
        QSignalSpy started(history.get(),&HistoryModel::draggingChanged);
        const auto from=body(0);
        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,from);
        QTest::mouseMove(window,from+QPoint(90,-30),30);
        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,from+QPoint(90,-30));
        QTRY_VERIFY(started.count()>=2);
    }
    void cardsShowFullContentWithoutAnExtraTitleRow() {
        const auto original=history->fullText(history->idAt(1));
        QVERIFY(history->renameItem(history->idAt(1),"Custom name stays metadata")); QTest::qWait(30);
        auto* item=tile(1);auto* heading=item->findChild<QQuickItem*>("clipHeading");
        QVERIFY(!heading || !heading->isVisible());
        auto* body=item->findChild<QQuickItem*>("clipBody");QVERIFY(body);
        QCOMPARE(body->property("text").toString(),original);
        QVERIFY(body->mapToItem(item,QPointF()).y()<60);
        auto* byline=item->findChild<QQuickItem*>("sourceByline");QVERIFY(byline);
        const auto unit=item->property("unit").toDouble();
        QCOMPARE(byline->x(),36*unit);QCOMPARE(byline->y(),20*unit);QCOMPARE(byline->height(),36*unit);
    }
    void verticalWheelBrowsesWithoutChangingSelection() {
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,body(1));
        auto selected=window->property("selectedId");
        wheel(body(1),QPoint(0,-120));
        QTRY_VERIFY(list->property("contentX").toDouble()>0);
        QCOMPARE(window->property("selectedId"),selected);
        wheel(QPoint(100,120),QPoint(0,120));
        QTRY_VERIFY(list->property("contentX").toDouble()<1);
    }
    void pixelWheelAndHorizontalWheelBothWork() {
        wheel(body(1),{},QPoint(0,-48));
        QTRY_VERIFY(list->property("contentX").toDouble()>0);
        auto x=list->property("contentX").toDouble();
        wheel(QPoint(100,120),QPoint(-120,0));
        QTRY_VERIFY(list->property("contentX").toDouble()>x);
    }
    void toolbarDoesNotScrollHistory() {
        wheel(QPoint(100,20),QPoint(0,-120));
        QCOMPARE(list->property("contentX").toDouble(),0.0);
    }
    void wheelClampsAtBothEnds() {
        wheel(body(0),QPoint(0,12000));
        QVERIFY(list->property("contentX").toDouble()>=0);
        wheel(body(0),QPoint(0,-120000));
        QTRY_VERIFY(list->property("contentX").toDouble()>0);
        QVERIFY(list->property("contentX").toDouble()<=list->property("contentWidth").toDouble()-list->width()+1);
    }
    void singleClickDoesNotActivateAndDoubleClickDoes() {
        auto* item=tile(1); QSignalSpy activate(item,SIGNAL(activated()));
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,body(1));
        QCOMPARE(window->property("selectedId").toString(),history->idAt(1)); QCOMPARE(activate.count(),0);
        QTest::qWait(QApplication::doubleClickInterval()+10);
        QTest::mouseDClick(window,Qt::LeftButton,Qt::NoModifier,body(1));
        QTRY_COMPARE(activate.count(),1);
    }
    void shortcutsRejectQuickPasteAndFixedActions() {
        QVERIFY(!settings->shortcutConflict("Ctrl+1","nextBoardShortcut").isEmpty());
        QVERIFY(!settings->shortcutConflict("Ctrl+Shift+V","shortcut").isEmpty());
    }
    void settingsGeneralIncludesDesignedControls() {
        QQmlComponent component(engine.get(),QUrl::fromLocalFile(QStringLiteral(CLIPBOARD_QML_DIR "/SettingsWindow.qml")));
        QScopedPointer<QObject> object(component.create()); QVERIFY(object);
        auto* view=qobject_cast<QQuickWindow*>(object.data()); view->show(); QTest::qWait(50);
        for(const auto* name:{"loginToggle","backgroundToggle","soundToggle","retentionSlider","sharingToggle","linkPreviewToggle","confidentialToggle","transientToggle","copyMcpPath"}) QVERIFY2(view->findChild<QQuickItem*>(name),name);
        QVERIFY(view->flags().testFlag(Qt::FramelessWindowHint));
        auto* group=view->findChild<QQuickItem*>("generalGroup"); QVERIFY(group);
        QCOMPARE(group->mapToScene(QPointF(0,0)),QPointF(228,52));
        QCOMPARE(group->width(),432.0); QCOMPARE(group->height(),144.0);
        auto* drag=view->findChild<QQuickItem*>("settingsTitleDrag");QVERIFY(drag);QVERIFY(drag->height()>=48);QVERIFY(drag->width()>=view->width()-80);
        QVERIFY(settings->setValues({{"launchAtLogin",true},{"backgroundCapture",true},{"soundEnabled",false}}));
        view->setProperty("dark",true); QTest::qWait(40);
        if(auto target=qEnvironmentVariable("CLIPBOARD_SETTINGS_CAPTURE"); !target.isEmpty()) {
            const auto scheme=QGuiApplication::styleHints()->colorScheme();
            QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark); QTest::qWait(100);
            QVERIFY(view->grabWindow().save(target));
            for(int page=1;page<4;++page) {view->setProperty("page",page); QTest::qWait(40);QVERIFY(view->grabWindow().save(target+QString("-page%1.png").arg(page)));}
            QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
            view->setProperty("dark",false);view->setProperty("page",0);QTest::qWait(100);QVERIFY(view->grabWindow().save(target+"-light.png"));
            QGuiApplication::styleHints()->setColorScheme(scheme);
        }
    }
    void qmlExcludedAppArrayIsAccepted() {
        QQmlExpression expression(engine->rootContext(),nullptr,"preferences.setExcludedApps(preferences.values.excludedApps.concat(['com.test.fixture']))");
        QVERIFY2(expression.evaluate().toBool(),qPrintable(settings->error()));
        QVERIFY(settings->values().value("excludedApps").toStringList().contains("com.test.fixture"));
        expression.setExpression("preferences.setExcludedApps(preferences.values.excludedApps.filter(app => app !== 'com.test.fixture'))");
        QVERIFY(expression.evaluate().toBool());QVERIFY(settings->values().value("excludedApps").toStringList().isEmpty());
    }
    void excludedAppsToolbarKeepsLayoutAndRemovesSelection() {
        QQmlComponent component(engine.get(),QUrl::fromLocalFile(QStringLiteral(CLIPBOARD_QML_DIR "/SettingsWindow.qml")));
        QScopedPointer<QObject> object(component.create());QVERIFY2(object,qPrintable(component.errorString()));
        auto* view=qobject_cast<QQuickWindow*>(object.data());view->setProperty("page",1);view->show();
        auto* empty=view->findChild<QQuickItem*>("excludedAppsEmpty");
        auto* toolbar=view->findChild<QQuickItem*>("excludedAppsToolbar");
        auto* remove=view->findChild<QQuickItem*>("removeExcludedApp");
        auto* section=view->findChild<QQuickItem*>("excludedAppsSection");
        QVERIFY(empty && toolbar && remove && section);
        const auto scheme=QGuiApplication::styleHints()->colorScheme();
        const auto restore=qScopeGuard([scheme] {QGuiApplication::styleHints()->setColorScheme(scheme);});
        for(bool dark:{true,false}) {
            QGuiApplication::styleHints()->setColorScheme(dark?Qt::ColorScheme::Dark:Qt::ColorScheme::Light);
            view->setProperty("dark",dark);QTest::qWait(80);
            QVERIFY(!remove->isEnabled());
            QCOMPARE(empty->mapToScene(QPointF()).x(),toolbar->mapToScene(QPointF()).x());
            QVERIFY(toolbar->y()>=empty->y()+empty->height()+1);
            if(QGuiApplication::platformName()!="offscreen") {
                auto* add=view->findChild<QQuickItem*>("addExcludedApp");
                const auto normal=view->grabWindow();
                add->setProperty("down",true);QTest::qWait(40);
                const auto image=view->grabWindow();const auto scale=image.devicePixelRatio();
                const auto buttonRect=add->mapRectToScene(QRectF(0,0,add->width(),add->height()));
                QRect bezel,ink;
                for(int y=qRound(buttonRect.top()*scale);y<qRound(buttonRect.bottom()*scale);++y)
                    for(int x=qRound(buttonRect.left()*scale);x<qRound(buttonRect.right()*scale);++x) {
                        const auto pixel=image.pixel(x,y);const QRect point(x,y,1,1);
                        if(qAbs(qGray(pixel)-qGray(normal.pixel(x,y)))>8) bezel=bezel.united(point);
                        if(dark ? qGray(pixel)>180 : qGray(pixel)<80) ink=ink.united(point);
                    }
                QVERIFY(!bezel.isEmpty());QVERIFY(!ink.isEmpty());
                const auto offset=(QRectF(ink).center()-QRectF(bezel).center())/scale;
                QVERIFY2(qAbs(offset.x())<=1 && qAbs(offset.y())<=1,
                    qPrintable(QString("Pressed icon/bezel offset: %1, %2").arg(offset.x()).arg(offset.y())));
                if(auto path=qEnvironmentVariable("CLIPBOARD_EXCLUDED_CAPTURE");!path.isEmpty()) {
                    const auto origin=section->mapToScene(QPointF());
                    QVERIFY(image.copy(QRect(origin.toPoint()*scale,QSize(section->width()*scale,section->height()*scale))).save(path+(dark?"-dark.png":"-light.png")));
                }
                add->setProperty("down",false);
            }
        }
        QVERIFY(settings->setExcludedApps({"com.test.fixture"}));
        view->setProperty("selectedExcludedApp","com.test.fixture");QTest::qWait(30);
        QVERIFY(remove->isEnabled());QVERIFY(!empty->isVisible());
        QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,remove->mapToScene(QPointF(14,14)).toPoint());
        QVERIFY(settings->values().value("excludedApps").toStringList().isEmpty());
        QVERIFY(!remove->isEnabled());QVERIFY(empty->isVisible());
    }
    void settingsNativeMenuPreservesSelectionBinding() {
        QQmlComponent component(engine.get(),QUrl::fromLocalFile(QStringLiteral(CLIPBOARD_QML_DIR "/SettingsWindow.qml")));
        QScopedPointer<QObject> object(component.create());QVERIFY2(object,qPrintable(component.errorString()));
        auto* menu=object->findChild<QObject*>("themeMenu");QVERIFY(menu);
        QQmlExpression select(qmlContext(menu),menu,"popup.itemAt(2).triggered()");
        select.evaluate();QVERIFY2(!select.hasError(),qPrintable(select.error().toString()));
        QCOMPARE(settings->values().value("theme").toString(),QString("dark"));
        QCOMPARE(menu->property("currentIndex").toInt(),2);
        QVERIFY(settings->setValue("theme","light"));
        QCOMPARE(menu->property("currentIndex").toInt(),1);
        QQmlExpression checked(qmlContext(menu),menu,"popup.itemAt(1).checked && !popup.itemAt(2).checked");
        QVERIFY(checked.evaluate().toBool());
    }
    void privacyPermissionCancellationDoesNotChangeSavedSettings() {
        // Drive Qt's real button roles without depending on OS event injection.
        const bool nativeDisabled=QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restoreNative=qScopeGuard([nativeDisabled] {QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,nativeDisabled);});
        QQmlComponent component(engine.get(),QUrl::fromLocalFile(QStringLiteral(CLIPBOARD_QML_DIR "/SettingsWindow.qml")));
        QScopedPointer<QObject> object(component.create());QVERIFY2(object,qPrintable(component.errorString()));
        auto* view=qobject_cast<QQuickWindow*>(object.data());view->setProperty("page",1);view->show();view->requestActivate();QTest::qWait(40);
        auto* toggle=view->findChild<QQuickItem*>("linkPreviewToggle");QVERIFY(toggle);
        QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,toggle->mapToScene(QPointF(15,13)).toPoint());
        QVERIFY(!settings->values().value("linkPreviews").toBool());
        auto* permission=view->findChild<QObject*>("privacyPermission");QVERIFY(permission);
        QTRY_VERIFY(permission->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(permission,"reject"));
        QTRY_VERIFY(!permission->property("visible").toBool());
        QVERIFY(!toggle->property("checked").toBool());
        QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,toggle->mapToScene(QPointF(15,13)).toPoint());
        QTRY_VERIFY(permission->property("visible").toBool());
        QTest::qWait(50);
        // Exercise the actual dialog button in the headless QML implementation.
        QQuickItem* confirm=nullptr;
        QList<QQuickItem*> pending;
        for(auto* candidate:QGuiApplication::allWindows())
            if(auto* quick=qobject_cast<QQuickWindow*>(candidate); quick && quick->isVisible()) pending.append(quick->contentItem());
        while(!pending.isEmpty()) {
            auto* item=pending.takeLast();pending.append(item->childItems());
            if(item->inherits("QQuickAbstractButton")) {
                QQmlExpression accepts(qmlContext(view),item,"DialogButtonBox.buttonRole === DialogButtonBox.AcceptRole");
                if(accepts.evaluate().toBool()) confirm=item;
            }
        }
        QVERIFY(confirm);
        QTest::mouseClick(confirm->window(),Qt::LeftButton,Qt::NoModifier,confirm->mapToScene(QPointF(confirm->width()/2,confirm->height()/2)).toPoint());
        QVERIFY2(settings->values().value("linkPreviews").toBool(),qPrintable(settings->error()));
        auto* transient=view->findChild<QQuickItem*>("transientToggle");QVERIFY(transient);
        const bool before=settings->values().value("ignoreTransient").toBool();
        QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,transient->mapToScene(QPointF(15,13)).toPoint());
        QCOMPARE(settings->values().value("ignoreTransient").toBool(),!before);
    }
    void settingsRecordsKeysAndCancels() {
        QQmlComponent component(engine.get(),QUrl::fromLocalFile(QStringLiteral(CLIPBOARD_QML_DIR "/SettingsWindow.qml")));
        QScopedPointer<QObject> settingsView(component.create());
        QVERIFY2(settingsView,qPrintable(component.errorString()));
        auto* view=qobject_cast<QQuickWindow*>(settingsView.data()); QVERIFY(view);
        QCOMPARE(view->width(),680); QCOMPARE(view->height(),600);
        view->setProperty("page",2); view->show(); view->requestActivate(); QTest::qWait(50);
        auto* recorder=view->findChild<QQuickItem*>("showShortcut"); QVERIFY(recorder);
        QVERIFY(recorder->mapToScene(QPointF(0,0)).x()>500);
        const auto old=history->fullText(history->idAt(0));
        QVERIFY(settings->setValue("shortcut","Alt+K"));
        QVERIFY(settings->setValue("nextBoardShortcut","Ctrl+Alt+V"));
        QVERIFY(QMetaObject::invokeMethod(view,"resetShortcuts"));
        QCOMPARE(settings->values().value("shortcut").toString(),QString("Ctrl+Alt+V"));
        QCOMPARE(settings->values().value("nextBoardShortcut").toString(),QString("Ctrl+Right"));
        QCOMPARE(history->fullText(history->idAt(0)),old);
        QSignalSpy captured(recorder,SIGNAL(submitted(QString)));
        QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,recorder->mapToScene(QPointF(20,14)).toPoint());
        QVERIFY(recorder->property("recording").toBool());
        QTest::keyClick(view,Qt::Key_K,Qt::ControlModifier|Qt::AltModifier);
        QTRY_COMPARE(captured.count(),1);
        QCOMPARE(captured.first().first().toString(),QString("Ctrl+Alt+K"));
        QMetaObject::invokeMethod(recorder,"beginRecording");
        QTest::keyClick(view,Qt::Key_Escape);
        QCOMPARE(captured.count(),1); QVERIFY(!recorder->property("recording").toBool());
    }
    void nativeMenuRenameAfterMenuAlreadyClosed() {
        window->setProperty("menuItemId",history->idAt(1));
        auto* action=window->findChild<QObject*>("renameAction"); QVERIFY(action);
        QVERIFY(QMetaObject::invokeMethod(action,"triggered"));
        QTRY_VERIFY(tile(1)->property("renaming").toBool());
        auto* field=tile(1)->findChild<QQuickItem*>("renameField");
        QVERIFY(field->hasActiveFocus());
    }
    void renameCommitAndCancelPreservePayload() {
        auto* item=tile(1); const auto id=history->idAt(1); const auto payload=history->fullText(id);
        QVERIFY(QMetaObject::invokeMethod(item,"beginRename"));
        auto* field=item->findChild<QQuickItem*>("renameField"); QVERIFY(field);
        field->setProperty("text","Renamed mouse fixture");
        QTest::keyClick(window,Qt::Key_Return);
        QTRY_COMPARE(item->property("title").toString(),QString("Renamed mouse fixture"));
        QCOMPARE(history->fullText(id),payload);
        QVERIFY(QMetaObject::invokeMethod(item,"beginRename")); field->setProperty("text","Cancelled edit");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!item->property("renaming").toBool());
        QCOMPARE(item->property("title").toString(),QString("Renamed mouse fixture"));
        QCOMPARE(history->fullText(id),payload);
    }
    void shiftClickSelectsContiguousRange() {
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,body(0));
        QTest::mouseClick(window,Qt::LeftButton,Qt::ShiftModifier,body(2));
        const auto selected=window->property("selection").value<QJSValue>().toVariant().toList();
        QCOMPARE(selected,QVariantList({history->idAt(0),history->idAt(1),history->idAt(2)}));
    }
    void ownDragDoesNotCreateDuplicate() {
        const int before=history->rowCount();
        QMimeData mime; mime.setText("self drag must not be imported"); mime.setData("application/x-aitools-clipboard-origin","local");
        QDragEnterEvent enter(QPoint(100,120),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
        QCoreApplication::sendEvent(window,&enter);
        QDropEvent drop(QPointF(100,120),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
        QCoreApplication::sendEvent(window,&drop); QCoreApplication::processEvents();
        QCOMPARE(history->rowCount(),before);
    }
    void doubleClickSelectedGroupKeepsWholeGroup() {
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,body(0));
        QTest::mouseClick(window,Qt::LeftButton,Qt::ControlModifier,body(2));
        QTest::qWait(QApplication::doubleClickInterval()+10);
        QTest::mouseDClick(window,Qt::LeftButton,Qt::NoModifier,body(2));
        QCOMPARE(window->property("selection").value<QJSValue>().toVariant().toList().size(),2);
    }
    void modifierClickCanDeselectLastItem() {
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,body(1));
        QTest::mouseClick(window,Qt::LeftButton,Qt::ControlModifier,body(1));
        QVERIFY(window->property("selectedId").toString().isEmpty());
    }
    void modifierClickPreservesSelectionForContextMenu() {
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,body(0));
        QTest::mouseClick(window,Qt::LeftButton,Qt::ControlModifier,body(2));
        QCOMPARE(window->property("selection").value<QJSValue>().toVariant().toList().size(),2);
        QVERIFY(QMetaObject::invokeMethod(window,"captureContext",Q_ARG(QVariant,2)));
        QCOMPARE(window->property("menuIds").value<QJSValue>().toVariant().toList().size(),2);
    }
};
int main(int argc,char** argv) {
 DesktopBridge::configureRendering();
#ifdef Q_OS_MACOS
QQuickStyle::setStyle("macOS");
#else
QQuickStyle::setStyle("Windows");
#endif
 QApplication app(argc,argv);
#ifdef Q_OS_MACOS
 app.setFont(QFont("Helvetica Neue"));
#else
 app.setFont(QFont("Segoe UI"));
#endif
 MouseTests tests; return QTest::qExec(&tests,argc,argv);}
#include "mouse_tests.moc"
