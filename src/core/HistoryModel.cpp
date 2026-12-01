#include "HistoryModel.h"
#include "platform/DesktopBridge.h"
#include <QDateTime>
#include <QKeySequence>
#include <limits>
#include <QTimer>
#include <QSaveFile>
#include <QFile>
#include <QLocale>
#include <QtConcurrent>
#include <QFutureWatcher>
#include <QDrag>
#include <QRegularExpression>
#include <QTextDocumentFragment>
#include "ClipboardFormats.h"
void HistoryModel::refreshFromSync(const QStringList& ids,bool changedBoards) {
    for(const auto& id:ids){
        imageVersions[id]++;imageDimensions.remove(id);itemSizes.remove(id);
        for(int row=0;row<rows.size();++row)if(rows[row].id==id){emit dataChanged(index(row),index(row),{ImageVersion,ImageDimensions,ItemSize});break;}
    }
    if(changedBoards){
        if(!activeBoard.isEmpty()){bool exists=false;for(const auto& board:store.boards())exists |= board.toMap().value("id").toString()==activeBoard;
            if(!exists){activeBoard.clear();emit filterChanged();}}
        emit boardsChanged();
    }
    refresh(!ids.isEmpty());emit queueChanged();
}
HistoryModel::HistoryModel(const QString& path, DesktopBridge* d, QObject* parent): QAbstractListModel(parent), store(path), desktop(d) {
    capturePool.setMaxThreadCount(1);
    recordingStack=store.stackRecording();
    if(desktop) {
        connect(desktop,&DesktopBridge::previewRotateRequested,this,[this](const QString& id,int turns) {
            if(!store.rotateImage(id,turns)) {setStatus(store.error());desktop->finishPreviewEdit(store.error());return;}
            desktop->finishPreviewEdit();imageVersions[id]++;refresh(true);
            for(int row=0;row<rows.size();row++) if(rows[row].id==id) emit dataChanged(index(row),index(row),{ImageVersion});
            setStatus("已保存修改");
        });
        connect(desktop,&DesktopBridge::dragFinished,this,[this] {draggingIds.clear(); emit draggingChanged();});
        connect(desktop,&DesktopBridge::captured,this,&HistoryModel::capture);
        connect(desktop,&DesktopBridge::problem,this,&HistoryModel::setStatus);
    }
    if(!store.isOpen()) setStatus(store.error()); else refresh();
}
HistoryModel::~HistoryModel() { capturePool.waitForDone(); }
int HistoryModel::rowCount(const QModelIndex& parent) const { return parent.isValid()?0:rows.size(); }
QVariant HistoryModel::data(const QModelIndex& index,int role) const {
    if(!index.isValid() || index.row()<0 || index.row()>=rows.size()) return {};
    const auto& c=rows[index.row()];
    switch(role) {
    case Id:return c.id; case Title:return c.title; case Preview:return c.text.left(1200);
    case Source:return c.source; case SourceId:return c.sourceId; case Kind:return c.kind; case Pinned:return c.pinned;
    case ImageVersion:return imageVersions.value(c.id);
    case ImageDimensions: {const auto size=imageDimensions.value(c.id);return size.isValid()?QString("%1 × %2").arg(size.width()).arg(size.height()):QString();}
    case ItemSize:return c.kind=="file"?itemSizes.value(c.id):QLocale().formattedDataSize(c.sizeBytes);
    case Time: {
        const auto minutes=qMax(qint64(0),(QDateTime::currentMSecsSinceEpoch()-c.created)/60000);
        if(minutes<1) return QStringLiteral("刚刚");
        if(minutes<60) return QString::number(minutes)+QStringLiteral("分钟前");
        if(minutes<1440) return QString::number(minutes/60)+QStringLiteral("小时前");
        return QDateTime::fromMSecsSinceEpoch(c.created).toString("MM-dd");
    } default:return {};
    }
}
QHash<int,QByteArray> HistoryModel::roleNames() const {
    return {{Id,"clipId"},{Title,"title"},{Preview,"preview"},{Source,"sourceApp"},{Kind,"kind"},{Time,"timeLabel"},{Pinned,"pinned"},{SourceId,"sourceId"},{ImageVersion,"imageVersion"},{ImageDimensions,"imageDimensions"},{ItemSize,"itemSize"}};
}
void HistoryModel::setImageDimensions(const QString& id,const QSize& size,int revision) {
    if(revision!=imageVersions.value(id) || imageDimensions.value(id)==size) return;
    imageDimensions[id]=size;
    for(int row=0;row<rows.size();++row) if(rows[row].id==id) {emit dataChanged(index(row),index(row),{ImageDimensions});break;}
}
void HistoryModel::setItemSize(const QString& id,const QString& size,int revision) {
    if(revision!=imageVersions.value(id) || itemSizes.value(id)==size) return;
    itemSizes[id]=size;
    for(int row=0;row<rows.size();++row) if(rows[row].id==id) {emit dataChanged(index(row),index(row),{ItemSize});break;}
}
bool HistoryModel::canFetchMore(const QModelIndex& parent) const { return !parent.isValid() && more && !searchBusy; }
void HistoryModel::fetchMore(const QModelIndex& parent) {
    if(!canFetchMore(parent)) return;
    if(store.path()!=":memory:") {searchPage(rows.size()); return;}
    auto next=store.search(filter,pins,rows.size(),100,activeBoard,activeKind); more=next.size()==100;
    if(!store.error().isEmpty()) setStatus(store.error());
    if(next.isEmpty()) return;
    beginInsertRows({},rows.size(),rows.size()+next.size()-1); rows+=next; endInsertRows();applySemanticResults();
}
void HistoryModel::setQuery(const QString& value) { if(filter==value) return; filter=value; clearDisplayedRows(); emit filterChanged(); refresh(); }
void HistoryModel::setPinnedOnly(bool value) { if(pins==value) return; pins=value; clearDisplayedRows(); emit filterChanged(); refresh(); }
void HistoryModel::setPaused(bool value) { if(stopped==value) return; stopped=value; if(desktop) desktop->setPaused(value); emit pausedChanged(); }
void HistoryModel::capture(const Clip& clip) {
    if(stopped) return;
    auto c=clip; if(c.created==0) c.created=QDateTime::currentMSecsSinceEpoch();
    // In-memory SQLite connections are isolated; deterministic model tests use that backend.
    if(store.path()==":memory:") {const auto id=store.save(c,recordingStack); if(id.isEmpty()) setStatus(store.error()); else {emit queueChanged(); refresh(true); emit itemCaptured(); requestLinkPreview(id,c);} return;}
    qint64 bytes=0; for(const auto& part:c.parts) for(const auto& value:part) bytes+=value.size();
    if(pendingWrites>=32 || pendingBytes+bytes>128*1024*1024) {setStatus("写入队列已满，本次复制未保存；请稍后重试"); return;}
    ++pendingWrites; pendingBytes+=bytes;
    auto* watcher=new QFutureWatcher<QPair<QString,QString>>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,bytes,c] {
        auto result=watcher->result(); watcher->deleteLater(); --pendingWrites; pendingBytes-=bytes;
        if(result.first.isEmpty()) setStatus(result.second); else {emit queueChanged(); refresh(true); emit itemCaptured(); requestLinkPreview(result.first,c);}
    });
    const auto path=store.path(); const bool stack=recordingStack;
    watcher->setFuture(QtConcurrent::run(&capturePool,[path,c,stack] {
        HistoryStore storage(path); const auto id=storage.save(c,stack); return qMakePair(id,storage.error());
    }));
}
void HistoryModel::setStatus(const QString& value) { message=value; emit statusChanged(); }
void HistoryModel::refresh(bool contentChanged) {
    if(contentChanged) {semanticHits.clear();emit contentsChanged();}
    if(store.path()!=":memory:") {++searchRevision; searchPage(0); return;}
    auto next=store.search(filter,pins,0,100,activeBoard,activeKind);
    if(!store.error().isEmpty()) setStatus(store.error());
    updateRows(next); more=rows.size()==100; emit totalChanged();applySemanticResults();
}
void HistoryModel::appendSemanticResults(const QString& query,const QString& board,const QString& kind,bool pinned,const QVariantList& hits) {
    if(query.isEmpty() || query!=filter || board!=activeBoard || kind!=activeKind || pinned!=pins) return;
    semanticHits=hits;applySemanticResults();
}
void HistoryModel::applySemanticResults() {
    // Keep every exact match ahead of semantic suggestions, including paginated matches.
    if(filter.isEmpty() || searchBusy || more || semanticHits.isEmpty()) return;
    QSet<QString> ids;for(const auto& c:rows) ids.insert(c.id);
    QVector<Clip> added;
    for(const auto& item:semanticHits) {
        const auto hit=item.toMap();Clip c;c.id=hit.value("id").toString();
        if(c.id.isEmpty() || ids.contains(c.id)) continue;
        ids.insert(c.id);c.title=hit.value("title").toString();c.text=hit.value("preview").toString().left(1200);
        c.source=hit.value("sourceApp").toString();c.sourceId=hit.value("sourceId").toString();c.kind=hit.value("kind").toString();
        c.created=hit.value("created").toLongLong();c.pinned=hit.value("pinned").toBool();c.boardId=activeBoard;
        c.sizeBytes=hit.value("sizeBytes").toLongLong();
        added.append(c);if(added.size()==12) break;
    }
    if(added.isEmpty()) return;
    beginInsertRows({},rows.size(),rows.size()+added.size()-1);rows+=added;endInsertRows();emit semanticResultsAdded();
}
QString HistoryModel::kindAt(int index) const {return index>=0 && index<rows.size()?rows[index].kind:QString();}
QString HistoryModel::idAt(int index) const { return index>=0 && index<rows.size()?rows[index].id:QString(); }
QString HistoryModel::fullText(const QString& id) { auto c=store.get(id); if(!store.error().isEmpty()) setStatus(store.error()); return c.text; }
QString HistoryModel::itemSizeText(const QString& id) { return DesktopBridge::itemSizeText(store.get(id)); }
bool HistoryModel::createText(const QString& text,const QString& html) {
    if(text.isEmpty()) { setStatus("请输入内容"); return false; }
    Clip c; c.text=text; c.title=text.simplified().left(100); c.source="ClipMind"; c.sourceId="tools.ai.clipboard";
    c.kind=classifyText(text); c.created=QDateTime::currentMSecsSinceEpoch(); c.parts={{{"text/plain",text.toUtf8()}}};
    if(!html.isEmpty()) c.parts[0]["text/html"]=html.toUtf8();
    if(store.save(c).isEmpty()) { setStatus(store.error()); return false; }
    refresh(true); setStatus("已保存文本"); return true;
}
bool HistoryModel::togglePin(const QString& id) {
    auto c=store.get(id); if(c.id.isEmpty() || !store.setPinned(id,!c.pinned)) { setStatus(store.error().isEmpty()?"记录不存在":store.error()); return false; }
    refresh(true); return true;
}
bool HistoryModel::removeItem(const QString& id) {return removeItems({id});}
bool HistoryModel::removeItems(const QStringList& ids) {
    if(!store.setDeleted(ids,true)) {setStatus(store.error()); return false;}
    deletedIds.append(ids); emit undoChanged();
    emit queueChanged(); refresh(true); setStatus(QString("已删除 %1 条 · %2 撤销").arg(ids.size()).arg(QKeySequence("Ctrl+Z").toString(QKeySequence::NativeText))); return true;
}
bool HistoryModel::reorderBoards(const QStringList& ids) {
    if(!store.reorderBoards(ids)) {setStatus(store.error()); return false;} emit boardsChanged(); return true;
}
void HistoryModel::setKindFilter(const QString& kind) {
    if(activeKind==kind) return;
    if(!QStringList{"","text","image","file","link","color","data"}.contains(kind)) return;
    activeKind=kind; clearDisplayedRows(); emit filterChanged(); refresh();
}
bool HistoryModel::copy(const QString& id,bool plain) {
    if(!desktop || pastePending) { setStatus("剪贴板不可用或正在粘贴"); return false; }
    auto c=store.get(id); if(c.id.isEmpty()) { setStatus(store.error().isEmpty()?"记录不存在":store.error()); return false; }
    if(!desktop->write(c,plain)) { setStatus(desktop->lastError()); return false; }
    if(!moveToFront(id)) return false;
    setStatus(plain?"已复制纯文本":"已复制原始格式"); return true;
}
bool HistoryModel::beginPaste(const QString& id,bool plain,bool queued) {
    return beginPasteClip(store.get(id),plain,queued?id:QString());
}
bool HistoryModel::beginPasteClip(const Clip& clip,bool plain,const QString& queueId) {
    if(!desktop || pastePending) { setStatus("剪贴板不可用或正在粘贴"); return false; }
    if(clip.parts.isEmpty()) {setStatus("没有可粘贴的内容"); return false;}
    if(!desktop->canPaste(true)) { setStatus(desktop->lastError()); return false; }
    if(!desktop->write(clip,plain)) {setStatus(desktop->lastError()); return false;}
    pastePending=true; emit hideRequested();
    if(!desktop->activatePasteTarget()) {pastePending=false;setStatus(desktop->lastError());desktop->requestShow();emit pasteFinished(false);return false;}
    QTimer::singleShot(120,this,[this,queueId,id=clip.id] {
        bool sent=desktop->sendPaste(); pastePending=false;
        if(sent) { if(!queueId.isEmpty()) { store.queueAction("consume",queueId); emit queueChanged(); } if(!id.isEmpty() && !moveToFront(id)) {emit pasteFinished(sent);return;} setStatus("已发送粘贴指令"); }
        else { setStatus(desktop->lastError()); desktop->requestShow(); }
        emit pasteFinished(sent);
    }); return true;
}
bool HistoryModel::paste(const QString& id,bool plain) {
    if(destination=="clipboard") { const bool ok=copy(id,plain || plainByDefault); if(ok) emit hideRequested(); return ok; }
    return beginPaste(id,plain || plainByDefault,false);
}
void HistoryModel::applyPreferences(const QVariantMap& values) {
    linkPreviews=values.value("linkPreviews",false).toBool();
    if(!linkPreviews) {const auto requests=previewRequests; for(auto reply:requests) reply->abort();}

    destination=values.value("destination","application").toString(); plainByDefault=values.value("plainText").toBool();
    setPaused(values.value("capturePaused").toBool());
    if(desktop) {desktop->setExcludedApps(values.value("excludedApps").toStringList()); desktop->setContentFilters(values.value("ignoreConfidential",true).toBool(),values.value("ignoreTransient",true).toBool());}
    int days=values.value("keepDays").toInt();
    if(days>0) { int removed=store.expireBefore(QDateTime::currentMSecsSinceEpoch()-qint64(days)*86400000); if(removed<0) setStatus(store.error()); else if(removed>0) refresh(true); }
}
void HistoryModel::enqueue(const QString& id) {if(!store.queueAction("add",id)) setStatus(store.error()); else emit queueChanged();}
void HistoryModel::reverseQueue() {if(!store.queueAction("reverse")) setStatus(store.error()); else emit queueChanged();}
void HistoryModel::clearQueue() {if(!store.queueAction("clear")) setStatus(store.error()); else emit queueChanged();}
bool HistoryModel::pasteNext() { if(queueCount()==0) { setStatus("队列为空"); return false; } return beginPaste(store.queueItems().value(0),false,true); }
QString HistoryModel::detail(const QString& id) {
    auto c=store.get(id); if(c.id.isEmpty()) return "记录不存在";
    QStringList formats; for(const auto& part:c.parts) formats.append(part.keys());
    return QString("来源：%1\n时间：%2\n项目：%3\n格式：%4").arg(c.source,QDateTime::fromMSecsSinceEpoch(c.created).toString(Qt::ISODate)).arg(c.parts.size()).arg(formats.join(", "));
}


void HistoryModel::setBoardId(const QString& id) { if(activeBoard==id) return; activeBoard=id; pins=false; clearDisplayedRows(); emit filterChanged(); refresh(); }
QString HistoryModel::createBoard(const QString& name,const QString& color) {
    auto id=store.createBoard(name,color); if(id.isEmpty()) setStatus(store.error()); else emit boardsChanged(); return id;
}
bool HistoryModel::renameBoard(const QString& id,const QString& name,const QString& color) {
    if(!store.renameBoard(id,name,color)) { setStatus(store.error()); return false; } emit boardsChanged(); return true;
}
bool HistoryModel::deleteBoard(const QString& id) {
    if(!store.deleteBoard(id)) { setStatus(store.error()); return false; }
    if(activeBoard==id) { activeBoard.clear(); emit filterChanged(); } emit boardsChanged(); refresh(true); return true;
}
bool HistoryModel::moveItemsToBoard(const QStringList& ids,const QString& board) {
    if(!store.moveItemsToBoard(ids,board)) {setStatus(store.error()); return false;}
    refresh(true); return true;
}
bool HistoryModel::moveToBoard(const QString& id,const QString& board) {
    if(!store.moveToBoard(id,board)) { setStatus(store.error().isEmpty()?"收藏夹或记录不存在":store.error()); return false; }
    refresh(true); return true;
}
bool HistoryModel::renameItem(const QString& id,const QString& title) {
    if(!store.renameItem(id,title)) {setStatus(store.error()); return false;}
    if(!filter.isEmpty()) refresh(true);
    else for(int row=0;row<rows.size();row++) if(rows[row].id==id) {rows[row].title=title.trimmed(); emit dataChanged(index(row),index(row),{Title}); break;}
    return true;
}
bool HistoryModel::editText(const QString& id,const QString& text,const QString& html) {
    if(!store.updateText(id,text,html)) { setStatus(store.error()); return false; } refresh(true); setStatus("已保存修改"); return true;
}
bool HistoryModel::undoDelete() {
    if(deletedIds.isEmpty()) return false;
    if(!store.setDeleted(deletedIds.last(),false)) { setStatus(store.error()); return false; }
    deletedIds.removeLast(); emit undoChanged(); refresh(true); setStatus("已恢复记录"); return true;
}
bool HistoryModel::exportFile(const QUrl& url) {
    if(!url.isLocalFile()) { setStatus("请选择本地文件"); return false; }
    auto data=store.exportArchive(); if(data.isEmpty()) {setStatus(store.error()); return false;}
    QSaveFile file(url.toLocalFile());
    if(!file.open(QIODevice::WriteOnly) || file.write(data)!=data.size() || !file.commit()) {setStatus(file.errorString()); return false;}
    setStatus("已导出历史记录与收藏夹"); return true;
}
bool HistoryModel::importFile(const QUrl& url) {
    if(!url.isLocalFile()) {setStatus("请选择本地文件"); return false;}
    QFile file(url.toLocalFile());
    if(!file.open(QIODevice::ReadOnly)) {setStatus(file.errorString()); return false;}
    if(file.size()>256*1024*1024) {setStatus("归档超过 256 MiB 导入限制"); return false;}
    int added=store.importArchive(file.readAll()); if(added<0) {setStatus(store.error()); return false;}
    emit boardsChanged(); refresh(true); setStatus(QString("已导入 %1 条记录").arg(added)); return true;
}

QString HistoryModel::editorHtml(const QString& id) {
    auto c=store.get(id); if(!store.error().isEmpty()) {setStatus(store.error()); return {};}
    for(const auto& part:c.parts) for(const auto& type:{QString("text/html"),QString("public.html")}) if(part.contains(type)) return safeTextHtml(QString::fromUtf8(part[type]));
    return c.text.toHtmlEscaped().replace("\n","<br>");
}

void HistoryModel::recognizeText(const QString& id) {
    if(ocrBusy) return;
    ocrBusy=true; emit recognizingChanged(); setStatus("正在识别图片文字…");
    auto* watcher=new QFutureWatcher<QPair<QString,QString>>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,id] {
        const auto result=watcher->result(); watcher->deleteLater(); ocrBusy=false; emit recognizingChanged();
        if(!result.second.isEmpty()) {setStatus(result.second); return;}
        if(result.first.isEmpty()) {setStatus("没有识别到文字"); return;}
        if(!store.setRecognizedText(id,result.first)) {setStatus(store.error().isEmpty()?"原图片已删除，识别结果未保存":store.error()); return;}
        refresh(true); emit recognized(result.first); setStatus("识别完成，文字已加入搜索索引");
    });
    const auto path=store.path();
    watcher->setFuture(QtConcurrent::run([path,id]()->QPair<QString,QString> {
        HistoryStore storage(path,true); const auto clip=storage.get(id);
        if(clip.id.isEmpty()) return {{},storage.error().isEmpty()?"图片不存在":storage.error()};
        auto mime=portableMime(clip); if(!mime) return {{},QStringLiteral("该组合无法转换为单张图片")}; auto image=qvariant_cast<QImage>(mime->imageData()); return DesktopBridge::recognize(image);
    }));
}
void HistoryModel::startDragItems(const QStringList& ids,QWindow* window) {
    auto clip=ids.size()==1?store.get(ids.first()):selectedClip(ids);
    if(clip.parts.isEmpty()) {setStatus("没有可拖动的内容"); return;}
#ifdef Q_OS_MACOS
    if(desktop && window) {
        draggingIds=ids; emit draggingChanged();
        if(desktop->startNativeDrag(clip,window)) return;
        draggingIds.clear(); emit draggingChanged();
        setStatus(desktop->lastError()); return;
    }
#endif
    QDrag drag(this); auto mime=portableMime(clip);
    if(!mime) {mime=std::make_unique<QMimeData>(); setStatus("此组合可拖入收藏夹；拖到其他应用请分别选择");}
    mime->setData("application/x-aitools-clipboard-origin","local");
    drag.setMimeData(mime.release()); draggingIds=ids; emit draggingChanged();
    drag.exec(Qt::CopyAction); draggingIds.clear(); emit draggingChanged();
}
bool HistoryModel::importDrop(const QString& text,const QList<QUrl>& urls,const QString& html) {
    return importDropToBoard(text,urls,html,activeBoard);
}
bool HistoryModel::importDropToBoard(const QString& text,const QList<QUrl>& urls,const QString& html,const QString& board) {
    if(!board.isEmpty()) { bool exists=false; for(const auto& b:store.boards()) exists |= b.toMap().value("id").toString()==board; if(!exists) {setStatus("收藏夹已不存在"); return false;} }
    QMimeData mime; if(!text.isEmpty()) mime.setText(text); if(!urls.isEmpty()) mime.setUrls(urls); if(!html.isEmpty()) mime.setHtml(html);
    auto clip=fromMime(mime); if(clip.parts.isEmpty()) {setStatus("没有可导入的内容"); return false;}
    clip.source="拖入内容"; clip.created=QDateTime::currentMSecsSinceEpoch();
    auto id=store.save(clip); if(id.isEmpty()) {setStatus(store.error()); return false;}
    if(!board.isEmpty() && !store.moveToBoard(id,board)) {setStatus(store.error()); refresh(true); return false;}
    refresh(true); return true;
}

void HistoryModel::searchPage(int offset) {
    if(searchBusy) {searchPending=true; return;}
    searchBusy=true; emit loadingChanged();
    const auto revision=searchRevision;
    auto* watcher=new QFutureWatcher<QPair<QVector<Clip>,QString>>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,offset,revision] {
        const auto result=watcher->result(); watcher->deleteLater(); searchBusy=false;
        if(revision==searchRevision && !searchPending) {
            if(!result.second.isEmpty()) setStatus(result.second);
            else {
                more=result.first.size()==100;
                if(offset==0) updateRows(result.first);
                else if(!result.first.isEmpty()) {beginInsertRows({},rows.size(),rows.size()+result.first.size()-1); rows+=result.first; endInsertRows();}
                emit totalChanged();
            }
        }
        if(searchPending || revision!=searchRevision) {searchPending=false; searchPage(0);}
        else {applySemanticResults();emit loadingChanged();}
    });
    const auto path=store.path(), query=filter, board=activeBoard, kind=activeKind; const bool pinned=pins;
    watcher->setFuture(QtConcurrent::run([path,query,board,kind,pinned,offset] {
        HistoryStore reader(path,true); auto result=reader.search(query,pinned,offset,100,board,kind); return qMakePair(result,reader.error());
    }));
}

void HistoryModel::setStackRecording(bool value) {if(!store.setStackRecording(value)) {setStatus(store.error()); return;} recordingStack=value; emit queueChanged();}

void HistoryModel::clearDisplayedRows() {semanticHits.clear();beginResetModel(); rows.clear(); more=false; endResetModel(); emit totalChanged();}

Clip HistoryModel::selectedClip(const QStringList& ids) {
    if(ids.isEmpty()) {setStatus("请选择记录"); return {};}
    Clip combined; QStringList texts; bool onlyPlain=true,allFiles=true,allText=true; qint64 bytes=0;
    for(const auto& id:ids) {
        auto clip=store.get(id); if(clip.id.isEmpty() || clip.parts.isEmpty()) {setStatus("所选记录已不存在"); return {};}
        allFiles=allFiles && clip.kind=="file";
        allText=allText && QStringList{"text","link","color"}.contains(clip.kind);
        texts.append(clip.text);
        for(const auto& part:clip.parts) for(auto it=part.cbegin();it!=part.cend();++it) {
            bytes+=it.value().size(); if(bytes>64*1024*1024) {setStatus("所选内容超过 64 MiB，请减少选择"); return {};}
            onlyPlain=onlyPlain && (it.key()=="text/plain" || it.key()=="public.utf8-plain-text");
        }
        combined.parts+=clip.parts;
    }
    combined.kind=allFiles?"file":allText?"text":"data";
    if(allText || allFiles) combined.text=texts.join("\n");
    if(allText && onlyPlain) {
        const auto text=combined.text.toUtf8();
        if(text.size()>64*1024*1024) {setStatus("所选内容超过 64 MiB，请减少选择"); return {};}
        combined.parts={{{"text/plain",text}}};
    }
    return combined;
}
bool HistoryModel::copyItems(const QStringList& ids,bool plain) {
    if(ids.size()==1) return copy(ids.first(),plain);
    if(!desktop || pastePending) {setStatus("剪贴板不可用或正在粘贴"); return false;}
    const auto clip=selectedClip(ids); if(clip.parts.isEmpty()) return false;
    if(!desktop->write(clip,plain)) {setStatus(desktop->lastError()); return false;}
    setStatus("已复制所选记录"); return true;
}
bool HistoryModel::pasteItems(const QStringList& ids,bool plain) {
    if(ids.size()==1) return paste(ids.first(),plain);
    if(destination=="clipboard") {const bool ok=copyItems(ids,plain || plainByDefault); if(ok) emit hideRequested(); return ok;}
    return beginPasteClip(selectedClip(ids),plain || plainByDefault);
}

bool HistoryModel::shareItems(const QStringList& ids,QWindow* window,const QRectF& anchor) {
    if(!desktop || !window || ids.isEmpty()) {setStatus("请选择要分享的记录"); return false;}
    auto clip=ids.size()==1?store.get(ids.first()):selectedClip(ids);
    if(clip.parts.isEmpty()) return false;
    if(!desktop->share(clip,window,anchor)) {setStatus(desktop->lastError()); return false;}
    return true;
}

bool HistoryModel::clearHistory() {
    if(pendingWrites) {setStatus("正在保存剪贴板，请稍后再清理"); return false;}
    const auto removed=store.clearUnpinned();
    if(removed<0) {setStatus(store.error()); return false;}
    deletedIds.clear(); emit undoChanged(); emit queueChanged(); refresh(true); setStatus(QString("已清理 %1 条历史记录，收藏内容已保留").arg(removed)); return true;
}

void HistoryModel::requestLinkPreview(const QString& id,const Clip& clip) {
    if(!linkPreviews || clip.kind!="link") return;
    if(previewRequests.size()>=4) {setStatus("链接预览请求过多，本次未生成预览"); return;}
    const QUrl url(clip.text.trimmed());
    if(!url.isValid() || !QStringList{"http","https"}.contains(url.scheme()) || url.host().isEmpty() || !url.userInfo().isEmpty()) {setStatus("链接预览不支持此网址"); return;}
    QNetworkRequest request(url); request.setTransferTimeout(5000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setMaximumRedirectsAllowed(3);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    request.setRawHeader("Accept","text/html");
    auto reply=previewNetwork.get(request); previewRequests.insert(reply);reply->setReadBufferSize(256*1024+1);
    QTimer::singleShot(8000,reply,[reply] {if(!reply->isFinished()) reply->abort();});
    auto bytes=std::make_shared<QByteArray>();
    connect(reply,&QIODevice::readyRead,this,[reply,bytes] {bytes->append(reply->readAll());if(bytes->size()>256*1024) {reply->setProperty("oversized",true);reply->abort();}});
    connect(reply,&QNetworkReply::finished,this,[this,reply,bytes,id,original=clip.title] {
        previewRequests.remove(reply);reply->deleteLater();
        if(!linkPreviews) return;
        if(reply->error()!=QNetworkReply::NoError) {setStatus(reply->property("oversized").toBool()?"链接预览超过 256 KiB 限制":"链接预览失败："+reply->errorString());return;}
        if(!reply->header(QNetworkRequest::ContentTypeHeader).toString().startsWith("text/html",Qt::CaseInsensitive)) return;
        static const QRegularExpression title("<title[^>]*>([\\s\\S]*?)</title>",QRegularExpression::CaseInsensitiveOption);
        const auto match=title.match(QString::fromUtf8(*bytes));
        const auto text=QTextDocumentFragment::fromHtml(match.captured(1)).toPlainText().simplified().left(200);
        const auto current=store.get(id);
        if(!text.isEmpty() && !current.id.isEmpty() && current.title==original) {
            if(!store.renameItem(id,text)) setStatus(store.error());else refresh(true);
        }
    });
}

void HistoryModel::updateRows(const QVector<Clip>& next) {
    QSet<QString> ids; for(const auto& clip:next) ids.insert(clip.id);
    for(int row=rows.size()-1;row>=0;--row) if(!ids.contains(rows[row].id)) {
        beginRemoveRows({},row,row);rows.removeAt(row);endRemoveRows();
    }
    // Refresh pages contain at most 100 rows; retain delegates and their decoded images.
    for(int row=0;row<next.size();++row) {
        int existing=row; while(existing<rows.size() && rows[existing].id!=next[row].id) ++existing;
        if(existing==rows.size()) {beginInsertRows({},row,row);rows.insert(row,next[row]);endInsertRows();}
        else {
            if(existing!=row) {beginMoveRows({},existing,existing,{},row);rows.move(existing,row);endMoveRows();}
            const auto& before=rows[row]; const auto& after=next[row]; QList<int> roles{Time};
            if(before.title!=after.title) roles.append(Title);
            if(before.text!=after.text) roles.append(Preview);
            if(before.kind!=after.kind) roles.append(Kind);
            if(before.source!=after.source) roles.append(Source);
            if(before.sourceId!=after.sourceId) roles.append(SourceId);
            if(before.pinned!=after.pinned) roles.append(Pinned);
            if(before.sizeBytes!=after.sizeBytes) roles.append(ItemSize);
            rows[row]=after; emit dataChanged(index(row),index(row),roles);
        }
    }
}

bool HistoryModel::moveToFront(const QString& id) {
    if(!store.moveToFront(id)) {setStatus("更新最近使用顺序失败："+store.error());return false;}
    refresh(true);return true;
}

bool HistoryModel::showPreview(const QString& id,QWindow* window,const QRectF& anchor,bool dark) {
    if(!desktop) return false;
    const auto clip=store.get(id);
    if(clip.id.isEmpty()) {setStatus("预览记录不存在或已删除");return false;}
    return desktop->showPreview(clip,window,anchor,dark,store.boards());
}

bool HistoryModel::editPreviewImage(const QString& id,bool dark) {
    return desktop && desktop->editPreviewImage(store.get(id),dark);
}

QVariantList HistoryModel::aiSources(const QStringList& ids) {
    const auto sources=store.aiSources(ids);if(sources.isEmpty()) setStatus(store.error());return sources;
}
bool HistoryModel::useAiResult(const QString& text,bool pasteResult) {
    if(text.trimmed().isEmpty() || text.toUtf8().size()>2*1024*1024) {setStatus("结果为空或超过 2 MiB，无法使用");return false;}
    Clip clip;clip.text=text;clip.kind="text";clip.source="ClipMind AI";clip.parts={{{"text/plain",text.toUtf8()}}};
    if(pasteResult && destination!="clipboard") return beginPasteClip(clip,true);
    if(!desktop || pastePending) {setStatus("剪贴板不可用或正在粘贴");return false;}
    if(!desktop->write(clip,true)) {setStatus(desktop->lastError());return false;}
    setStatus("已复制 AI 结果");return true;
}
