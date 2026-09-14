#include "DesktopBridge.h"
#include <QGuiApplication>
#include <QClipboard>
#include <QWindow>
#include <QScreen>
void DesktopBridge::keepWindowOnScreen(QWindow* window) {
    if(!window || !window->screen()) return;
    const auto area=window->screen()->availableGeometry();
    if(!area.contains(window->frameGeometry())) window->setPosition(area.center()-QPoint(window->width()/2,window->height()/2));
}

void DesktopBridge::copyText(const QString& text) {QGuiApplication::clipboard()->setText(text); setPaused(paused);}

void DesktopBridge::setShortcutRecording(bool value) {
    if(value==recording) return;
    recording=value;
    if(value) {recordingShortcut=shortcut; recordingStackShortcut=stackShortcut; if(!setShortcut("",true)) emit problem(lastError()); if(!setShortcut("")) emit problem(lastError());}
    else { if(!setShortcut(recordingShortcut)) emit problem(lastError()); if(!setShortcut(recordingStackShortcut,true)) emit problem(lastError()); }
}

bool DesktopBridge::setShortcuts(const QString& show,const QString& stack) {
    const auto oldShow=shortcut,oldStack=stackShortcut;
    setShortcut(""); setShortcut("",true);
    if(setShortcut(show) && setShortcut(stack,true)) return true;
    const auto failure=lastError();
    setShortcut(""); setShortcut("",true);
    const bool restoredShow=setShortcut(oldShow),restoredStack=setShortcut(oldStack,true);
    error=failure;
    if(!restoredShow || !restoredStack) error+="；原快捷键恢复失败，请重新设置";
    return false;
}

void DesktopBridge::hidePanel(QWindow* window) {
    if(!window) return;
    if(window->metaObject()->indexOfMethod("dismissPanel()")>=0) QMetaObject::invokeMethod(window,"dismissPanel");
    else window->hide();
}

void DesktopBridge::togglePanel(QWindow* window) {
    if(window && window->isVisible() && !window->property("panelClosing").toBool()) hidePanel(window); else requestShow();
}

void DesktopBridge::dismissOnOutsidePress(QWindow* window,const QPoint& position) {
    if(!window || !window->isVisible() || window->frameGeometry().contains(position)) return;
    for(auto* candidate:QGuiApplication::allWindows()) {
        if(!candidate->isVisible() || !candidate->frameGeometry().contains(position)) continue;
        for(auto* parent=candidate->transientParent();parent;parent=parent->transientParent()) if(parent==window) return;
    }
    hidePanel(window);
}

#ifndef Q_OS_MACOS
bool DesktopBridge::showPreview(const Clip&,QWindow*,const QRectF&,bool,const QVariantList&) {return false;}
bool DesktopBridge::editPreviewImage(const Clip&,bool) {return false;}
void DesktopBridge::finishPreviewEdit(const QString&) {}
bool DesktopBridge::previewVisible() const {return false;}
bool DesktopBridge::nativePreviewActive() const {return false;}
bool DesktopBridge::previewContains(const QPoint&) const {return false;}
void DesktopBridge::closePreview() {}
void DesktopBridge::destroyPreview() {}
#endif
