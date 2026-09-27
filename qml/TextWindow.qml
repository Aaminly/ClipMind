import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts

Window {
    id: window
    objectName: readOnly ? "textPreviewWindow" : "textEditorWindow"
    width: 520; height: 370; minimumWidth: 360; minimumHeight: 260
    title: readOnly ? "预览" : itemId ? "编辑文本" : "新建文本"
    flags: Qt.Dialog | Qt.WindowStaysOnTopHint
    property bool dark: false
    property bool readOnly: false
    property url imageSource: ""
    property string itemId: ""
    property string sizeLabel: ""
    function loadText(content) {
        textEdit.textFormat=readOnly ? TextEdit.PlainText : TextEdit.RichText
        textEdit.text=readOnly ? content : content.replace(/&/g,"&amp;").replace(/</g,"&lt;").replace(/>/g,"&gt;").replace(/\n/g,"<br>")
    }
    function loadHtml(html) { textEdit.textFormat=TextEdit.RichText; textEdit.text=html }
    function plainText() { return textEdit.getText(0,textEdit.length).replace(/\u2029/g,"\n") }
    color: dark ? "#303032" : "#f0f0f2"
    onVisibleChanged: if(visible) textEdit.forceActiveFocus()
    Shortcut { sequence: "Escape"; onActivated: window.hide() }
    ColumnLayout {
        anchors.fill: parent; anchors.margins: 12; spacing: 10
        RowLayout {
            objectName: "textEditingToolbar"
            visible: !window.readOnly
            Layout.fillWidth: true
            Row {
                visible: !window.readOnly
                Repeater {
                    model: ["B","I","U","S"]
                    ToolButton {
                        required property int index
                        required property string modelData
                        text: modelData; width: 30; height: 28; focusPolicy: Qt.NoFocus
                        font.bold: index===0; font.italic: index===1; font.underline: index===2; font.strikeout: index===3
                        Accessible.name: ["加粗","斜体","下划线","删除线"][index]
                        onClicked: {
                            const f=textEdit.cursorSelection.font
                            if(index===0) f.bold=!f.bold
                            if(index===1) f.italic=!f.italic
                            if(index===2) f.underline=!f.underline
                            if(index===3) f.strikeout=!f.strikeout
                            textEdit.cursorSelection.font=f
                            textEdit.forceActiveFocus()
                        }
                    }
                }
            }
            Item { Layout.fillWidth: true }
            Button {
                visible: !window.readOnly; text: window.itemId ? "保存" : "创建"; flat: true; enabled: textEdit.length>0
                onClicked: { if(window.itemId ? history.editText(window.itemId,window.plainText(),textEdit.text) : history.createText(window.plainText(),textEdit.text)) window.hide() }
            }
        }
        Image { visible: window.imageSource.toString().length>0; source: window.imageSource; Layout.fillWidth: true; Layout.fillHeight: true; sourceSize: Qt.size(1000,800); fillMode: Image.PreserveAspectFit; asynchronous: true }
        ScrollView {
            visible: window.imageSource.toString().length===0
            Layout.fillWidth: true; Layout.fillHeight: true
            TextArea {
                id: textEdit; objectName: "textWindowContent"; readOnly: window.readOnly; selectByMouse: true; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
                font.pixelSize: 15; color: window.dark ? "#f3f3f4" : "#242426"; padding: 16; placeholderText: "输入文本…"
                background: Rectangle { radius: 8; color: window.dark ? "#1d1d1f" : "#ffffff" }
                Accessible.name: window.readOnly ? "内容预览" : "文本内容"
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Text { text: textEdit.length + " 个字符 · " + window.plainText().split("\n").length + " 行"; font.pixelSize: 11; color: window.dark ? "#9b9b9f" : "#818186" }
            Item { Layout.fillWidth: true }
            Text { visible: window.readOnly; text: window.sizeLabel; font.pixelSize: 11; color: window.dark ? "#9b9b9f" : "#818186" }
        }
    }
}
