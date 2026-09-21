import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var models
    property bool dark: false
    spacing: 8
    visible: !models.ready
    Label {
        objectName: "localModelNotice"
        Layout.fillWidth: true
        text: "本地检索、提问和整理材料需要先下载模型（共 " + root.models.sizeText + "）。"
        wrapMode: Text.Wrap
        color: root.dark ? "#e3e3e5" : "#25272b"
        font.pixelSize: 13
    }
    Label {
        Layout.fillWidth: true
        text: "从魔搭 ModelScope 下载两个模型，完成后可离线使用。启用后台分析时，会在本机为已记录的历史建立语义索引；可在更多菜单关闭。"
        wrapMode: Text.Wrap
        color: root.dark ? "#a3a5aa" : "#686d77"
        font.pixelSize: 12
    }
    RowLayout {
        Layout.fillWidth: true
        NativeActionButton {
            objectName: "downloadLocalModels"
            text: root.models.error.length > 0 ? "重新下载" : "下载模型"
            visible: !root.models.busy
            onClicked: root.models.start()
        }
        ProgressBar {
            objectName: "localModelProgress"
            visible: root.models.busy
            Layout.fillWidth: true
            from: 0; to: 100; value: root.models.progress
            Accessible.name: "本地模型下载进度"
        }
        Label {
            objectName: "localModelPercent"
            visible: root.models.busy
            Layout.preferredWidth: 44
            horizontalAlignment: Text.AlignRight
            text: root.models.progress + "%"
            color: root.dark ? "#e3e3e5" : "#25272b"
            font.pixelSize: 13
        }
        NativeActionButton {text: "取消下载"; visible: root.models.busy; onClicked: root.models.cancel()}
    }
    Label {
        Layout.fillWidth: true
        visible: text.length > 0
        text: root.models.error || root.models.status
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: root.models.error ? (root.dark ? "#ff999e" : "#b42332") : (root.dark ? "#a3a5aa" : "#686d77")
        font.pixelSize: 12
    }
}
