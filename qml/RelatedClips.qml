import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: root
    objectName: "relatedClips"
    property var records: []
    property bool dark: false
    readonly property color ink: dark ? "#f5f5f7" : "#1c222b"
    readonly property color muted: dark ? "#c9cbd1" : "#414750"
    signal pasteRequested(string clipId)
    Rectangle {anchors.right:parent.right;width:1;height:parent.height-18;anchors.verticalCenter:parent.verticalCenter;color:root.dark?"#12ffffff":"#2e35404e"}
    ColumnLayout {
        anchors.fill:parent;anchors.leftMargin:12;anchors.rightMargin:16;spacing:5
        Label {text:"相关记录";color:root.ink;font.pixelSize:13;font.weight:Font.DemiBold}
        Label {text:"与最近复制的内容相关";color:root.muted;font.pixelSize:11}
        Repeater {
            model:root.records
            ItemDelegate {
                id:entry
                required property var modelData
                required property int index
                objectName:"relatedClip"+index
                Layout.fillWidth:true;Layout.preferredHeight:54
                activeFocusOnTab:true
                Accessible.name:modelData.title+"，"+modelData.sourceApp+"，回车粘贴"
                onClicked:forceActiveFocus()
                onDoubleClicked:root.pasteRequested(modelData.id)
                Keys.onReturnPressed:root.pasteRequested(modelData.id)
                Keys.onEnterPressed:root.pasteRequested(modelData.id)
                background:Rectangle {radius:6;color:entry.down||entry.activeFocus?(root.dark?"#2e629be8":"#302f6fb3"):entry.hovered?(root.dark?"#12ffffff":"#10000000"):"transparent"}
                contentItem:Column {
                    spacing:3
                    Text {width:parent.width;text:String(entry.modelData.preview||"").trim().replace(/\s+/g," ");textFormat:Text.PlainText;elide:Text.ElideRight;color:root.ink;font.pixelSize:12}
                    Text {width:parent.width;text:entry.modelData.sourceApp;textFormat:Text.PlainText;elide:Text.ElideRight;color:root.muted;font.pixelSize:10}
                }
            }
        }
        Item {Layout.fillHeight:true}
        Label {text:root.records.length?"双击或按回车粘贴":"相关记录已更新，下次呼出时显示";color:root.muted;font.pixelSize:10}
    }
}
