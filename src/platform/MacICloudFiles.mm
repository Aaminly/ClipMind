#import <AppKit/AppKit.h>
#import <Security/Security.h>
#include "MacICloudFiles.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QPointer>
#include <QUuid>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include <dirent.h>

@interface ClipMindSyncPresenter : NSObject <NSFilePresenter> {
@public QPointer<MacICloudFiles> owner;
}
@property(nonatomic,copy) NSURL* presentedItemURL;
@property(nonatomic,strong) id identityObserver;
@property(nonatomic,strong) id wakeObserver;
@end
@implementation ClipMindSyncPresenter
- (NSOperationQueue*)presentedItemOperationQueue{return NSOperationQueue.mainQueue;}
- (void)presentedItemDidChange{if(owner)emit owner->filesChanged();}
- (void)presentedSubitemDidChangeAtURL:(NSURL*)url{if([url.path containsString:@"/ClipMind/"])[self presentedItemDidChange];}
- (void)presentedSubitemDidAppearAtURL:(NSURL*)url{[self presentedSubitemDidChangeAtURL:url];}
- (void)accommodatePresentedSubitemDeletionAtURL:(NSURL*)url completionHandler:(void (^)(NSError*))completion{[self presentedSubitemDidChangeAtURL:url];completion(nil);}
@end
namespace {
NSURL* native(const QUrl& url){return [NSURL fileURLWithPath:url.toLocalFile().toNSString()];}
QString failure(NSError* e){return e?QString::fromNSString(e.localizedDescription):QString::fromLocal8Bit(strerror(errno));}
// Traverse beneath an already-selected root using descriptors; remote symlinks cannot escape it.
int parentFd(const QString& root,const QUrl& url,bool create,QByteArray& leaf,QString* error){
    if(error)error->clear();
    const auto path=QDir::cleanPath(url.toLocalFile());
    const auto canonical=QFileInfo(root).canonicalFilePath();
    const auto base=path.startsWith(root+"/")?root:canonical;
    if(root.isEmpty() || base.isEmpty() || !url.isLocalFile() || !url.host().isEmpty() || !path.startsWith(base+"/")){if(error)*error="同步路径不在授权目录内";return -1;}
    auto parts=path.mid(base.size()+1).split('/');leaf=parts.takeLast().toUtf8();
    if(leaf.isEmpty() || leaf=="." || leaf==".." || leaf.contains('\0')){if(error)*error="同步文件名无效";return -1;}
    int fd=open(QFile::encodeName(root).constData(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    for(const auto& part:parts){
        if(fd<0)break;auto name=part.toUtf8();
        if(create && mkdirat(fd,name.constData(),0700)<0 && errno!=EEXIST){close(fd);fd=-1;break;}
        const int next=openat(fd,name.constData(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);close(fd);fd=next;
    }
    if(fd<0 && error)*error=failure(nil);return fd;
}
bool ordinaryFile(int fd,const QByteArray& name,bool absentAllowed){
    struct stat st{};if(fstatat(fd,name.constData(),&st,AT_SYMLINK_NOFOLLOW)<0)return absentAllowed && errno==ENOENT;
    if(!S_ISREG(st.st_mode)){errno=EINVAL;return false;}return true;
}
}
MacICloudFiles::MacICloudFiles(QObject* parent):QObject(parent){}
MacICloudFiles::~MacICloudFiles(){stopWatching();if(accessURL){[(__bridge NSURL*)accessURL stopAccessingSecurityScopedResource];CFRelease(accessURL);accessURL=nullptr;}if(versions){CFRelease(versions);versions=nullptr;}}
ICloudAvailability MacICloudFiles::probe()const{
    @autoreleasepool {
        ICloudAvailability result;auto* fm=NSFileManager.defaultManager;id token=fm.ubiquityIdentityToken;
        if(!token){result.error="请先在系统设置登录 Apple 账户并开启 iCloud 云盘";return result;}
        NSError* error=nil;NSData* data=[NSKeyedArchiver archivedDataWithRootObject:token requiringSecureCoding:NO error:&error];
        if(!data){result.error="无法确认 iCloud 账户身份";return result;}
        result.identity=QCryptographicHash::hash(QByteArray((const char*)data.bytes,data.length),QCryptographicHash::Sha256).toHex();
        const auto path=QDir::homePath()+"/Library/Mobile Documents/com~apple~CloudDocs";
        auto* url=[NSURL fileURLWithPath:path.toNSString() isDirectory:YES];NSNumber* ubiquitous=nil;
        if(![url getResourceValue:&ubiquitous forKey:NSURLIsUbiquitousItemKey error:&error] || !ubiquitous.boolValue || !QFileInfo(path).isDir()){
            result.error=error?failure(error):QString("iCloud 云盘未启用或当前不可访问");return result;
        }
        result.root=QUrl::fromLocalFile(path);result.available=true;return result;
    }
}
QByteArray MacICloudFiles::authorizeAccess(QString* error){
    if(error)error->clear();
    auto* panel=[NSOpenPanel openPanel];panel.canChooseFiles=NO;panel.canChooseDirectories=YES;panel.allowsMultipleSelection=NO;
    panel.message=@"请选择 iCloud 云盘，以允许 ClipMind 访问自己的同步文件夹。";panel.prompt=@"允许访问";
    panel.directoryURL=[NSURL fileURLWithPath:(QDir::homePath()+"/Library/Mobile Documents/com~apple~CloudDocs").toNSString()];
    if([panel runModal]!=NSModalResponseOK)return {};
    const auto expected=QFileInfo(QDir::homePath()+"/Library/Mobile Documents/com~apple~CloudDocs").canonicalFilePath();
    if(expected.isEmpty() || QFileInfo(QString::fromNSString(panel.URL.path)).canonicalFilePath()!=expected){if(error)*error="请选择系统的 iCloud 云盘根目录";return {};}
    NSError* e=nil;auto* bookmark=[panel.URL bookmarkDataWithOptions:NSURLBookmarkCreationWithSecurityScope includingResourceValuesForKeys:nil relativeToURL:nil error:&e];
    if(!bookmark){if(error)*error=failure(e);return {};}
    return QByteArray((const char*)bookmark.bytes,bookmark.length);
}
bool MacICloudFiles::restoreAccess(const QByteArray& bookmark,QString* error){
    if(error)error->clear();if(bookmark.isEmpty())return true;
    if(accessURL)return true;BOOL stale=NO;NSError* e=nil;
    auto* data=[NSData dataWithBytes:bookmark.constData() length:bookmark.size()];
    auto* url=[NSURL URLByResolvingBookmarkData:data options:NSURLBookmarkResolutionWithSecurityScope|NSURLBookmarkResolutionWithoutUI relativeToURL:nil bookmarkDataIsStale:&stale error:&e];
    if(!url || stale){if(error)*error=stale?QString("iCloud 目录授权已失效，请重新授权访问"):failure(e);return false;}
    if(QString::fromNSString(url.path)!=QDir::homePath()+"/Library/Mobile Documents/com~apple~CloudDocs"){if(error)*error="iCloud 授权目录不匹配";return false;}
    if(![url startAccessingSecurityScopedResource]){if(error)*error="无法恢复 iCloud 目录访问授权";return false;}
    accessURL=(__bridge_retained void*)url;return true;
}
bool MacICloudFiles::setRoot(const QUrl& url){
    root=QDir::cleanPath(url.toLocalFile());
    if(!url.isLocalFile() || !QFileInfo(root).isDir() || QFileInfo(root).isSymLink()){root.clear();return false;}
    return true;
}
void MacICloudFiles::setGuard(const QByteArray& identity,const std::shared_ptr<std::atomic_bool>& token){expectedIdentity=identity;cancelled=token;}
bool MacICloudFiles::mayWrite(QString* error)const{
    if(cancelled && cancelled->load()){if(error)*error="同步已停止";return false;}
    if(!expectedIdentity.isEmpty()) {auto account=probe();if(!account.available || account.identity!=expectedIdentity){if(error)*error="iCloud 账户已变化或暂不可用，写入已停止";return false;}}
    return true;
}
bool MacICloudFiles::startWatching(const QUrl& url){
    stopWatching();if(!setRoot(url))return false;
    auto* presenter=[ClipMindSyncPresenter new];presenter->owner=this;presenter.presentedItemURL=native(url);
    __weak ClipMindSyncPresenter* weak=presenter;
    presenter.identityObserver=[NSNotificationCenter.defaultCenter addObserverForName:NSUbiquityIdentityDidChangeNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification*){
        auto* strong=weak;if(strong && strong->owner)emit strong->owner->identityChanged();
    }];
    presenter.wakeObserver=[NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:NSWorkspaceDidWakeNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification*){[weak presentedItemDidChange];}];
    [NSFileCoordinator addFilePresenter:presenter];observer=(__bridge_retained void*)presenter;return true;
}
void MacICloudFiles::stopWatching(){
    if(observer){auto* p=(__bridge_transfer ClipMindSyncPresenter*)observer;observer=nullptr;p->owner.clear();
        [NSFileCoordinator removeFilePresenter:p];[NSNotificationCenter.defaultCenter removeObserver:p.identityObserver];[NSWorkspace.sharedWorkspace.notificationCenter removeObserver:p.wakeObserver];}
    root.clear();
}
QByteArray MacICloudFiles::read(const QUrl& url,qint64 maximum,QString* error){
    if(error)error->clear();if(!mayWrite(error))return {};QByteArray name;int parent=parentFd(root,url,false,name,error);if(parent<0)return {};close(parent);
    auto info=state(url);if(!info.error.isEmpty()){if(error)*error=info.error;return {};}
    NSNumber* ubiquitous=nil;[native(url) getResourceValue:&ubiquitous forKey:NSURLIsUbiquitousItemKey error:nil];
    if(ubiquitous.boolValue && !info.downloaded){NSError* e=nil;[NSFileManager.defaultManager startDownloadingUbiquitousItemAtURL:native(url) error:&e];if(error)*error=e?failure(e):QString("等待 iCloud 下载内容");return {};}
    __block QByteArray bytes;__block QString problem;NSError* e=nil;
    auto* coordinator=[[NSFileCoordinator alloc] initWithFilePresenter:nil];
    [coordinator coordinateReadingItemAtURL:native(url) options:0 error:&e byAccessor:^(NSURL* coordinated){
        if(!mayWrite(&problem))return;
        QByteArray leaf;int dir=parentFd(root,QUrl::fromLocalFile(QString::fromNSString(coordinated.path)),false,leaf,&problem);if(dir<0)return;
        int fd=openat(dir,leaf.constData(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC);close(dir);struct stat st{};
        if(fd<0){problem=failure(nil);return;}if(fstat(fd,&st)<0 || !S_ISREG(st.st_mode) || st.st_size<0 || st.st_size>maximum){problem="同步文件超过大小限制或不是普通文件";close(fd);return;}
        QFile file;if(!file.open(fd,QIODevice::ReadOnly,QFileDevice::AutoCloseHandle)){problem=file.errorString();close(fd);return;}
        bytes=file.read(maximum+1);if(bytes.size()!=st.st_size || bytes.size()>maximum){problem="同步文件读取不完整";bytes.clear();}
    }];
    if(e)problem=failure(e);if(problem.isEmpty())mayWrite(&problem);if(error)*error=problem;return problem.isEmpty()?bytes:QByteArray{};
}
QList<QByteArray> MacICloudFiles::readConflicts(const QUrl& url,qint64 maximum,QString* error){
    if(error)error->clear();if(!mayWrite(error))return {};
    QByteArray leaf;int parent=parentFd(root,url,false,leaf,error);if(parent<0)return {};
    if(!ordinaryFile(parent,leaf,false)){close(parent);if(error)*error="同步冲突不是普通文件";return {};}close(parent);
    __block NSArray<NSFileVersion*>* snapshots=nil;NSError* e=nil;
    auto* coordinator=[[NSFileCoordinator alloc] initWithFilePresenter:nil];
    [coordinator coordinateReadingItemAtURL:native(url) options:0 error:&e byAccessor:^(NSURL* coordinated){snapshots=[NSFileVersion unresolvedConflictVersionsOfItemAtURL:coordinated];}];
    if(e){if(error)*error=failure(e);return {};}
    QList<QByteArray> result;qint64 total=0;
    for(NSFileVersion* version in snapshots){
        if(!version.URL || !version.URL.fileURL){if(error)*error="同步冲突版本暂不可用";return {};}
        if(!mayWrite(error))return {};
        __block QByteArray bytes;__block QString problem;
        // Version URLs are supplied by Foundation, never by cloud JSON.
        [coordinator coordinateReadingItemAtURL:version.URL options:0 error:&e byAccessor:^(NSURL* storage){
            if(!mayWrite(&problem))return;
            int fd=open(storage.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);struct stat st{};
            if(fd<0){problem=failure(nil);return;}
            if(fstat(fd,&st)<0 || !S_ISREG(st.st_mode) || st.st_size<0 || st.st_size>maximum-total){close(fd);problem="同步冲突版本超过大小限制";return;}
            QFile file;if(!file.open(fd,QIODevice::ReadOnly,QFileDevice::AutoCloseHandle)){close(fd);problem=file.errorString();return;}
            bytes=file.read(maximum+1);if(bytes.size()!=st.st_size || bytes.size()>maximum)problem="同步冲突版本读取不完整";
        }];
        if(e || !problem.isEmpty()){if(error)*error=e?failure(e):problem;return {};}total+=bytes.size();result.append(bytes);
    }
    if(!versions)versions=(__bridge_retained void*)[NSMutableDictionary new];
    ((__bridge NSMutableDictionary*)versions)[native(url).path]=snapshots?:@[];
    return result;
}
bool MacICloudFiles::resolveReadConflicts(const QUrl& url,QString* error){
    if(error)error->clear();if(!mayWrite(error))return false;
    NSArray* snapshots=versions?((__bridge NSMutableDictionary*)versions)[native(url).path]:nil;
    if(!snapshots.count)return true;
    __block QString problem;NSError* e=nil;auto* coordinator=[[NSFileCoordinator alloc] initWithFilePresenter:nil];
    [coordinator coordinateWritingItemAtURL:native(url) options:0 error:&e byAccessor:^(NSURL*){
        if(!mayWrite(&problem))return;for(NSFileVersion* version in snapshots)version.resolved=YES;
    }];
    if(e)problem=failure(e);if(error)*error=problem;return problem.isEmpty();
}
bool MacICloudFiles::write(const QUrl& url,const QByteArray& data,QString* error){
    if(error)error->clear();if(!mayWrite(error))return false;QByteArray name;int parent=parentFd(root,url,true,name,error);if(parent<0)return false;
    if(!ordinaryFile(parent,name,true)){if(error)*error="拒绝覆盖非普通同步文件";close(parent);return false;}close(parent);
    __block bool ok=false;__block QString problem;NSError* e=nil;
    auto* coordinator=[[NSFileCoordinator alloc] initWithFilePresenter:nil];
    [coordinator coordinateWritingItemAtURL:native(url) options:NSFileCoordinatorWritingForReplacing error:&e byAccessor:^(NSURL* coordinated){
        if(!mayWrite(&problem))return;
        QByteArray leaf;int dir=parentFd(root,QUrl::fromLocalFile(QString::fromNSString(coordinated.path)),false,leaf,&problem);if(dir<0)return;
        const auto temp=(".tmp-"+QUuid::createUuid().toString(QUuid::WithoutBraces)).toUtf8();
        int fd=openat(dir,temp.constData(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
        if(fd<0){problem=failure(nil);close(dir);return;}
        qsizetype offset=0;while(offset<data.size()) {auto count=::write(fd,data.constData()+offset,data.size()-offset);if(count<0 && errno==EINTR)continue;if(count<=0)break;offset+=count;}
        ok=offset==data.size() && fsync(fd)==0;close(fd);
        if(ok)ok=mayWrite(&problem) && ordinaryFile(dir,leaf,true) && renameat(dir,temp.constData(),dir,leaf.constData())==0;
        if(!ok){problem=failure(nil);unlinkat(dir,temp.constData(),0);}close(dir);
    }];
    if(e){problem=failure(e);ok=false;}if(error)*error=problem;return ok;
}
bool MacICloudFiles::remove(const QUrl& url,QString* error){
    if(error)error->clear();if(!mayWrite(error))return false;QByteArray name;int parent=parentFd(root,url,false,name,error);if(parent<0)return false;
    if(!ordinaryFile(parent,name,false)){if(error)*error="拒绝删除非普通同步文件";close(parent);return false;}close(parent);
    __block bool ok=false;__block QString problem;NSError* e=nil;auto* coordinator=[[NSFileCoordinator alloc] initWithFilePresenter:nil];
    [coordinator coordinateWritingItemAtURL:native(url) options:NSFileCoordinatorWritingForDeleting error:&e byAccessor:^(NSURL* coordinated){
        if(!mayWrite(&problem))return;
        QByteArray leaf;int dir=parentFd(root,QUrl::fromLocalFile(QString::fromNSString(coordinated.path)),false,leaf,&problem);if(dir<0)return;
        ok=ordinaryFile(dir,leaf,false) && unlinkat(dir,leaf.constData(),0)==0;if(!ok)problem=failure(nil);close(dir);
    }];if(e){problem=failure(e);ok=false;}if(error)*error=problem;return ok;
}
bool MacICloudFiles::removeSyncData(QString* error){
    if(error)error->clear();if(!mayWrite(error))return false;
    const auto target=QUrl::fromLocalFile(root+"/ClipMind/v1");
    QByteArray leaf;int parent=parentFd(root,target,false,leaf,error);
    if(parent<0){if(errno==ENOENT){if(error)error->clear();return true;}return false;}
    struct stat targetState{};const int present=fstatat(parent,leaf.constData(),&targetState,AT_SYMLINK_NOFOLLOW);const int lookupError=errno;close(parent);
    if(present<0){if(lookupError==ENOENT)return true;if(error)*error=QString::fromLocal8Bit(strerror(lookupError));return false;}
    __block bool ok=false;__block QString problem;NSError* e=nil;
    auto* coordinator=[[NSFileCoordinator alloc] initWithFilePresenter:nil];
    [coordinator coordinateWritingItemAtURL:native(target) options:NSFileCoordinatorWritingForDeleting error:&e byAccessor:^(NSURL* coordinated){
        QByteArray name;int dir=parentFd(root,QUrl::fromLocalFile(QString::fromNSString(coordinated.path)),false,name,&problem);if(dir<0)return;
        QString treeError;
        auto removeTree=[&](auto&& self,int parent,const QByteArray& name)->bool {
            if(!mayWrite(&treeError))return false;
            struct stat st{};if(fstatat(parent,name.constData(),&st,AT_SYMLINK_NOFOLLOW)<0){if(errno==ENOENT)return true;treeError=failure(nil);return false;}
            if(S_ISREG(st.st_mode)){if(unlinkat(parent,name.constData(),0)==0)return true;treeError=failure(nil);return false;}
            if(!S_ISDIR(st.st_mode)){treeError="同步目录包含符号链接或非普通文件，删除已停止";return false;}
            int fd=openat(parent,name.constData(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
            if(fd<0){treeError=failure(nil);return false;}
            DIR* entries=fdopendir(fd);if(!entries){close(fd);treeError=failure(nil);return false;}
            bool removed=true;
            while(true){
                errno=0;auto* entry=readdir(entries);
                if(!entry){if(errno){treeError=failure(nil);removed=false;}break;}
                const QByteArray child(entry->d_name);if(child=="." || child=="..")continue;
                if(!self(self,fd,child)){removed=false;break;}
            }
            closedir(entries);if(!removed)return false;
            if(!mayWrite(&treeError))return false;
            if(unlinkat(parent,name.constData(),AT_REMOVEDIR)==0)return true;treeError=failure(nil);return false;
        };
        ok=removeTree(removeTree,dir,name);problem=treeError;close(dir);
    }];
    if(e){problem=failure(e);ok=false;}if(error)*error=problem;return ok;
}
ICloudFileState MacICloudFiles::state(const QUrl& url)const{
    ICloudFileState result;QByteArray leaf;QString error;int dir=parentFd(root,url,false,leaf,&error);if(dir<0){result.error=error;return result;}close(dir);
    auto* keys=@[NSURLIsUbiquitousItemKey,NSURLUbiquitousItemDownloadingStatusKey,NSURLUbiquitousItemIsUploadedKey,NSURLUbiquitousItemHasUnresolvedConflictsKey,NSURLFileSizeKey,NSURLUbiquitousItemUploadingErrorKey,NSURLUbiquitousItemDownloadingErrorKey];
    NSError* e=nil;auto* values=[native(url) resourceValuesForKeys:keys error:&e];if(!values){result.error=failure(e);return result;}
    const bool ubiquitous=[values[NSURLIsUbiquitousItemKey] boolValue];
    result.downloaded=!ubiquitous || [values[NSURLUbiquitousItemDownloadingStatusKey] isEqual:NSURLUbiquitousItemDownloadingStatusCurrent];
    result.uploaded=ubiquitous && [values[NSURLUbiquitousItemIsUploadedKey] boolValue];
    result.conflicted=[values[NSURLUbiquitousItemHasUnresolvedConflictsKey] boolValue];
    if(values[NSURLFileSizeKey])result.logicalBytes=[values[NSURLFileSizeKey] longLongValue];
    for(NSString* key in @[NSURLUbiquitousItemUploadingErrorKey,NSURLUbiquitousItemDownloadingErrorKey])if([values[key] isKindOfClass:NSError.class])result.error=failure(values[key]);
    return result;
}
QList<QUrl> MacICloudFiles::entries(const QUrl& directory,QString* error)const{
    if(error)error->clear();const auto path=QDir::cleanPath(directory.toLocalFile());
    if(path!=root){QByteArray leaf;int fd=parentFd(root,QUrl::fromLocalFile(path+"/.check"),false,leaf,error);if(fd<0)return {};close(fd);}
    NSError* e=nil;auto* urls=[NSFileManager.defaultManager contentsOfDirectoryAtURL:native(directory) includingPropertiesForKeys:@[NSURLIsSymbolicLinkKey] options:NSDirectoryEnumerationSkipsHiddenFiles error:&e];
    if(!urls){if(error)*error=failure(e);return {};}
    QList<QUrl> result;for(NSURL* url in urls){NSNumber* symlink=nil;[url getResourceValue:&symlink forKey:NSURLIsSymbolicLinkKey error:nil];if(symlink.boolValue)continue;result.append(QUrl::fromLocalFile(QString::fromNSString(url.path)));}return result;
}
QString MacICloudFiles::deviceIdentity(QString* error)const{
    if(error)error->clear();NSDictionary* query=@{(__bridge id)kSecClass:(__bridge id)kSecClassGenericPassword,(__bridge id)kSecAttrService:@"tools.ai.clipboard.sync-device",(__bridge id)kSecAttrAccount:@"local",(__bridge id)kSecAttrSynchronizable:@NO,(__bridge id)kSecReturnData:@YES};
    CFTypeRef result=nullptr;OSStatus status=SecItemCopyMatching((__bridge CFDictionaryRef)query,&result);
    if(status==errSecSuccess){NSData* data=(__bridge_transfer NSData*)result;return QString::fromUtf8((const char*)data.bytes,data.length);}
    if(status!=errSecItemNotFound){if(error)*error="无法读取本机同步身份（"+QString::number(status)+"）";return {};}
    const auto identifier=QUuid::createUuid().toString(QUuid::WithoutBraces);NSMutableDictionary* item=[query mutableCopy];[item removeObjectForKey:(__bridge id)kSecReturnData];
    item[(__bridge id)kSecValueData]=[identifier.toNSString() dataUsingEncoding:NSUTF8StringEncoding];item[(__bridge id)kSecAttrAccessible]=(__bridge id)kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly;
    status=SecItemAdd((__bridge CFDictionaryRef)item,nullptr);if(status!=errSecSuccess){if(error)*error="无法保存本机同步身份（"+QString::number(status)+"）";return {};}return identifier;
}
