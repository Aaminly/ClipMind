#pragma once
#include "HistoryStore.h"
#include <QAbstractListModel>
#include <QUrl>
#include <QThreadPool>
#include <QWindow>
#include <QNetworkAccessManager>
#include <QNetworkReply>
class DesktopBridge;
class HistoryModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QStringList draggedIds READ draggedIds NOTIFY draggingChanged)
    Q_PROPERTY(QVariantList boards READ boards NOTIFY boardsChanged)
    Q_PROPERTY(QString boardId READ boardId WRITE setBoardId NOTIFY filterChanged)
    Q_PROPERTY(bool stackRecording READ stackRecording WRITE setStackRecording NOTIFY queueChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool recognizing READ recognizing NOTIFY recognizingChanged)
    Q_PROPERTY(QString kindFilter READ kindFilter WRITE setKindFilter NOTIFY filterChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY filterChanged)
    Q_PROPERTY(bool pinnedOnly READ pinnedOnly WRITE setPinnedOnly NOTIFY filterChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(int total READ total NOTIFY totalChanged)
    Q_PROPERTY(int queueCount READ queueCount NOTIFY queueChanged)
public:
    enum Role { Id=Qt::UserRole+1, Title, Preview, Source, Kind, Time, Pinned, SourceId, ImageVersion, ImageDimensions, ItemSize };
    HistoryModel(const QString& path, DesktopBridge* desktop, QObject* parent=nullptr);
    ~HistoryModel() override;
    int pendingCaptures() const {return pendingWrites;}
    int rowCount(const QModelIndex& parent={}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int,QByteArray> roleNames() const override;
    void setImageDimensions(const QString& id,const QSize& size,int revision=0);
    void setItemSize(const QString& id,const QString& size,int revision=0);
    bool canFetchMore(const QModelIndex& parent) const override;
    void fetchMore(const QModelIndex& parent) override;
    bool stackRecording() const {return recordingStack;}
    void setStackRecording(bool value);
    bool loading() const {return searchBusy;}
    bool recognizing() const {return ocrBusy;}
    Q_INVOKABLE void recognizeText(const QString& id);
    QStringList draggedIds() const { return draggingIds; }
    Q_INVOKABLE bool importDropToBoard(const QString& text,const QList<QUrl>& urls,const QString& html,const QString& board);
    Clip selectedClip(const QStringList& ids);
    Q_INVOKABLE void startDragItems(const QStringList& ids,QWindow* window=nullptr);
    Q_INVOKABLE bool shareItems(const QStringList& ids,QWindow* window,const QRectF& anchor);
    Q_INVOKABLE bool copyItems(const QStringList& ids,bool plain=false);
    Q_INVOKABLE bool pasteItems(const QStringList& ids,bool plain=false);
    Q_INVOKABLE bool importDrop(const QString& text,const QList<QUrl>& urls,const QString& html = {});
    QString kindFilter() const {return activeKind;}
    void setKindFilter(const QString& kind);
    QVariantList boards() const { return store.boards(); }
    QString boardId() const { return activeBoard; }
    void setBoardId(const QString& id);
    bool canUndo() const { return !deletedIds.isEmpty(); }
    Q_INVOKABLE QString createBoard(const QString& name,const QString& color);
    Q_INVOKABLE bool renameBoard(const QString& id,const QString& name,const QString& color);
    Q_INVOKABLE bool deleteBoard(const QString& id);
    Q_INVOKABLE bool moveItemsToBoard(const QStringList& ids,const QString& board);
    Q_INVOKABLE bool moveToBoard(const QString& id,const QString& board);
    Q_INVOKABLE bool renameItem(const QString& id,const QString& title);
    Q_INVOKABLE bool editText(const QString& id,const QString& text,const QString& html = {});
    Q_INVOKABLE bool undoDelete();
    Q_INVOKABLE bool exportFile(const QUrl& url);
    Q_INVOKABLE bool importFile(const QUrl& url);
    QString query() const { return filter; }
    bool pinnedOnly() const { return pins; }
    bool paused() const { return stopped; }
    QString status() const { return message; }
    int total() const { return store.count(); }
    int queueCount() const { return store.queueItems().size(); }
    void setQuery(const QString& value);
    void setPinnedOnly(bool value);
    void setPaused(bool value);
    void capture(const Clip& clip);
    void setStatus(const QString& value);
    void applyPreferences(const QVariantMap& values);
    Q_INVOKABLE void refresh(bool contentChanged=false);
    Q_INVOKABLE void appendSemanticResults(const QString& query,const QString& board,const QString& kind,bool pinned,const QVariantList& hits);
    void refreshFromSync(const QStringList& ids,bool boardsChanged);
    bool moveToFront(const QString& id);
    Q_INVOKABLE QString kindAt(int index) const;
    Q_INVOKABLE QString idAt(int index) const;
    Q_INVOKABLE QString editorHtml(const QString& id);
    Q_INVOKABLE bool editPreviewImage(const QString& id,bool dark);
    Q_INVOKABLE bool showPreview(const QString& id,QWindow* window,const QRectF& anchor,bool dark);
    Q_INVOKABLE QString fullText(const QString& id);
    Q_INVOKABLE QString itemSizeText(const QString& id);
    Q_INVOKABLE QVariantList aiSources(const QStringList& ids);
    Q_INVOKABLE bool useAiResult(const QString& text,bool paste);
    Q_INVOKABLE bool createText(const QString& text,const QString& html = {});
    Q_INVOKABLE bool togglePin(const QString& id);
    Q_INVOKABLE bool clearHistory();
    Q_INVOKABLE bool removeItems(const QStringList& ids);
    Q_INVOKABLE bool reorderBoards(const QStringList& ids);
    Q_INVOKABLE bool removeItem(const QString& id);
    Q_INVOKABLE bool copy(const QString& id, bool plain=false);
    Q_INVOKABLE bool paste(const QString& id, bool plain=false);
    Q_INVOKABLE void enqueue(const QString& id);
    Q_INVOKABLE void reverseQueue();
    Q_INVOKABLE void clearQueue();
    Q_INVOKABLE bool pasteNext();
    Q_INVOKABLE QString detail(const QString& id);
signals:
    void contentsChanged();
    void semanticResultsAdded();
    void itemCaptured();
    void pasteFinished(bool sent);
    void draggingChanged();
    void loadingChanged();
    void recognizingChanged(); void recognized(const QString& text);
    void boardsChanged(); void undoChanged();
    void filterChanged(); void pausedChanged(); void statusChanged(); void totalChanged();
    void queueChanged(); void hideRequested();
private:
    void requestLinkPreview(const QString& id,const Clip& clip);
    QHash<QString,int> imageVersions;
    QHash<QString,QSize> imageDimensions;
    QHash<QString,QString> itemSizes;
    QNetworkAccessManager previewNetwork;
    QSet<QNetworkReply*> previewRequests;
    bool linkPreviews=false;
    QStringList draggingIds;
    bool recordingStack=false;
    void clearDisplayedRows();
    void updateRows(const QVector<Clip>& next);
    void searchPage(int offset);
    void applySemanticResults();
    QVariantList semanticHits;
    quint64 searchRevision=0;
    bool searchBusy=false, searchPending=false;
    bool beginPasteClip(const Clip& clip,bool plain,const QString& queueId={});
    bool beginPaste(const QString& id, bool plain, bool queued);
    HistoryStore store;
    QThreadPool capturePool;
    int pendingWrites=0;
    qint64 pendingBytes=0;
    DesktopBridge* desktop;
    QVector<Clip> rows;
    QString filter, message, activeBoard, activeKind;
    QVector<QStringList> deletedIds;
    QString destination="application";
    bool plainByDefault=false, ocrBusy=false;
    bool pins=false, stopped=false, more=false, pastePending=false;
};
