import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic

Popup {
    id: picker
    property bool dark: false
    property string draggedBoard: ""
    property int insertion: -1
    signal createRequested()
    signal manageRequested()
    width: 244; height: Math.min(224, 72 + (history.boardId ? 28 : 0) + boards.contentHeight); padding: 6
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle { radius: 10; color: picker.dark ? "#303136" : "#fafafa"; border.color: picker.dark ? "#56565b" : "#ccccd0" }
    function moveBoard(from, to) {
        let ids=history.boards.map(b=>b.id)
        if(from===to || from<0 || to<0 || to>=ids.length) return
        const item=ids.splice(from,1)[0]; ids.splice(to,0,item); history.reorderBoards(ids)
    }
    Column {
        anchors.fill: parent; spacing: 2
        ItemDelegate {
            width: parent.width; height: 30; text: "所有收藏"; palette.text: picker.dark ? "#f5f5f7" : "#242426"
            onClicked: { history.boardId=""; history.pinnedOnly=true; picker.close() }
        }
        ListView {
            id: boards; width: parent.width; height: Math.max(0,picker.availableHeight-60-(history.boardId ? 28 : 0)); clip: true
            model: history.boards; boundsBehavior: Flickable.StopAtBounds
            delegate: Item {
                id: row
                required property var modelData
                required property int index
                objectName: "boardRow_"+modelData.id
                Accessible.role: Accessible.Button
                Accessible.name: modelData.name
                Accessible.onPressAction: { history.pinnedOnly=false; history.boardId=modelData.id; picker.close() }
                width: boards.width; height: 32
                Rectangle { anchors.fill: parent; radius: 5; color: drop.containsDrag || pointer.containsMouse ? (picker.dark ? "#4b5261" : "#e5ebf5") : "transparent" }
                Rectangle { x: 10; y: 12; width: 8; height: 8; radius: 4; color: row.modelData.color }
                Text { x: 28; width: parent.width-40; anchors.verticalCenter: parent.verticalCenter; text: row.modelData.name; color: picker.dark ? "#f5f5f7" : "#242426"; font.pixelSize: 13; elide: Text.ElideRight }
                Rectangle { visible: picker.draggedBoard!=="" && picker.insertion===row.index; anchors.bottom: parent.bottom; width: parent.width; height: 2; color: "#3898ff" }
                MouseArea {
                    id: pointer; anchors.fill: parent; hoverEnabled: true; preventStealing: true
                    property real pressY: 0
                    onPressed: function(mouse) { pressY=mouse.y; picker.draggedBoard=""; picker.insertion=-1 }
                    onPositionChanged: function(mouse) {
                        if(!pressed) return
                        if(picker.draggedBoard==="" && Math.abs(mouse.y-pressY)<Qt.styleHints.startDragDistance) return
                        picker.draggedBoard=row.modelData.id
                        const point=mapToItem(boards,mouse.x,mouse.y)
                        picker.insertion=Math.max(0,Math.min(boards.count-1,Math.floor((point.y+boards.contentY)/32)))
                        if(point.y<12) boards.contentY=Math.max(0,boards.contentY-12)
                        else if(point.y>boards.height-12) boards.contentY=Math.min(Math.max(0,boards.contentHeight-boards.height),boards.contentY+12)
                    }
                    onReleased: {
                        const moving=picker.draggedBoard!=="", from=row.index, to=picker.insertion, board=row.modelData.id
                        picker.draggedBoard=""; picker.insertion=-1
                        if(moving) picker.moveBoard(from,to)
                        else { history.pinnedOnly=false; history.boardId=board; picker.close() }
                    }
                    onCanceled: { picker.draggedBoard=""; picker.insertion=-1 }
                }
                DropArea {
                    id: drop; anchors.fill: parent
                    onDropped: function(event) {
                        if(history.draggedIds.length) {
                            if(history.moveItemsToBoard(history.draggedIds,row.modelData.id)) { event.acceptProposedAction(); picker.close() }
                        } else if(!event.formats.includes("application/x-aitools-clipboard-origin") && (event.hasText || event.hasUrls || event.hasHtml)) {
                            if(history.importDropToBoard(event.text,event.urls,event.html,row.modelData.id)) { event.acceptProposedAction(); picker.close() }
                        }
                    }
                }
            }
            ScrollBar.vertical: ScrollBar {}
        }
        ItemDelegate { width: parent.width; height: 26; text: "新建收藏夹…"; palette.text: picker.dark ? "#f5f5f7" : "#242426"; onClicked: { picker.close(); picker.createRequested() } }
        ItemDelegate { width: parent.width; height: 26; visible: !!history.boardId; text: "管理当前收藏夹…"; palette.text: picker.dark ? "#f5f5f7" : "#242426"; onClicked: { picker.close(); picker.manageRequested() } }
    }
}
