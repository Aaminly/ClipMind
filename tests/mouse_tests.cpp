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
#include <QWheelEvent>
#include <QMimeData>
#include <QQuickImageProvider>
#include "core/ClipboardFormats.h"
#include <QDragEnterEvent>
#include <QDropEvent>
#include "core/HistoryModel.h"
#include "core/AppSettings.h"
#include "platform/DesktopBridge.h"
class MouseTests : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    std::unique_ptr<HistoryModel> history;
    std::unique_ptr<AppSettings> settings;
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
    void init() {
        history=std::make_unique<HistoryModel>(":memory:",nullptr);
        for(int i=0;i<30;i++) QVERIFY(history->createText(QString("Mouse test record %1").arg(i)));
        settings=std::make_unique<AppSettings>(temp.filePath("settings.ini"));
        desktop=std::make_unique<DesktopBridge>();
        engine=std::make_unique<QQmlApplicationEngine>();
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
    void cleanup() {engine.reset();settings.reset();history.reset();desktop.reset();}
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
        for(const auto& theme:{QString("dark"),QString("light")}) {
            QVERIFY(settings->setValue("theme",theme));
            const auto surface=window->property("surface").value<QColor>();
            QVERIFY(surface.alphaF()>=0 && surface.alphaF()<0.2);
            QCOMPARE(window->height(),324);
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
                QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,outside);
                QVERIFY2(!search->hasActiveFocus(),qPrintable(theme+QString::number(target)));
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
        const QPoint from=first->mapToScene(QPointF(first->width()/2,first->height()/2)).toPoint(), to=second->mapToScene(QPointF(second->width()/2,second->height()/2)).toPoint();
        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,from);
        QTest::mouseMove(window,to,30);
        QVERIFY(first->property("dragShift").toDouble()>0);
        QVERIFY(second->property("dragShift").toDouble()<0);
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
    void privacyPermissionCancellationDoesNotChangeSavedSettings() {
        QQmlComponent component(engine.get(),QUrl::fromLocalFile(QStringLiteral(CLIPBOARD_QML_DIR "/SettingsWindow.qml")));
        QScopedPointer<QObject> object(component.create());QVERIFY2(object,qPrintable(component.errorString()));
        auto* view=qobject_cast<QQuickWindow*>(object.data());view->setProperty("page",1);view->show();view->requestActivate();QTest::qWait(40);
        auto* toggle=view->findChild<QQuickItem*>("linkPreviewToggle");QVERIFY(toggle);
        QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,toggle->mapToScene(QPointF(15,13)).toPoint());
        QVERIFY(!settings->values().value("linkPreviews").toBool());
        QTest::keyClick(view,Qt::Key_Escape);QVERIFY(!toggle->property("checked").toBool());
        QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,toggle->mapToScene(QPointF(15,13)).toPoint());
        auto* permission=view->findChild<QObject*>("privacyPermission");QVERIFY(permission);
        QVERIFY(QMetaObject::invokeMethod(permission,"accept"));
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
