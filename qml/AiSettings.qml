import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    property bool dark: false
    readonly property color ink: dark ? "#dedede" : "#262932"
    readonly property color muted: dark ? "#a0a1a3" : "#697080"
    property string feedback: ""
    spacing: 8
    Layout.fillWidth: true
    Label { text: "AI 生成"; color: root.ink; font.weight: Font.DemiBold }
    Label { text: "选中记录后，在右键菜单使用 AI 粘贴或多条合成。"; color: root.muted; wrapMode: Text.Wrap; Layout.fillWidth: true; font.pixelSize: 11 }
    Label { text: "API 地址"; color: root.ink; font.pixelSize: 12 }
    TextField {
        id: address; objectName: "aiEndpoint"; Layout.fillWidth: true; selectByMouse: true
        text: aiClient.endpoint; placeholderText: "https://你的服务地址/v1"
        Accessible.name: "AI API 地址"
    }
    Label { text: "兼容 Chat Completions；可填写基础地址或完整接口地址。"; color: root.muted; font.pixelSize: 11; wrapMode: Text.Wrap; Layout.fillWidth: true }
    RowLayout {
        Layout.fillWidth: true; spacing: 12
        ColumnLayout {
            Layout.fillWidth: true
            Label { text: "模型名称"; color: root.ink; font.pixelSize: 12 }
            TextField { id: modelName; objectName: "aiModel"; text: aiClient.model; placeholderText: "填写服务提供的模型 ID"; Layout.fillWidth: true; maximumLength: 200; selectByMouse: true; Accessible.name: "AI 模型名称" }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Label { text: "API 密钥"; color: root.ink; font.pixelSize: 12 }
            TextField { id: key; objectName: "aiKey"; echoMode: TextInput.Password; placeholderText: aiClient.hasKey ? "已保存，留空保留" : "输入密钥"; maximumLength: 2048; Layout.fillWidth: true; selectByMouse: true; Accessible.name: "AI API 密钥" }
        }
    }
    Label { text: "密钥保存在系统凭据存储中。点击生成时，仅向此地址发送所选文本和指令。"; color: root.muted; font.pixelSize: 11; wrapMode: Text.Wrap; Layout.fillWidth: true }
    RowLayout {
        Layout.fillWidth: true
        Label { text: root.feedback; visible: text.length>0; color: root.ink; wrapMode: Text.Wrap; Layout.fillWidth: true; font.pixelSize: 11 }
        Item { Layout.fillWidth: true; visible: !root.feedback }
        NativeActionButton { text: "移除密钥"; visible: aiClient.hasKey; enabled: !aiClient.busy; onClicked: {root.feedback=aiClient.clearKey() ? "已移除密钥" : aiClient.error;key.clear()} }
        NativeActionButton {
            objectName: "aiSaveConfiguration"; text: "保存"; enabled: !aiClient.busy
            onClicked: {
                if(aiClient.saveConfiguration(address.text,modelName.text,key.text)) {key.clear();root.feedback="已保存"}
                else root.feedback=aiClient.error
            }
        }
    }
}
