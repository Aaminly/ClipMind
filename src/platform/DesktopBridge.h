#pragma once
#include "core/Clip.h"
#include <QObject>
#include <QTimer>
#include <QImage>
#include <QRectF>
#include <QVariantList>

class QWindow;

class DesktopBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(int keyboardModifiers READ keyboardModifiers NOTIFY keyboardModifiersChanged)
public:
    explicit DesktopBridge(QObject* parent = nullptr);
    ~DesktopBridge();
    static void configureRendering();
    void start();
    bool showPreview(const Clip& clip,QWindow* window,const QRectF& anchor,bool dark,const QVariantList& boards={});
    Q_INVOKABLE void closePreview();
    Q_INVOKABLE bool previewVisible() const;
    Q_INVOKABLE bool nativePreviewActive() const;
    bool editPreviewImage(const Clip& clip,bool dark);
    void finishPreviewEdit(const QString& error={});
    bool previewContains(const QPoint& position) const;
    static void applyMaterial(QWindow* window);
    static void hidePanel(QWindow* window);
    static void dismissOnOutsidePress(QWindow* window,const QPoint& position);
    Q_INVOKABLE bool supportsWindowSharing() const;
    static bool setWindowSharing(QWindow* window,bool allow);
    Q_INVOKABLE bool setShortcut(const QString& sequence,bool stack=false,bool validateOnly=false);
    Q_INVOKABLE bool launchAtLogin() const;
    Q_INVOKABLE bool setLaunchAtLogin(bool enabled);
    void playCaptureSound();
    void setContentFilters(bool confidential,bool transient) {ignoreConfidential=confidential; ignoreTransient=transient;}
    Q_INVOKABLE void copyText(const QString& text);
    Q_INVOKABLE void keepWindowOnScreen(QWindow* window);
    void setCaptureContext(bool active,bool background) { const bool wasAllowed=captureActive || backgroundCapture; captureActive=active; backgroundCapture=background; if(!wasAllowed && (active || background)) setPaused(paused); }
    Q_INVOKABLE QString chooseExcludedApp();
    Q_INVOKABLE QString applicationName(const QString& sourceId) const;
    Q_INVOKABLE bool setShortcuts(const QString& show,const QString& stack);
    Q_INVOKABLE void setShortcutRecording(bool value);
    Q_INVOKABLE void trackKeyboardModifiers(QWindow* window);
    int keyboardModifiers() const { return heldModifiers; }
    static QPair<QString,QString> recognize(const QImage& image);
    static QImage sourceIcon(const QString& sourceId);
    static QString fileSizeText(const Clip& clip);
    static QString itemSizeText(const Clip& clip);
    void setPaused(bool value);
    void requestShow();
    void togglePanel(QWindow* window);
    void requestNext();
    bool setStackEnabled(bool enabled);
    void setExcludedApps(const QStringList& apps) { excludedApps=apps; }
    virtual bool write(const Clip& clip, bool plain);
    virtual bool canPaste(bool showPermissionGuide=false);
    virtual bool activatePasteTarget();
    virtual bool sendPaste();
    bool share(const Clip& clip, QWindow* window,const QRectF& anchor);
#ifdef Q_OS_MACOS
    bool startNativeDrag(const Clip& clip,QWindow* window);
    void showAccessibilityGuide();
    void openAccessibilitySettings();
#endif
    Q_INVOKABLE QString lastError() const { return error; }
public slots:
    void clipboardChanged() { poll(); }
signals:
    void keyboardModifiersChanged();
    void previewRotateRequested(const QString& id,int turns);
    void previewClosed();
    void previewNavigate(int direction);
    void previewAction(const QString& id,const QString& action);
    void sharingFinished();
    void dragFinished();
    void captured(const Clip& clip);
    void activated();
    void shortcutTriggered();
    void pointerPressed(const QPoint& position);
    void nextRequested();
    void problem(const QString& message);
private:
#ifdef Q_OS_MACOS
    friend class MacInteractionTests;
    using PermissionAccessor=bool(*)();
    static PermissionAccessor accessibilityAccess;
    static PermissionAccessor postEventAccess;
    static bool (*accessibilitySettingsOpener)();
    static void resetPermissionAccessors();
    bool ensurePastePermission();
#endif
    static bool pasteTargetIsFrontmost(quintptr expected,quintptr frontmost) {return expected && expected==frontmost;}
    bool eventFilter(QObject* watched,QEvent* event) override;
    int heldModifiers=0;
    void poll();
    void destroyPreview();
    void* previewNative=nullptr;
    void* previewEditorNative=nullptr;
    QTimer timer;
    QString error;
    QStringList excludedApps;
    QString shortcut="Ctrl+Alt+V";
    QString stackShortcut="Ctrl+Alt+N";
    QString recordingShortcut,recordingStackShortcut;
    bool recording=false;
    bool ignoreConfidential=true,ignoreTransient=true;
    bool paused = false;
    bool captureActive=true,backgroundCapture=true;
    qint64 generation = -1;
    void* native = nullptr;
};
