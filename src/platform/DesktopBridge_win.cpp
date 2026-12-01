#include "DesktopBridge.h"
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QCoreApplication>
#include "core/AppSettings.h"
#include "core/ClipboardFormats.h"
#include <QApplication>
#include <QClipboard>
#include <QMimeData>
#include <QDateTime>
#include <QBuffer>
#include <QImage>
#include <QFileInfo>
#include <QSettings>
#include <QCoreApplication>
#include <QDir>
#include <QKeySequence>
#include <QFileIconProvider>
#include <QHash>
#include <utility>
#include <windows.h>
#include <shobjidl.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

static QHash<QString,QString> capturedApplicationPaths;
struct WinState { HWND window=nullptr, target=nullptr, pasteTarget=nullptr; DesktopBridge* bridge=nullptr; int hotkeyId=1; int stackHotkeyId=3; bool stackEnabled=false; bool shareApartment=false; winrt::Windows::ApplicationModel::DataTransfer::DataTransferManager shareManager{nullptr}; winrt::event_token shareToken{}; };
static LRESULT CALLBACK windowProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    auto* s=reinterpret_cast<WinState*>(GetWindowLongPtr(hwnd,GWLP_USERDATA));
    if(msg==WM_NCCREATE) { s=static_cast<WinState*>(reinterpret_cast<CREATESTRUCT*>(l)->lpCreateParams); SetWindowLongPtr(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(s)); }
    if(s && msg==WM_HOTKEY) { if(w==3 || w==4) s->bridge->requestNext(); else s->bridge->shortcutTriggered(); return 0; }
    if(s && msg==WM_CLIPBOARDUPDATE) { QMetaObject::invokeMethod(s->bridge,"clipboardChanged",Qt::QueuedConnection); return 0; }
    return DefWindowProc(hwnd,msg,w,l);
}
DesktopBridge::DesktopBridge(QObject* parent): QObject(parent), native(new WinState) {
    connect(QApplication::clipboard(),&QClipboard::dataChanged,this,&DesktopBridge::poll);
}
DesktopBridge::~DesktopBridge() {
    auto* s=static_cast<WinState*>(native); UnregisterHotKey(s->window,s->hotkeyId);
    UnregisterHotKey(s->window,s->stackHotkeyId);
    RemoveClipboardFormatListener(s->window); DestroyWindow(s->window);
    if(s->shareManager) s->shareManager.DataRequested(s->shareToken);
    s->shareManager=nullptr; if(s->shareApartment) winrt::uninit_apartment(); delete s;
}
void DesktopBridge::start() {
    // Refresh an existing login entry after the executable is renamed in place.
    if(launchAtLogin() && !setLaunchAtLogin(true)) emit problem(error);
    auto* s=static_cast<WinState*>(native); s->bridge=this;
    WNDCLASSW wc={}; wc.lpfnWndProc=windowProc; wc.hInstance=GetModuleHandle(nullptr); wc.lpszClassName=L"AIClipboardListener";
    RegisterClassW(&wc);
    s->window=CreateWindowExW(0,wc.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,wc.hInstance,s);
    generation=GetClipboardSequenceNumber();
    if(!s->window || !AddClipboardFormatListener(s->window)) emit problem("剪贴板监听注册失败");
    if(!setShortcut(shortcut)) emit problem(error);
}
void DesktopBridge::setPaused(bool value) { paused=value; generation=GetClipboardSequenceNumber(); }
void DesktopBridge::requestShow() {
    auto* s=static_cast<WinState*>(native); HWND target=GetForegroundWindow(); DWORD pid=0;
    GetWindowThreadProcessId(target,&pid); if(pid!=GetCurrentProcessId()) s->target=target;
    emit activated();
}
void DesktopBridge::poll() {
    auto current=GetClipboardSequenceNumber(); if(current==generation) return; generation=current;
    if(paused || (!backgroundCapture && !captureActive)) return;
    auto* mime=QApplication::clipboard()->mimeData(); if(!mime) return;
    DWORD pid=0; GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    QString source; HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(process) { wchar_t path[32768]; DWORD length=32768; if(QueryFullProcessImageNameW(process,0,path,&length)) {
        const auto localPath=QString::fromWCharArray(path,length); source=QFileInfo(localPath).fileName();
        if(localPath.size()>3 && localPath[1]==':' && GetDriveTypeW(reinterpret_cast<LPCWSTR>(localPath.left(3).utf16()))==DRIVE_FIXED) capturedApplicationPaths.insert(source.toLower(),localPath);
    } CloseHandle(process); }
    if(!captureAllowed(mime->formats(),source,excludedApps,ignoreConfidential,ignoreTransient)) return;
    Clip c; c.created=QDateTime::currentMSecsSinceEpoch(); c.source=source; c.sourceId=source; c.text=mime->text(); c.kind=classifyText(c.text);
    ClipPart part; qint64 size=0;
    for(const auto& format:mime->formats()) { auto bytes=mime->data(format); size+=bytes.size(); if(size>64*1024*1024) { emit problem("单条剪贴板超过 64 MiB，未保存"); return; } if(!bytes.isEmpty()) part[format]=bytes; }
    if(mime->hasImage()) { QImage img=qvariant_cast<QImage>(mime->imageData()); QByteArray png; QBuffer buffer(&png); buffer.open(QIODevice::WriteOnly); img.save(&buffer,"PNG"); size+=png.size(); if(size>64*1024*1024) { emit problem("图片超过 64 MiB，未保存"); return; } part["image/png"]=png; c.kind="image"; }
    if(mime->hasUrls()) c.kind="file";
    if(GetClipboardSequenceNumber()!=current) return;
    c.title=c.text.simplified().left(100); if(c.title.isEmpty()) c.title=c.kind=="image"?"图片":"文件 / 数据";
    if(!part.isEmpty()) { c.parts={part}; emit captured(c); }
}
bool DesktopBridge::write(const Clip& c,bool plain) {
    error.clear(); if(c.parts.isEmpty() || (plain && c.text.isEmpty())) { error="该记录没有可复制的内容或纯文本"; return false; }
    auto* mime=plain ? new QMimeData : portableMime(c).release();
    if(!mime) {error="此格式组合无法完整写入 Windows 剪贴板，请分别复制"; return false;}
    if(plain) mime->setText(c.text);
    bool wasPaused=paused; paused=true; QApplication::clipboard()->setMimeData(mime); generation=GetClipboardSequenceNumber(); paused=wasPaused;
    if(!QApplication::clipboard()->ownsClipboard()) { error="系统剪贴板被占用，写入失败"; return false; } return true;
}
bool DesktopBridge::canPaste(bool) {
    error.clear(); auto* s=static_cast<WinState*>(native);
    if(!IsWindow(s->target)) { error="目标窗口已关闭，请从目标应用用快捷键呼出"; return false; } return true;
}
bool DesktopBridge::activatePasteTarget() {
    if(!canPaste()) return false; auto* s=static_cast<WinState*>(native); s->pasteTarget=s->target;
    if(!SetForegroundWindow(s->pasteTarget)) {s->pasteTarget=nullptr;error="系统拒绝切换目标窗口";return false;} return true;
}
bool DesktopBridge::sendPaste() {
    auto* s=static_cast<WinState*>(native); HWND target=std::exchange(s->pasteTarget,nullptr);
    if(!IsWindow(target)) {error="目标窗口已关闭，未发送粘贴";return false;}
    if(!pasteTargetIsFrontmost(reinterpret_cast<quintptr>(target),reinterpret_cast<quintptr>(GetForegroundWindow()))) {error="目标窗口未处于前台，未发送粘贴";return false;}
    INPUT inputs[4]={}; WORD keys[]={VK_CONTROL,'V','V',VK_CONTROL};
    for(int i=0;i<4;i++) { inputs[i].type=INPUT_KEYBOARD; inputs[i].ki.wVk=keys[i]; inputs[i].ki.dwFlags=i>=2?KEYEVENTF_KEYUP:0; }
    if(SendInput(4,inputs,sizeof(INPUT))!=4) { error="粘贴事件未完整发送，可能受目标应用权限限制"; return false; } return true;
}

QImage DesktopBridge::sourceIcon(const QString& sourceId) {
    if(sourceId.startsWith("filetype:")) return QFileIconProvider().icon(QFileIconProvider::File).pixmap(128,128).toImage();
    // Only paths resolved from captured local processes are trusted; archive metadata never becomes a filesystem path.
    const auto path=capturedApplicationPaths.value(sourceId.toLower());
    if(path.isEmpty()) return {};
    return QFileIconProvider().icon(QFileInfo(path)).pixmap(80,80).toImage();
}

bool DesktopBridge::setShortcut(const QString& sequence,bool stack,bool validateOnly) {
    if(auto message=AppSettings::validateShortcut(sequence); !message.isEmpty()) {error=message; return false;}
    error.clear(); auto* s=static_cast<WinState*>(native); QKeySequence parsed(sequence,QKeySequence::PortableText);
    auto& currentId=stack ? s->stackHotkeyId : s->hotkeyId;
    auto& configured=stack ? stackShortcut : shortcut;
    if(sequence.isEmpty() && validateOnly) return true;
    if(sequence.isEmpty()) {UnregisterHotKey(s->window,currentId); configured.clear(); return true;}
    auto key=parsed[0].key(); auto modifiers=parsed[0].keyboardModifiers();
    const QMap<int,int> special={{Qt::Key_Left,VK_LEFT},{Qt::Key_Right,VK_RIGHT},{Qt::Key_Up,VK_UP},{Qt::Key_Down,VK_DOWN},{Qt::Key_Space,VK_SPACE},{Qt::Key_Tab,VK_TAB},{Qt::Key_Return,VK_RETURN},{Qt::Key_Backspace,VK_BACK},{Qt::Key_Delete,VK_DELETE},{Qt::Key_Home,VK_HOME},{Qt::Key_End,VK_END},{Qt::Key_PageUp,VK_PRIOR},{Qt::Key_PageDown,VK_NEXT}};
    int code=key>=Qt::Key_F1 && key<=Qt::Key_F24 ? VK_F1+key-Qt::Key_F1 : special.value(key,0);
    if(!code && ((key>=Qt::Key_A && key<=Qt::Key_Z)||(key>=Qt::Key_0 && key<=Qt::Key_9))) code=key;
    if(!code) {auto mapped=VkKeyScanW(wchar_t(key)); if(mapped!=-1) code=LOBYTE(mapped);}
    if(!code) {error="当前键盘布局无法映射此快捷键"; return false;}
    if((modifiers & Qt::MetaModifier) || key==Qt::Key_F12 || (modifiers==Qt::AltModifier && (key==Qt::Key_Tab || key==Qt::Key_F4 || key==Qt::Key_Space))) {error="该快捷键由 Windows 系统保留，原快捷键保持不变"; return false;}
    UINT flags=MOD_NOREPEAT;
    if(modifiers & Qt::ControlModifier) flags|=MOD_CONTROL;
    if(modifiers & Qt::AltModifier) flags|=MOD_ALT;
    if(modifiers & Qt::ShiftModifier) flags|=MOD_SHIFT;
    if(modifiers & Qt::MetaModifier) flags|=MOD_WIN;
    int replacement=stack ? (currentId==3 ? 4 : 3) : (currentId==1 ? 2 : 1);
    if(!RegisterHotKey(s->window,replacement,flags,code)) {error="快捷键被占用，原快捷键保留"; return false;}
    if(validateOnly) {UnregisterHotKey(s->window,replacement); return true;}
    UnregisterHotKey(s->window,currentId); currentId=replacement; configured=sequence; return true;
}

QPair<QString,QString> DesktopBridge::recognize(const QImage& image) {
    if(image.isNull()) return {{},"图片不可用"};
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Apartment {~Apartment(){winrt::uninit_apartment();}} apartment;
        using namespace winrt::Windows::Graphics::Imaging;
        using namespace winrt::Windows::Media::Ocr;
        using namespace winrt::Windows::Storage::Streams;
        auto engine=OcrEngine::TryCreateFromUserProfileLanguages();
        if(!engine) return {{},"Windows 未安装可用的 OCR 语言包"};
        int limit=OcrEngine::MaxImageDimension();
        auto scaled=image.width()>limit || image.height()>limit ? image.scaled(limit,limit,Qt::KeepAspectRatio,Qt::SmoothTransformation) : image;
        auto rgba=scaled.convertToFormat(QImage::Format_ARGB32);
        DataWriter writer;
        writer.WriteBytes(winrt::array_view<const uint8_t>(rgba.constBits(),rgba.constBits()+rgba.sizeInBytes()));
        auto bitmap=SoftwareBitmap::CreateCopyFromBuffer(writer.DetachBuffer(),BitmapPixelFormat::Bgra8,rgba.width(),rgba.height(),BitmapAlphaMode::Ignore);
        auto text=engine.RecognizeAsync(bitmap).get().Text();
        return {QString::fromWCharArray(text.c_str()),{}};
    } catch(const winrt::hresult_error& error) {return {{},QString::fromWCharArray(error.message().c_str())};}
}

void DesktopBridge::requestNext() {
    auto* s=static_cast<WinState*>(native); auto target=GetForegroundWindow(); DWORD pid=0; GetWindowThreadProcessId(target,&pid);
    if(pid!=GetCurrentProcessId()) s->target=target; emit nextRequested();
}
bool DesktopBridge::setStackEnabled(bool enabled) {
    if(enabled) return setShortcut(stackShortcut,true);
    auto saved=stackShortcut; auto result=setShortcut("",true); stackShortcut=saved; return result;
}

#include <QWindow>
#include <dwmapi.h>
void DesktopBridge::applyMaterial(QWindow* window) {
    const int backdrop=3; // DWMSBT_TRANSIENTWINDOW, Windows 11 acrylic.
    DwmSetWindowAttribute(reinterpret_cast<HWND>(window->winId()),38,&backdrop,sizeof(backdrop));
}

static winrt::fire_and_forget fillShare(winrt::Windows::ApplicationModel::DataTransfer::DataRequestedEventArgs args,Clip clip) {
    using namespace winrt::Windows::ApplicationModel::DataTransfer;
    using namespace winrt::Windows::Storage;
    using namespace winrt::Windows::Storage::Streams;
    auto request=args.Request(); auto deferral=request.GetDeferral();
    try {
        auto mime=portableMime(clip);
        if(!mime) throw winrt::hresult_error(E_INVALIDARG,L"此格式组合无法完整分享，请分别选择");
        auto data=request.Data(); data.Properties().Title(L"ClipMind");
        bool supported=false;
        if(mime->hasText()) {data.SetText(winrt::hstring(mime->text().toStdWString())); supported=true;}
        if(mime->hasHtml()) {data.SetHtmlFormat(HtmlFormatHelper::CreateHtmlFormat(winrt::hstring(mime->html().toStdWString()))); supported=true;}
        if(mime->hasFormat("text/rtf")) {data.SetRtf(winrt::hstring(QString::fromUtf8(mime->data("text/rtf")).toStdWString())); supported=true;}
        if(mime->hasUrls()) {
            auto files=winrt::single_threaded_vector<IStorageItem>();
            for(const auto& url:mime->urls()) {
                if(!url.isLocalFile()) throw winrt::hresult_error(E_INVALIDARG,L"分享的文件地址无效");
                const auto path=winrt::hstring(QDir::toNativeSeparators(url.toLocalFile()).toStdWString());
                if(QFileInfo(url.toLocalFile()).isDir()) files.Append(co_await StorageFolder::GetFolderFromPathAsync(path));
                else files.Append(co_await StorageFile::GetFileFromPathAsync(path));
            }
            data.SetStorageItems(files); supported=true;
        }
        if(mime->hasImage()) {
            const auto image=qvariant_cast<QImage>(mime->imageData()); QByteArray png; QBuffer buffer(&png); buffer.open(QIODevice::WriteOnly);
            if(!image.save(&buffer,"PNG")) throw winrt::hresult_error(E_FAIL,L"图片无法读取");
            InMemoryRandomAccessStream stream; DataWriter writer(stream);
            writer.WriteBytes(winrt::array_view<const uint8_t>(reinterpret_cast<const uint8_t*>(png.constData()),reinterpret_cast<const uint8_t*>(png.constData())+png.size()));
            co_await writer.StoreAsync(); writer.DetachStream(); stream.Seek(0);
            data.SetBitmap(RandomAccessStreamReference::CreateFromStream(stream)); supported=true;
        }
        if(!supported) request.FailWithDisplayText(L"所选格式无法分享");
    } catch(const winrt::hresult_error& e) {request.FailWithDisplayText(e.message());}
    deferral.Complete();
}
bool DesktopBridge::share(const Clip& clip,QWindow* window,const QRectF&) {
    error.clear(); if(!window || clip.parts.isEmpty()) {error="请选择可分享的内容"; return false;}
    try {
        using namespace winrt::Windows::ApplicationModel::DataTransfer;
        auto* state=static_cast<WinState*>(native);
        if(!state->shareApartment) {winrt::init_apartment(winrt::apartment_type::single_threaded); state->shareApartment=true;}
        auto interop=winrt::get_activation_factory<DataTransferManager,IDataTransferManagerInterop>();
        if(state->shareManager) state->shareManager.DataRequested(state->shareToken);
        state->shareManager=nullptr;
        const HWND owner=reinterpret_cast<HWND>(window->winId());
        winrt::check_hresult(interop->GetForWindow(owner,winrt::guid_of<DataTransferManager>(),winrt::put_abi(state->shareManager)));
        state->shareToken=state->shareManager.DataRequested([clip](const auto&,const DataRequestedEventArgs& args){fillShare(args,clip);});
        winrt::check_hresult(interop->ShowShareUIForWindow(owner)); return true;
    } catch(const winrt::hresult_error& e) {error=QString::fromWCharArray(e.message().c_str()); return false;}
}

QString DesktopBridge::chooseExcludedApp() {
    auto path=QFileDialog::getOpenFileName(nullptr,"选择不记录的应用",{},"应用程序 (*.exe)");
    return path.isEmpty() ? QString() : QFileInfo(path).fileName().toLower();
}
QString DesktopBridge::applicationName(const QString& sourceId) const {return QFileInfo(sourceId).fileName();}

bool DesktopBridge::launchAtLogin() const {
    QSettings run("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run",QSettings::NativeFormat);
    const auto current=QString("\"%1\"").arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath()));
    const auto legacy=QString("\"%1\"").arg(QDir::toNativeSeparators(QCoreApplication::applicationDirPath()+"/AIClipboard.exe"));
    return run.value("ClipMind").toString()==current || run.value("AIClipboard").toString()==current || run.value("AIClipboard").toString()==legacy;
}
bool DesktopBridge::setLaunchAtLogin(bool enabled) {
    QSettings run("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run",QSettings::NativeFormat);
    const auto current=QString("\"%1\"").arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath()));
    const auto legacy=QString("\"%1\"").arg(QDir::toNativeSeparators(QCoreApplication::applicationDirPath()+"/AIClipboard.exe"));
    if(enabled) run.setValue("ClipMind",current); else run.remove("ClipMind");
    // Migrate only this installation's old entry, never another installation.
    if(run.value("AIClipboard").toString()==current || run.value("AIClipboard").toString()==legacy) run.remove("AIClipboard");
    run.sync(); error=run.status()==QSettings::NoError ? QString() : QStringLiteral("无法保存登录启动设置"); return error.isEmpty();
}
void DesktopBridge::playCaptureSound() {MessageBeep(MB_OK);}

bool DesktopBridge::supportsWindowSharing() const {return true;}
bool DesktopBridge::setWindowSharing(QWindow* window,bool allow) {
    return window && SetWindowDisplayAffinity(reinterpret_cast<HWND>(window->winId()),allow ? WDA_NONE : WDA_EXCLUDEFROMCAPTURE);
}
