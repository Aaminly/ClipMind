#include "AppSettings.h"
#include <QKeySequence>
static const QVariantMap defaults={
    {"icloudSync",false},{"icloudScope","all"},
    {"shortcut","Ctrl+Alt+V"},{"stackShortcut","Ctrl+Alt+N"},{"nextBoardShortcut","Ctrl+Right"},{"previousBoardShortcut","Ctrl+Left"},{"quickPasteModifier",int(Qt::ControlModifier)},{"plainModifier",int(Qt::ShiftModifier)},{"theme","system"},{"keepDays",0},{"capturePaused",false},{"plainText",false},
    {"showDuringSharing",false},{"ignoreConfidential",true},{"ignoreTransient",true},{"linkPreviews",false},{"launchAtLogin",false},{"backgroundCapture",true},{"soundEnabled",false},{"destination","application"},{"excludedApps",QStringList{}},{"pauseUntil",qint64(0)},{"mcpAccess","disabled"},{"semanticHistory",true}
};
static bool valid(const QString& key,const QVariant& value) {
    if(!defaults.contains(key)) return false;
    if(key=="icloudScope") return value.metaType().id()==QMetaType::QString && QStringList{"all","favorites"}.contains(value.toString());
    if(key=="mcpAccess") return value.metaType().id()==QMetaType::QString && QStringList{"disabled","read","write"}.contains(value.toString());
    if(key.endsWith("Shortcut") || key=="shortcut") return value.metaType().id()==QMetaType::QString && value.toString().size()<=64;
    if(key=="quickPasteModifier" || key=="plainModifier") return QList<int>{int(Qt::ControlModifier),int(Qt::AltModifier),int(Qt::MetaModifier),int(Qt::ShiftModifier)}.contains(value.toInt());
    if(key=="theme") return QStringList{"system","light","dark"}.contains(value.toString());
    if(key=="destination") return QStringList{"application","clipboard"}.contains(value.toString());
    if(key=="keepDays") return value.metaType().id()!=QMetaType::QString && QList<int>{0,1,7,30,90,365}.contains(value.toInt()) && value.toDouble()==value.toInt();
    if(key=="excludedApps") {
        if(value.metaType().id()!=QMetaType::QStringList && value.metaType().id()!=QMetaType::QVariantList) return false;
        const auto apps=value.toStringList(); if(apps.size()>200) return false;
        for(const auto& app:apps) if(app.trimmed().isEmpty() || app.size()>256) return false;
        return true;
    }
    if(key=="pauseUntil") return value.metaType().id()!=QMetaType::QString && value.toLongLong()>=0;
    return value.metaType().id()==QMetaType::Bool;
}
AppSettings::AppSettings(const QString& path,QObject* parent):QObject(parent),settingsPath(path),current(defaults) {
    QSettings settings(path,QSettings::IniFormat);
    for(auto it=defaults.cbegin();it!=defaults.cend();++it) {
        auto value=settings.value(it.key(),it.value());
        // INI values reload as strings; convert only persisted values to their declared type.
        value.convert(it.value().metaType());
        if(valid(it.key(),value)) current[it.key()]=value;
    }
}
bool AppSettings::setValue(const QString& key,const QVariant& value) {return setValues({{key,value}});}
bool AppSettings::setValues(const QVariantMap& values) {
    auto next=current;
    for(auto it=values.cbegin();it!=values.cend();++it) {
        if(!valid(it.key(),it.value())) {message="设置值无效"; emit changed(); return false;}
        auto normalized=it.value(); normalized.convert(defaults.value(it.key()).metaType()); next[it.key()]=normalized;
    }
    QSettings settings(settingsPath,QSettings::IniFormat);
    for(auto it=values.cbegin();it!=values.cend();++it) settings.setValue(it.key(),next.value(it.key()));
    settings.sync();
    if(settings.status()!=QSettings::NoError) {message="设置保存失败"; emit changed(); return false;}
    message.clear(); current=next; emit changed(); return true;
}
QVariantMap AppSettings::shortcutDefaults() const {
    QVariantMap values;
    for(const auto& name:QStringList{"shortcut","stackShortcut","nextBoardShortcut","previousBoardShortcut","quickPasteModifier","plainModifier"}) values[name]=defaults.value(name);
    return values;
}

QString AppSettings::keySequence(int key,int modifiers) const {
    if(key==Qt::Key_unknown || key==Qt::Key_Shift || key==Qt::Key_Control || key==Qt::Key_Meta || key==Qt::Key_Alt || key==Qt::Key_AltGr) return {};
    return QKeySequence(QKeyCombination(Qt::KeyboardModifiers(modifiers)&(Qt::ShiftModifier|Qt::ControlModifier|Qt::AltModifier|Qt::MetaModifier),Qt::Key(key))).toString(QKeySequence::PortableText);
}
QString AppSettings::shortcutLabel(const QString& sequence) const {return sequence.isEmpty() ? QStringLiteral("未设置") : QKeySequence(sequence,QKeySequence::PortableText).toString(QKeySequence::NativeText);}
QString AppSettings::validateShortcut(const QString& sequence) {
    if(sequence.isEmpty()) return {};
    QKeySequence parsed(sequence,QKeySequence::PortableText);
    if(parsed.count()!=1 || parsed[0].key()==Qt::Key_unknown) return "请按下一个有效的组合键";
    auto key=parsed[0].key();
    if(!parsed[0].keyboardModifiers() && !(key>=Qt::Key_F1 && key<=Qt::Key_F20)) return "请同时按住 Command、Control、Option 或 Shift 等修饰键";
    const QList<QPair<QKeySequence::StandardKey,QString>> menus={{QKeySequence::Copy,"复制"},{QKeySequence::Paste,"粘贴"},{QKeySequence::Cut,"剪切"},{QKeySequence::SelectAll,"全选"},{QKeySequence::Undo,"撤销"},{QKeySequence::Redo,"重做"},{QKeySequence::Find,"查找"},{QKeySequence::New,"新建"},{QKeySequence::Quit,"退出"},{QKeySequence::Close,"关闭"},{QKeySequence::Preferences,"设置"}};
    for(const auto& item:menus) if(QKeySequence::keyBindings(item.first).contains(parsed)) return QString("该快捷键已用于菜单“%1”，原快捷键保持不变").arg(item.second);
    return {};
}
static QString conflictIn(const QVariantMap& values,const QString& sequence,const QString& setting) {
    if(auto message=AppSettings::validateShortcut(sequence); !message.isEmpty()) return message;
    if(sequence.isEmpty()) return {};
    const QKeySequence parsed(sequence);
    if(parsed==QKeySequence("Ctrl+Shift+V")) return "该快捷键已用于粘贴为纯文本";
    const auto key=parsed[0].key(); const auto mods=parsed[0].keyboardModifiers();
    if(key>=Qt::Key_1 && key<=Qt::Key_9 && (int(mods)&values.value("quickPasteModifier").toInt())) return "该快捷键已用于快速粘贴";
    for(const auto& name:QStringList{"shortcut","stackShortcut","nextBoardShortcut","previousBoardShortcut"})
        if(name!=setting && QKeySequence(values.value(name).toString())==parsed) return "该快捷键已用于另一个操作，原快捷键保持不变";
    return {};
}
QString AppSettings::shortcutConflict(const QString& sequence,const QString& setting) const {return conflictIn(current,sequence,setting);}
QString AppSettings::shortcutSettingsConflict(const QVariantMap& changes) const {
    auto next=current;
    for(auto it=changes.cbegin();it!=changes.cend();++it) next[it.key()]=it.value();
    if(next.value("quickPasteModifier")==next.value("plainModifier")) return "快速粘贴和纯文本模式需要不同的修饰键";
    for(const auto& name:QStringList{"shortcut","stackShortcut","nextBoardShortcut","previousBoardShortcut"}) {
        auto error=conflictIn(next,next.value(name).toString(),name); if(!error.isEmpty()) return error;
    }
    return {};
}
