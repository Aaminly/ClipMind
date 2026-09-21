import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs

Window {
    id: root
    objectName: "wikiWindow"
    title: "ClipMind · 本地 Wiki"
    width: 980; height: 720; minimumWidth: 860; minimumHeight: 620
    property bool dark: false
    property bool dirty: false
    property bool syncing: false
    property bool edited: false
    property bool preferenceDirty: false
    property bool discardOnIdle: false
    property var versions: []
    readonly property color ink: dark ? "#e3e3e5" : "#25272b"
    readonly property color muted: dark ? "#a3a5aa" : "#686d77"
    readonly property color field: dark ? "#202224" : "#ffffff"
    color: dark ? "#2b2d30" : "#f5f5f7"
    function reveal() {show();raise();requestActivate();if(desktop) desktop.keepWindowOnScreen(root)}
    function syncDraft() {
        syncing=true;topic.text=localWiki.draft.title || "";body.text=localWiki.draft.body || "";
        syncing=false;edited=false;dirty=localWiki.draft.unsaved===true;
        versions=localWiki.draft.id ? localWiki.revisions(localWiki.draft.id) : []
    }
    onClosing: function(close) {
        if(dirty || preferenceDirty) {close.accepted=false;discardDialog.open()}
        else localWiki.cancel()
    }
    Connections {
        target: localWiki
        function onDraftChanged() {root.syncDraft()}
        function onChanged() {if(root.discardOnIdle && !localWiki.busy) {root.discardOnIdle=false;localWiki.discard()}}
    }
    Dialogs.MessageDialog {
        id: discardDialog; parentWindow: root; modality: Qt.ApplicationModal
        title: "放弃未保存的编辑？"; text: title
        informativeText: "已保存的知识页面和来源不会改变。"
        buttons: Dialogs.MessageDialog.Ok | Dialogs.MessageDialog.Cancel
        onAccepted: {
            root.discardOnIdle=true;root.dirty=false;preferencesEditor.text=localWiki.preferences;root.preferenceDirty=false;
            localWiki.cancel();if(!localWiki.busy) {root.discardOnIdle=false;localWiki.discard()}root.close()
        }
    }
    Dialogs.MessageDialog {
        id: deleteDialog; parentWindow: root; modality: Qt.ApplicationModal
        title: "删除此知识页及其版本？"; text: title
        informativeText: "不影响原始剪贴板记录。仅由此页引用的知识来源和索引也会移除。"
        buttons: Dialogs.MessageDialog.Ok | Dialogs.MessageDialog.Cancel
        onAccepted: localWiki.removePage(localWiki.draft.id)
    }
    component Editor: Basic.TextArea {
        color: root.ink; selectByMouse: true; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
        font.family: Qt.platform.os==="osx" ? "PingFang SC" : "Segoe UI"
        font.pixelSize: 13; padding: 12
        background: Rectangle {color: root.field;radius: 8;border.width: parent.activeFocus?1:0;border.color: root.dark?"#65aaff":"#0059d0"}
    }
    RowLayout {
        anchors.fill: parent; anchors.margins: 20; spacing: 20
        ColumnLayout {
            Layout.preferredWidth: 210; Layout.fillHeight: true; spacing: 12
            Label {text:"个人 Wiki";font.pixelSize:20;font.weight:Font.DemiBold;color:root.ink}
            Label {text:"仅整理你主动收录的资料";font.pixelSize:11;color:root.muted}
            ListView {
                id: pages; objectName:"wikiPages"
                Layout.fillWidth:true;Layout.fillHeight:true;clip:true;spacing:4
                model: localWiki.pages
                delegate: ItemDelegate {
                    required property var modelData
                    width: pages.width; text:modelData.title
                    enabled: !localWiki.busy && !root.dirty
                    highlighted: localWiki.draft.id===modelData.id
                    onClicked: localWiki.loadPage(modelData.id)
                    contentItem: Text {text:parent.text;color:root.ink;font.pixelSize:13;elide:Text.ElideRight;verticalAlignment:Text.AlignVCenter}
                    background: Rectangle {radius:6;color:parent.highlighted?(root.dark?"#414957":"#dce5f4"):"transparent"}
                }
                Label {visible:pages.count===0;anchors.fill:parent;text:"在剪贴板记录的右键菜单中\n选择“加入本地 Wiki…”开始。";wrapMode:Text.Wrap;font.pixelSize:12;color:root.muted}
            }
            NativeActionButton {text:"新草稿";enabled:!localWiki.busy && !root.dirty;onClicked:localWiki.discard()}
            Label {text:"偏好记忆 · 仅存本机";font.weight:Font.DemiBold;color:root.ink;font.pixelSize:12}
            ScrollView {
                contentWidth:availableWidth;ScrollBar.horizontal.policy:ScrollBar.AlwaysOff
                Layout.fillWidth:true;Layout.preferredHeight:125;clip:true
                Editor {id:preferencesEditor;objectName:"wikiPreferences";Component.onCompleted:text=localWiki.preferences;onTextChanged:root.preferenceDirty=text!==localWiki.preferences;placeholderText:"例如：优先用中文回答；代码示例使用 TypeScript；结论先于解释。";Accessible.name:"Wiki 整理偏好"}
            }
            NativeActionButton {text:"保存偏好";enabled:!localWiki.busy;onClicked:if(localWiki.savePreferences(preferencesEditor.text)) root.preferenceDirty=false}
            Label {text:"可直接修改或清空后保存。\n不会自动训练模型权重。";color:root.muted;font.pixelSize:11}
        }
        Rectangle {Layout.fillHeight:true;implicitWidth:1;color:root.dark?"#414348":"#dddfe4"}
        ColumnLayout {
            Layout.fillWidth:true;Layout.fillHeight:true;spacing:10
            LocalModelDownload {Layout.fillWidth:true;models:localWiki.models;dark:root.dark}
            RowLayout {
                Layout.fillWidth:true
                TextField {id:query;objectName:"wikiQuery";Layout.fillWidth:true;placeholderText:"凭印象找资料，或向个人 Wiki 提问";maximumLength:2000;Accessible.name:"本地知识检索问题";onAccepted:if(localWiki.ready && !localWiki.busy && !root.dirty) localWiki.search(text,false)}
                NativeActionButton {text:"检索";enabled:localWiki.ready && !localWiki.busy && !root.dirty && query.text.trim().length>0;onClicked:localWiki.search(query.text,false)}
                NativeActionButton {objectName:"wikiAsk";text:"提问";enabled:localWiki.ready && !localWiki.busy && !root.dirty && query.text.trim().length>0;onClicked:localWiki.search(query.text,true)}
            }
            ScrollView {
                contentWidth:availableWidth;ScrollBar.horizontal.policy:ScrollBar.AlwaysOff
                visible:localWiki.hits.length>0;Layout.fillWidth:true;Layout.preferredHeight:95;clip:true
                ColumnLayout {
                    width:parent.width
                    Repeater {model:localWiki.hits
                        ColumnLayout {
                            required property var modelData
                            required property int index
                            Layout.fillWidth:true;spacing:2
                            Label {Layout.fillWidth:true;wrapMode:Text.Wrap;maximumLineCount:2;elide:Text.ElideRight
                                text:(parent.index+1)+". "+parent.modelData.title+" · "+parent.modelData.chunkText
                                color:root.muted;font.pixelSize:11;textFormat:Text.PlainText
                            }
                            Repeater {model:parent.modelData.pages || []
                                NativeActionButton {
                                    required property var modelData
                                    objectName:"wikiHitPage"
                                    Layout.maximumWidth:parent.width;text:"打开知识页："+modelData.title
                                    enabled:!localWiki.busy && !root.dirty
                                    onClicked:localWiki.loadPage(modelData.id)
                                }
                            }
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth:true
                TextField {id:topic;objectName:"wikiTitle";Layout.fillWidth:true;placeholderText:"主题名称";maximumLength:200;readOnly:localWiki.busy;Accessible.name:"知识页主题";onTextEdited:{root.dirty=true;root.edited=true}}
                NativeActionButton {objectName:"wikiGenerate";text:localWiki.draft.id?"重新整理":"整理材料";enabled:localWiki.ready && !localWiki.busy && (localWiki.draft.sources || []).length>0 && topic.text.trim().length>0;onClicked:localWiki.generate(topic.text,body.text)}
            }
            RowLayout {
                visible:localWiki.draft.pendingSources===true && localWiki.pages.length>0
                Label {text:"补充至已有页面";color:root.muted;font.pixelSize:11}
                ComboBox {id:mergePage;Layout.fillWidth:true;model:localWiki.pages;textRole:"title";Accessible.name:"选择补充的知识页"}
                NativeActionButton {objectName:"wikiMerge";text:"合并材料";enabled:!localWiki.busy && !root.edited;onClicked:localWiki.loadPage(localWiki.pages[mergePage.currentIndex].id)}
            }
            RowLayout {
                Label {text:root.dirty?"正文 · 未保存":"正文 · 核对后保存";color:root.muted;font.pixelSize:12}
                Item {Layout.fillWidth:true}
                NativeActionButton {text:sourceView.checked?"收起来源":"查看来源";checkable:true;id:sourceView}
            }
            ScrollView {
                contentWidth:availableWidth;ScrollBar.horizontal.policy:ScrollBar.AlwaysOff
                visible:sourceView.checked;Layout.fillWidth:true;Layout.preferredHeight:145;clip:true
                Editor {readOnly:true;Accessible.name:"知识页来源快照"
                    text:(localWiki.draft.sources || []).map((s,i)=>"[S"+(i+1)+"] "+s.title+"\n原始记录："+s.id+"\n"+s.text).join("\n\n")
                }
            }
            ScrollView {
                contentWidth:availableWidth;ScrollBar.horizontal.policy:ScrollBar.AlwaysOff
                Layout.fillWidth:true;Layout.fillHeight:true;Layout.minimumHeight:120;clip:true
                Editor {id:body;objectName:"wikiBody";readOnly:localWiki.busy;Accessible.name:"知识页正文"
                    placeholderText:"选中资料后整理主题，或检索已保存的知识。生成内容会留在这里供你核对；保存时一并保留来源快照。"
                    onTextChanged:if(!root.syncing) {root.dirty=true;root.edited=true}
                }
            }
            RowLayout {
                visible:root.versions.length>1
                Label {text:"历史版本";color:root.muted;font.pixelSize:11}
                ComboBox {id:revision;Layout.fillWidth:true;model:root.versions.map(v=>"版本 "+v.revision+" · "+v.title);Accessible.name:"知识页历史版本"}
                NativeActionButton {text:"载入草稿";enabled:!localWiki.busy && !root.dirty;onClicked:localWiki.restoreRevision(localWiki.draft.id,root.versions[revision.currentIndex].revision)}
            }
            Label {text:localWiki.error || localWiki.status;visible:text.length>0;Layout.fillWidth:true;wrapMode:Text.Wrap;textFormat:Text.PlainText;font.pixelSize:12;color:localWiki.error?(root.dark?"#ff999e":"#b42332"):root.muted}
            Label {visible:root.dirty;text:"切换页面或提问前，请保存当前编辑或放弃修改。";font.pixelSize:11;color:root.muted}
            RowLayout {
                Layout.fillWidth:true
                NativeActionButton {text:"取消处理";visible:localWiki.busy;onClicked:localWiki.cancel()}
                NativeActionButton {text:"放弃修改";visible:!localWiki.busy && root.dirty;onClicked:{localWiki.discard();root.dirty=false}}
                NativeActionButton {text:"删除页面…";visible:!!localWiki.draft.id;enabled:!localWiki.busy;onClicked:deleteDialog.open()}
                Item {Layout.fillWidth:true}
                NativeActionButton {objectName:"wikiSave";text:"保存知识页";enabled:!localWiki.busy && topic.text.trim().length>0 && body.text.trim().length>0;onClicked:localWiki.saveDraft(topic.text,body.text)}
            }
            Label {text:"检索与生成均在本机运行 · 原始剪贴板记录保持不变";color:root.muted;font.pixelSize:11}
        }
    }
}
