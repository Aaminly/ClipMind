#include "DesktopBridge.h"
#include <QGuiApplication>
#include <QClipboard>
#include <QWindow>
#include <QScreen>
#include <QKeyEvent>
#include <QFileInfo>
#include <QLocale>
#include <QUrl>
#ifdef Q_OS_MACOS
QString fileDisplayUrl(const QByteArray& fileUrl);
#endif

QString DesktopBridge::fileSizeText(const Clip& clip) {
    if(clip.kind!="file") return {};
    qint64 total=0; bool found=false;
    for(const auto& part:clip.parts) {
        const auto data=part.value("text/uri-list",part.value("public.file-url"));
        for(const auto& line:data.split('\n')) {
            const auto value=line.trimmed(); if(value.isEmpty() || value.startsWith('#')) continue;
            auto url=QUrl::fromEncoded(value);
#ifdef Q_OS_MACOS
            if(value.startsWith("file:///.file/id=")) url=QUrl(fileDisplayUrl(value));
#endif
            if(!url.isLocalFile()) return {};
            const QFileInfo file(url.toLocalFile()); if(!file.isFile()) return {};
            total+=file.size(); found=true;
        }
    }
    return found?QLocale().formattedDataSize(total):QString();
}

QString DesktopBridge::itemSizeText(const Clip& clip) {
    if(clip.kind=="file") return fileSizeText(clip);
    const auto bytes=(clip.kind=="image" || clip.kind=="data")
        ? (clip.sizeBytes>0?clip.sizeBytes:encodeParts(clip.parts).size())
        : clip.text.toUtf8().size();
    return QLocale().formattedDataSize(bytes);
}

void DesktopBridge::configureRendering() {
#ifdef Q_OS_MACOS
    // Qt's transactional Metal layer can hold drawables across rapid panel moves/hides.
    // Use CAMetalLayer's normal presentation while retaining Metal and display sync.
    qputenv("QT_MTL_NO_TRANSACTION","1");
#endif
}

void DesktopBridge::trackKeyboardModifiers(QWindow* window) {
    if(window) window->installEventFilter(this);
}

bool DesktopBridge::eventFilter(QObject* watched,QEvent* event) {
    int next=heldModifiers;
    switch(event->type()) {
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
    case QEvent::ShortcutOverride: {
        const auto* key=static_cast<QKeyEvent*>(event);
        // A late number-key release can still carry the modifier's old flags.
        if(event->type()!=QEvent::KeyRelease) next=int(key->modifiers());
        int modifier=0;
        switch(key->key()) {
        case Qt::Key_Control: modifier=Qt::ControlModifier; break;
        case Qt::Key_Meta: modifier=Qt::MetaModifier; break;
        case Qt::Key_Alt: modifier=Qt::AltModifier; break;
        case Qt::Key_Shift: modifier=Qt::ShiftModifier; break;
        }
        if(event->type()==QEvent::KeyRelease) next&=~modifier; else next|=modifier;
        break;
    }
    case QEvent::Show:
    case QEvent::WindowActivate: next=int(QGuiApplication::queryKeyboardModifiers()); break;
    case QEvent::Hide:
    case QEvent::WindowDeactivate: next=0; break;
    default: break;
    }
    if(next!=heldModifiers) {heldModifiers=next; emit keyboardModifiersChanged();}
    return QObject::eventFilter(watched,event);
}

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
    if(!window || !window->isVisible()) {requestShow();return;}
    if(!window->property("panelClosing").toBool()) {hidePanel(window);return;}
    // Reverse the existing panel without reloading history or rebuilding its native material.
    QMetaObject::invokeMethod(window,"presentPanel",Q_ARG(QVariant,window->property("panelRestY")));
    window->raise();
    if(!window->isActive()) window->requestActivate();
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
