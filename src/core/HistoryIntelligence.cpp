#include "HistoryIntelligence.h"
#include "LocalModels.h"
#include "SemanticStore.h"
#include <QtConcurrent>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <cmath>

HistoryIntelligence::HistoryIntelligence(QString path,QString helper,LocalModels* downloads,QObject* parent)
    :QObject(parent),database(std::move(path)),executable(std::move(helper)),models(downloads) {
    startup.start();
    debounce.setSingleShot(true);debounce.setInterval(350);
    background.setSingleShot(true);deadline.setSingleShot(true);deadline.setInterval(120000);
    connect(&debounce,&QTimer::timeout,this,[this]{queryDue=true;runQuery();});
    connect(&background,&QTimer::timeout,this,&HistoryIntelligence::runBackground);
    connect(&deadline,&QTimer::timeout,this,[this]{fail("本地语义处理超时，已停止");});
    connect(&process,&QProcess::started,this,[this]{process.write(request);process.closeWriteChannel();request.clear();});
    connect(&process,&QProcess::readyReadStandardOutput,this,[this]{
        output+=process.readAllStandardOutput();
        if(output.size()>1024*1024) fail("本地模型响应超过限制");
    });
    connect(&process,&QProcess::readyReadStandardError,this,[this]{process.readAllStandardError();});
    connect(&process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){if(e==QProcess::FailedToStart) fail("本地模型运行程序无法启动");});
    connect(&process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,&HistoryIntelligence::processFinished);
    connect(&watcher,&QFutureWatcher<QVariantMap>::finished,this,&HistoryIntelligence::databaseFinished);
    connect(models,&LocalModels::changed,this,[this,ready=models->roleReady("embedding")]() mutable {
        const bool nowReady=models->roleReady("embedding");
        if(ready==nowReady) return;
        ready=nowReady;
        if(!ready) {cancel();available();return;}
        if(ready) {schedule(3000);if(visible&&!context.query.trimmed().isEmpty()) {querying=active&&!paused&&models->roleReady("embedding");debounce.start();}}
        emit changed();
    });
    if(available()) schedule(3000);
}
HistoryIntelligence::~HistoryIntelligence() {
    cancelled->store(true);process.disconnect(this);process.kill();
    if(process.state()!=QProcess::NotRunning) process.waitForFinished(3000);
    watcher.waitForFinished();
}
void HistoryIntelligence::cancel() {
    if(job==Validate) validationDue=true;
    ++revision;cancelled->store(true);debounce.stop();background.stop();deadline.stop();
    queryDue=false;querying=false;
    if(process.state()!=QProcess::NotRunning) process.kill();
    else if(!watcher.isRunning()) job=Idle;
}
bool HistoryIntelligence::available() {
    if(!active) message="后台语义分析已关闭";
    else if(paused) message="后台语义分析已暂停";
    else if(!models->roleReady("embedding")) message="语义检索需要下载本地模型";
    else if(!QFileInfo::exists(executable)) message="本地模型运行程序缺失";
    else return true;
    querying=false;emit changed();return false;
}
void HistoryIntelligence::schedule(int delay) {if(active&&!paused&&models->roleReady("embedding")) background.start(qMax(delay,int(3000-startup.elapsed())));}
void HistoryIntelligence::setEnabled(bool value) {
    if(active==value) return;active=value;cancel();suggestions.clear();cachedRelated.clear();relatedDirty=true;validationDue=false;
    if(available()) {schedule();if(visible&&!context.query.trimmed().isEmpty()) {querying=active&&!paused&&models->roleReady("embedding");debounce.start();}}emit changed();
}
void HistoryIntelligence::setSuspended(bool value) {
    if(paused==value) return;paused=value;cancel();
    if(available()) {schedule();if(visible&&!context.query.trimmed().isEmpty()) {querying=active&&!paused&&models->roleReady("embedding");debounce.start();}}emit changed();
}
void HistoryIntelligence::setPanelVisible(bool value) {
    if(visible==value) return;visible=value;
    if(!visible) {cancel();schedule();}
    else {suggestions=cachedRelated;if(!context.query.trimmed().isEmpty()) {querying=active&&!paused&&models->roleReady("embedding");debounce.start();}}
    emit changed();
}
void HistoryIntelligence::setContext(QString query,QString board,QString kind,bool pinned) {
    if(context.query==query&&context.board==board&&context.kind==kind&&context.pinned==pinned) return;
    const bool filtersChanged=context.board!=board||context.kind!=kind||context.pinned!=pinned;
    cancel();context={query,board,kind,pinned};
    if(filtersChanged) {relatedDirty=true;validationDue=!suggestions.isEmpty()||!cachedRelated.isEmpty();if(validationDue) validateRelated();}
    if(visible&&!query.trimmed().isEmpty()) {querying=active&&!paused&&models->roleReady("embedding");debounce.start();}else schedule();emit changed();
}
void HistoryIntelligence::historyChanged() {
    cancel();relatedDirty=true;validationDue=!suggestions.isEmpty()||!cachedRelated.isEmpty();if(validationDue) validateRelated();
    if(visible&&!context.query.trimmed().isEmpty()) {querying=active&&!paused&&models->roleReady("embedding");debounce.start();}schedule();emit changed();
}
void HistoryIntelligence::fail(const QString& error) {cancel();message=error;emit changed();}
void HistoryIntelligence::runQuery() {
    if(!visible||context.query.trimmed().isEmpty()||!available()) {queryDue=false;return;}
    if(validationDue) {validateRelated();return;}
    if(job!=Idle||watcher.isRunning()||process.state()!=QProcess::NotRunning) return;
    queryDue=false;querying=true;snapshot=context;jobRevision=revision;
    if(snapshot.query.size()>2000) {fail("语义搜索请输入不超过 2000 字");return;}
    message="正在本机理解搜索内容…";
    embed({"Instruct: Given a question, retrieve relevant clipboard passages\nQuery: "+snapshot.query.trimmed()},QueryEmbedding);
}
void HistoryIntelligence::runBackground() {
    if(validationDue) {validateRelated();return;}
    if(!available()) return;
    if(queryDue) {runQuery();return;}
    if(debounce.isActive()||job!=Idle||watcher.isRunning()||process.state()!=QProcess::NotRunning) return;
    if(relatedDirty&&!visible) {runRelated();return;}
    job=Pending;jobRevision=revision;cancelled=std::make_shared<std::atomic_bool>(false);
    const auto path=database;
    watcher.setFuture(QtConcurrent::run([path]{SemanticStore db(path);auto batch=db.pending(8);return QVariantMap{{"chunks",batch},{"progress",db.progress()},{"error",db.error()}};}));
}
void HistoryIntelligence::runRelated() {
    job=Related;jobRevision=revision;snapshot=context;cancelled=std::make_shared<std::atomic_bool>(false);
    const auto path=database;const auto ctx=snapshot;const auto stop=cancelled;
    watcher.setFuture(QtConcurrent::run([path,ctx,stop]{SemanticStore db(path);auto hits=db.related(db.latestTextId(),ctx.board,ctx.kind,ctx.pinned,3,stop);return QVariantMap{{"hits",hits},{"error",db.error()}};}));
}
void HistoryIntelligence::validateRelated() {
    if(job!=Idle||watcher.isRunning()||process.state()!=QProcess::NotRunning) return;
    validationDue=false;
    if(suggestions.isEmpty()&&cachedRelated.isEmpty()) return;
    job=Validate;jobRevision=revision;
    const auto path=database;const auto ctx=context;const auto shown=visible?suggestions:cachedRelated,cache=cachedRelated;
    watcher.setFuture(QtConcurrent::run([path,ctx,shown,cache]{
        SemanticStore db(path);const auto current=db.current(shown,ctx.board,ctx.kind,ctx.pinned);
        if(!db.error().isEmpty()) return QVariantMap{{"error",db.error()}};
        const auto cached=db.current(cache,ctx.board,ctx.kind,ctx.pinned);
        return QVariantMap{{"shown",current},{"cache",cached},{"error",db.error()}};
    }));
}
void HistoryIntelligence::embed(const QStringList& texts,Job next) {
    job=next;jobRevision=revision;output.clear();
    request=QJsonDocument(QJsonObject{{"operation","embed"},{"texts",QJsonArray::fromStringList(texts)}}).toJson(QJsonDocument::Compact);
    process.setProgram(executable);process.setArguments({"--model",models->filePath("embedding")});process.start();deadline.start();emit changed();
}
void HistoryIntelligence::processFinished(int code,QProcess::ExitStatus state) {
    deadline.stop();output+=process.readAllStandardOutput();
    if(jobRevision!=revision) {job=Idle;if(validationDue) validateRelated();else if(queryDue) runQuery();return;}
    QJsonParseError parseError;const auto response=QJsonDocument::fromJson(output,&parseError).object();
    if(output.size()>1024*1024||code||state!=QProcess::NormalExit||parseError.error!=QJsonParseError::NoError||response.contains("error")) {
        fail(response.value("error").toString("本地语义模型处理失败"));return;
    }
    const auto vectors=response.value("embeddings").toArray();
    if(vectors.size()!=(job==IndexEmbedding?chunks.size():1)) {fail("语义模型返回的向量数量不匹配");return;}
    QVariantList parsed;
    for(const auto& value:vectors) {
        QVariantList vector;double norm=0;
        for(const auto& n:value.toArray()) {double x=n.toDouble(qQNaN());if(!std::isfinite(x)) {fail("语义模型返回了无效向量");return;}vector.append(x);norm+=x*x;}
        if(vector.isEmpty()||vector.size()>8192||!std::isfinite(norm)||norm<=0) {fail("语义模型返回了无效向量");return;}
        for(auto& x:vector) x=x.toDouble()/std::sqrt(norm);parsed.append(QVariant(vector));
    }
    const auto path=database;cancelled=std::make_shared<std::atomic_bool>(false);const auto stop=cancelled;
    if(job==IndexEmbedding) {
        const auto batch=chunks;job=Save;
        watcher.setFuture(QtConcurrent::run([path,batch,parsed,stop]{SemanticStore db(path);if(!stop->load()) db.put(batch,parsed);return QVariantMap{{"error",db.error()}};}));
    } else {
        const auto ctx=snapshot;const auto vector=parsed.first().toList();job=Scan;
        watcher.setFuture(QtConcurrent::run([path,ctx,vector,stop]{SemanticStore db(path);auto hits=db.search(vector,ctx.board,ctx.kind,ctx.pinned,{},12,stop);return QVariantMap{{"hits",hits},{"error",db.error()}};}));
    }
}
void HistoryIntelligence::databaseFinished() {
    const auto completed=job;job=Idle;
    if(jobRevision!=revision) {if(validationDue) validateRelated();else if(queryDue) runQuery();else schedule();return;}
    const auto result=watcher.result();const auto error=result.value("error").toString();
    if(!error.isEmpty()) {fail(error);return;}
    if(completed==Pending) {
        chunks=result.value("chunks").toList();const auto progress=result.value("progress").toMap();
        message=QString("本地语义索引 %1 / %2").arg(progress.value("indexed").toInt()).arg(progress.value("total").toInt());
        if(chunks.isEmpty()) {emit changed();return;}
        QStringList texts;for(const auto& chunk:chunks) texts.append(chunk.toMap().value("text").toString());
        embed(texts,IndexEmbedding);return;
    }
    if(completed==Validate) {suggestions=result.value("shown").toList();cachedRelated=result.value("cache").toList();}
    else if(completed==Scan) {
        QVariantList hits;for(const auto& item:result.value("hits").toList()) if(item.toMap().value("score").toDouble()>=.45) hits.append(item);
        querying=false;message=hits.isEmpty()?"没有足够相关的语义结果":"已补充本地语义结果";
        emit resultsReady(snapshot.query,snapshot.board,snapshot.kind,snapshot.pinned,hits);
    } else if(completed==Related) {
        cachedRelated.clear();for(const auto& item:result.value("hits").toList()) if(item.toMap().value("score").toDouble()>=.60) cachedRelated.append(item);
        relatedDirty=false;
    } else if(completed==Save) relatedDirty=true;
    emit changed();if(queryDue) runQuery();else schedule();
}
