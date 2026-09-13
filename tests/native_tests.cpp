#include <QtTest>
#include <QPainter>
#include <QWindow>
#include <QScreen>
#include <QtConcurrent>
#include "platform/DesktopBridge.h"
class NativeTests:public QObject {
    Q_OBJECT
private slots:
    void outsidePressDismissesVisiblePanelWithoutFocus() {
        QWindow panel;panel.setFlags(Qt::Tool|Qt::WindowDoesNotAcceptFocus);panel.setGeometry(100,100,400,280);panel.show();
        QVERIFY(!panel.isActive());
        DesktopBridge::dismissOnOutsidePress(&panel,QPoint(150,150));QVERIFY(panel.isVisible());
        QWindow popup;popup.setTransientParent(&panel);popup.setFlags(Qt::Popup);popup.setGeometry(500,100,100,100);popup.show();
        DesktopBridge::dismissOnOutsidePress(&panel,QPoint(550,150));QVERIFY(panel.isVisible());
        DesktopBridge::dismissOnOutsidePress(&panel,QPoint(800,600));QVERIFY(!panel.isVisible());
        DesktopBridge::dismissOnOutsidePress(&panel,QPoint(800,600));QVERIFY(!panel.isVisible());
    }

    void shortcutTogglesPanelWithoutChangingExplicitShow() {
        DesktopBridge bridge; QWindow panel;
        connect(&bridge,&DesktopBridge::activated,&panel,&QWindow::show);
        QSignalSpy shown(&bridge,&DesktopBridge::activated);
        bridge.togglePanel(&panel); QVERIFY(panel.isVisible()); QCOMPARE(shown.count(),1);
        bridge.togglePanel(&panel); QVERIFY(!panel.isVisible()); QCOMPARE(shown.count(),1);
        bridge.togglePanel(&panel); QVERIFY(panel.isVisible()); QCOMPARE(shown.count(),2);
        bridge.requestShow(); QVERIFY(panel.isVisible());
    }

    void settingsWindowIsMovedInsideScreenWithoutResizing() {
        DesktopBridge bridge;QWindow window;window.resize(400,300);window.setPosition(10000,10000);
        bridge.keepWindowOnScreen(&window);
        QVERIFY(window.screen()->availableGeometry().contains(window.geometry()));
        QCOMPARE(window.size(),QSize(400,300));
        const auto position=window.position();bridge.keepWindowOnScreen(&window);QCOMPARE(window.position(),position);
    }
    void sourceIconsHaveBoundedRasterSize() {
#ifdef Q_OS_MACOS
        const auto file=DesktopBridge::sourceIcon("filetype:png");
        QVERIFY(!file.isNull());QVERIFY(file.width()<=256 && file.height()<=256);
        const auto app=DesktopBridge::sourceIcon("com.apple.finder");
        QVERIFY(!app.isNull());QCOMPARE(app.size(),QSize(80,80));
        QVERIFY(DesktopBridge::sourceIcon("tools.ai.nonexistent-test-app").isNull());
#endif
    }
    void ocrReadsGeneratedImage() {
        QImage image(1100,220,QImage::Format_RGB32); image.fill(Qt::white);
        QPainter painter(&image); painter.setPen(Qt::black); painter.setFont(QFont("Arial",64)); painter.drawText(image.rect(),Qt::AlignCenter,"CLIPBOARD 2026"); painter.end();
        // Match production: WinRT OCR runs in an MTA worker, not the GUI thread's COM apartment.
        auto future=QtConcurrent::run([image] {return DesktopBridge::recognize(image);});
        const auto result=future.result();
        QVERIFY2(result.second.isEmpty(),qPrintable(result.second));
        QVERIFY2(result.first.contains("CLIPBOARD") && result.first.contains("2026"),qPrintable(result.first));
    }
    void rejectsMenuShortcut() {
        DesktopBridge bridge;
        QVERIFY(!bridge.setShortcut("Ctrl+C"));
        QVERIFY(bridge.lastError().contains("复制"));
    }
    void rejectsEmptyImage() { QVERIFY(!DesktopBridge::recognize({}).second.isEmpty()); }
};
QTEST_MAIN(NativeTests)
#include "native_tests.moc"
