import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
FocusScope {
    id: root
    implicitWidth: 118; implicitHeight: 27
    property string sequence: ""
    property bool recording: false
    property bool dark: false
    signal submitted(string value)
    function beginRecording() { forceActiveFocus(); recording=true }
    onRecordingChanged: if(desktop) desktop.setShortcutRecording(recording)
    Component.onDestruction: if(recording && desktop) desktop.setShortcutRecording(false)
    onActiveFocusChanged: if(!activeFocus) recording=false
    Accessible.role: Accessible.Button
    Accessible.name: recording ? "按下快捷键，Escape 取消" : preferences.shortcutLabel(sequence)
    Accessible.onPressAction: beginRecording()
    Rectangle { anchors.fill: parent; radius: 6; color: root.dark ? "#303135" : "#e5e6eb"; border.width: root.recording ? 2 : 0; border.color: "#8296f1" }
    Text { anchors.centerIn: parent; anchors.horizontalCenterOffset: root.recording || !root.sequence ? 0 : -9; text: root.recording ? "按下快捷键" : preferences.shortcutLabel(root.sequence); color: root.dark ? "#eeeef3" : "#363945"; font.pixelSize: 12 }
    MouseArea { anchors.fill: parent; onClicked: root.beginRecording() }
    ToolButton { visible: !root.recording && root.sequence.length>0; width: 25; height: 28; anchors.right: parent.right; text: "×"; contentItem: Text { text: "×"; font.pixelSize: 12; color: root.dark ? "#9298a7" : "#697080"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter } Accessible.name: "清除快捷键"; onClicked: root.submitted(""); background: Item {} }
    Keys.onShortcutOverride: function(event) { if(recording) event.accepted=true }
    Keys.onPressed: function(event) {
        if(!recording) return
        event.accepted=true
        if(event.isAutoRepeat) return
        if(event.key===Qt.Key_Escape) { recording=false; return }
        if((event.key===Qt.Key_Backspace || event.key===Qt.Key_Delete) && event.modifiers===Qt.NoModifier) { recording=false; submitted(""); return }
        const value=preferences.keySequence(event.key,event.modifiers)
        if(value.length) { recording=false; submitted(value) }
    }
}
