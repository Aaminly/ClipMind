#include "LocalModels.h"
#include <QDir>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStorageInfo>

QJsonArray LocalModels::bundledModels() {
    Q_INIT_RESOURCE(local_models);
    QFile file(":/models/local-models.json");
    if(!file.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).object()["models"].toArray();
}
LocalModels::LocalModels(const QString& path,const QJsonArray& manifest,QObject* parent):QObject(parent),directory(path) {
    QSet<QString> roles;
    for(const auto& item:manifest) {
        const auto spec=item.toObject();
        Model model{spec["role"].toString(),spec["sha256"].toString(),QUrl(spec["downloadUrl"].toString()),spec["bytes"].toInteger()};
        const bool secure=model.url.scheme()=="https" || (model.url.scheme()=="http" && QHostAddress(model.url.host()).isLoopback());
        if((model.role!="generation" && model.role!="embedding") || roles.contains(model.role) || model.bytes<=0 ||
           !QRegularExpression("^[a-f0-9]{64}$").match(model.sha256).hasMatch() || !secure || model.url.host().isEmpty()) {
            problem="模型下载配置无效";return;
        }
        roles.insert(model.role);models.append(model);totalBytes+=model.bytes;
    }
    if(models.size()!=2 || directory.isEmpty()) {problem="模型下载配置无效";return;}
    valid=true;complete=true;
    for(const auto& model:models) complete=complete && installed(model);
    percent=complete?100:0;
}
LocalModels::~LocalModels() {if(downloading) cancel();}
QString LocalModels::filePath(const QString& role) const {
    for(const auto& model:models) if(model.role==role) return directory+"/"+role+"-"+model.sha256+".gguf";
    return {};
}
bool LocalModels::installed(const Model& model) const {
    // Only checksum-verified downloads are committed under these versioned names.
    // Stat the files on startup instead of reading 2.47 GB on the UI thread.
    const QFileInfo file(filePath(model.role));
    return file.isFile() && file.size()==model.bytes;
}
bool LocalModels::roleReady(const QString& role) const {
    for(const auto& model:models) if(model.role==role) return installed(model);
    return false;
}
bool LocalModels::start() {
    if(!valid || downloading) return false;
    if(complete) return true;
    problem.clear();
    if(!QDir().mkpath(directory)) {stop("无法创建模型目录，请检查磁盘权限");return false;}
    completedBytes=0;index=0;receivedBytes=0;
    for(const auto& model:models) if(installed(model)) completedBytes+=model.bytes;
    const QStorageInfo storage(directory);
    if(storage.isValid() && storage.bytesAvailable()<totalBytes-completedBytes) {stop("磁盘空间不足，请腾出空间后重试");return false;}
    percent=int(completedBytes*100/totalBytes);downloading=true;next();return true;
}
void LocalModels::next() {
    while(index<models.size() && installed(models[index])) ++index;
    if(index==models.size()) {
        complete=true;downloading=false;percent=100;message="模型已下载，可离线使用本地 AI";emit changed();return;
    }
    const auto& model=models[index];receivedBytes=0;hash.reset();
    output=std::make_unique<QSaveFile>(filePath(model.role));
    if(!output->open(QIODevice::WriteOnly)) {stop("无法写入模型文件，请检查磁盘空间和权限");return;}
    output->setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner);
    message=QString("正在下载%1模型（%2 / 2）").arg(model.role=="generation"?"整理与生成":"语义检索").arg(index+1);
    QNetworkRequest request(model.url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setRawHeader("Accept-Encoding","identity");request.setTransferTimeout(30000);
    reply=network.get(request);reply->setReadBufferSize(512*1024);
    connect(reply,&QNetworkReply::readyRead,this,&LocalModels::receive);
    connect(reply,&QNetworkReply::finished,this,[this] {
        receive();if(!reply) return;
        const int code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if(reply->error()!=QNetworkReply::NoError || code!=200) {stop(QString("下载失败（HTTP %1），请检查网络后重试").arg(code));return;}
        const auto& model=models[index];
        if(receivedBytes!=model.bytes || hash.result().toHex()!=model.sha256.toLatin1()) {stop("模型完整性校验失败，请重新下载");return;}
        if(!output->commit()) {stop("模型保存失败，请检查磁盘空间后重试");return;}
        output.reset();reply->deleteLater();reply=nullptr;
        completedBytes+=receivedBytes;++index;next();
    });
    emit changed();
}
void LocalModels::receive() {
    if(!reply || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=200) return;
    const auto expected=models[index].bytes;
    if(reply->header(QNetworkRequest::ContentLengthHeader).toLongLong()>expected) {stop("模型文件大小不符，请重试");return;}
    while(reply && reply->bytesAvailable()>0) {
        const auto chunk=reply->read(256*1024);
        if(chunk.isEmpty()) break;
        if(receivedBytes+chunk.size()>expected) {stop("模型文件大小不符，请重试");return;}
        if(output->write(chunk)!=chunk.size()) {stop("模型写入失败，请检查磁盘空间后重试");return;}
        hash.addData(chunk);receivedBytes+=chunk.size();
        const int nextPercent=qMin(99,int((completedBytes+receivedBytes)*100/totalBytes));
        if(nextPercent!=percent) {percent=nextPercent;emit changed();}
    }
}
void LocalModels::stop(const QString& error) {
    if(reply) {reply->disconnect(this);reply->abort();reply->deleteLater();reply=nullptr;}
    if(output) {output->cancelWriting();output.reset();}
    downloading=false;problem=error;message=error.isEmpty()?"已取消下载；已完成的模型会保留":"下载未完成";
    emit changed();
}
void LocalModels::cancel() {if(downloading) stop({});}
