import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

Window {
    id: root
    objectName: "aiWindow"
    title: "ClipMind · AI"
    width: 680; height: 660; minimumWidth: 560; minimumHeight: 620
    flags: Qt.Dialog | Qt.WindowStaysOnTopHint
    property bool dark: false
    property var sources: []
    property string feedback: ""
    property bool awaitingPaste: false
    readonly property color ink: dark ? "#ededf0" : "#24262b"
    readonly property color muted: dark ? "#aaaab2" : "#656973"
    readonly property color field: dark ? "#1e2022" : "#ffffff"
    readonly property var presets: [
        {name:"翻译为英文",prompt:"将材料翻译成自然准确的英文，保留原意、格式和专有名词。"},
        {name:"精简为三句话",prompt:"将材料精简为三句话，保留核心信息和限制条件。"},
        {name:"润色表达",prompt:"润色材料，使表达清晰自然。保留事实、语气和限制条件，不添加新信息。"},
        {name:"合成开发需求",prompt:"将这些材料合成一份开发需求，包含目标、具体要求、限制条件和待确认问题。合并重复信息，指出相互冲突的要求。缺失信息标为待确认，不要自行补充。"},
        {name:"整理为表格",prompt:"将材料整理成适合粘贴到电子表格的制表符分隔表格。第一行为列名，不加 Markdown 代码围栏；缺失信息填待确认。"},
        {name:"自定义指令",prompt:""}
    ]
    readonly property var actions: presets.concat(aiClient.instructions)
    signal configureRequested()
    color: dark ? "#2b2c2f" : "#f5f5f7"
    function openSources(items) {
        if(awaitingPaste) return
        aiClient.reset();sources=items;feedback="";result.clear();savedName.clear()
        action.currentIndex=items.length>1 ? 3 : 0;instruction.text=actions[action.currentIndex].prompt
        sourceView.checked=false;sourceChoice.currentIndex=0
        show();raise();requestActivate()
        if(desktop) desktop.keepWindowOnScreen(root)
    }
    function useResult(paste) {
        if(!history.useAiResult(result.text,paste)) {feedback=history.status;return}
        feedback=history.status
        if(paste) {awaitingPaste=preferences.values.destination!=="clipboard";hide()}
    }
    onClosing: { aiClient.cancel() }
    onVisibleChanged: if(!visible) aiClient.cancel()
    Shortcut { sequence: "Escape"; onActivated: root.close() }
    Connections {
        target: aiClient
        function onResultReady(text) { result.text=text;root.feedback="" }
    }
    Connections {
        target: history
        function onPasteFinished(sent) {
            if(!root.awaitingPaste) return
            root.awaitingPaste=false
            if(!sent) {root.feedback=history.status;root.show();root.raise();root.requestActivate()}
        }
    }
    ColumnLayout {
        anchors.fill: parent; anchors.margins: 20; spacing: 12
        RowLayout {
            Layout.fillWidth: true
            Label { text: root.sources.length>1 ? "多条合成" : "AI 粘贴"; font.pixelSize: 18; font.weight: Font.DemiBold; color: root.ink }
            Item { Layout.fillWidth: true }
            NativeActionButton { objectName: "aiSettingsButton"; text: "AI 设置…"; enabled: !aiClient.busy; onClicked: root.configureRequested() }
        }
        RowLayout {
            Layout.fillWidth: true
            Label { text: "已选 "+root.sources.length+" 条材料"; color: root.muted; font.pixelSize: 12 }
            Item { Layout.fillWidth: true }
            NativeActionButton { id: sourceView; objectName: "aiSourceButton"; text: checked ? "收起原文" : "查看原文"; checkable: true }
        }
        RowLayout {
            visible: sourceView.checked; Layout.fillWidth: true; Layout.preferredHeight: 100
            ComboBox {
                id: sourceChoice; Layout.preferredWidth: 160; Layout.alignment: Qt.AlignTop
                model: root.sources.map((s,i)=>(i+1)+" · "+s.title); Accessible.name: "选择来源记录"
            }
            ScrollView {
                Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                Basic.TextArea {
                    text: root.sources[sourceChoice.currentIndex] ? root.sources[sourceChoice.currentIndex].text : ""
                    readOnly: true; selectByMouse: true; textFormat: TextEdit.PlainText; wrapMode: TextEdit.Wrap; color: root.ink
                    font.pixelSize: 12; background: Rectangle { color: root.field; radius: 8; border.width: parent.activeFocus ? 1 : 0; border.color: root.dark ? "#65aaff" : "#0059d0" }
                    Accessible.name: "所选材料原文"
                }
            }
        }
        RowLayout {
            Label { text: "处理方式"; color: root.ink; font.pixelSize: 13 }
            ComboBox {
                id: action; objectName: "aiAction"; Layout.fillWidth: true; model: root.actions; textRole: "name"; enabled: !aiClient.busy
                onActivated: {instruction.text=root.actions[currentIndex].prompt;root.feedback=""}
                Accessible.name: "AI 处理方式"
            }
            NativeActionButton { text: "移除收藏"; visible: action.currentIndex>=root.presets.length; enabled: !aiClient.busy
                onClicked: {if(aiClient.removeInstruction(root.actions[action.currentIndex].id)) {action.currentIndex=5;root.feedback="已移除收藏"}}
            }
        }
        ScrollView {
            Layout.fillWidth: true; Layout.preferredHeight: 86; clip: true
            Basic.TextArea { id: instruction; objectName: "aiInstruction"; placeholderText: "希望如何处理这些材料？"; selectByMouse: true; readOnly: aiClient.busy
                wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText; color: root.ink; font.pixelSize: 13; padding: 10
                background: Rectangle { color: root.field; radius: 8; border.width: parent.activeFocus ? 1 : 0; border.color: root.dark ? "#65aaff" : "#0059d0" }
                    Accessible.name: "AI 处理指令"
            }
        }
        RowLayout {
            Layout.fillWidth: true
            TextField { id: savedName; objectName: "aiInstructionName"; Layout.fillWidth: true; placeholderText: "为常用指令命名"; maximumLength: 80; selectByMouse: true; Accessible.name: "收藏指令名称" }
            NativeActionButton { objectName: "aiSaveInstruction"; text: "收藏指令"; enabled: savedName.text.trim().length>0 && instruction.text.trim().length>0
                onClicked: {if(aiClient.saveInstruction(savedName.text,instruction.text)) {root.feedback="已收藏，可从处理方式中再次选择";savedName.clear()}}
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Label { text: "生成结果 · 可编辑"; color: root.ink; font.pixelSize: 13 }
            Item { Layout.fillWidth: true }
            BusyIndicator { running: aiClient.busy; visible: running; Layout.preferredWidth: 24; Layout.preferredHeight: 24 }
            NativeActionButton { text: "取消生成"; visible: aiClient.busy; onClicked: aiClient.cancel() }
            NativeActionButton { id: generate; objectName: "aiGenerate"; text: result.length ? "重新生成" : "生成"; visible: !aiClient.busy; enabled: instruction.text.trim().length>0
                onClicked: {root.feedback="";if(aiClient.generate(root.sources,instruction.text)) result.clear()}
            }
        }
        ScrollView {
            Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 100; clip: true
            Basic.TextArea {
                id: result; objectName: "aiResult"; placeholderText: aiClient.busy ? "正在生成…" : "生成后，在这里检查和编辑结果。"
                readOnly: aiClient.busy; selectByMouse: true; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
                font.pixelSize: 14; color: root.ink; padding: 12; background: Rectangle { color: root.field; radius: 8; border.width: parent.activeFocus ? 1 : 0; border.color: root.dark ? "#65aaff" : "#0059d0" }
                Accessible.name: "AI 生成结果"
            }
        }
        Label { text: aiClient.error || root.feedback; visible: text.length>0; textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap; color: aiClient.error ? (root.dark ? "#ff999e" : "#b42332") : root.muted; font.pixelSize: 12 }
        Label { text: aiClient.endpoint ? "生成时将所选文本发送至："+aiClient.endpoint : "请先在 AI 设置中配置服务地址和模型。"; textFormat: Text.PlainText; color: root.muted; font.pixelSize: 11; elide: Text.ElideMiddle; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            NativeActionButton { text: "关闭"; onClicked: root.close() }
            Item { Layout.fillWidth: true }
            NativeActionButton { objectName: "aiCopy"; text: "复制结果"; enabled: !aiClient.busy && result.text.trim().length>0; onClicked: root.useResult(false) }
            NativeActionButton { objectName: "aiPaste"; text: preferences.values.destination==="clipboard" ? "复制并关闭" : "粘贴结果"; enabled: !aiClient.busy && result.text.trim().length>0; onClicked: root.useResult(true) }
        }
    }
}
