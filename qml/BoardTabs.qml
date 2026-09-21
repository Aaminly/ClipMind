import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Controls.impl as Impl

Item {
    id: tabs
    property bool dark: false
    property real unit: 1
    property string editingId: ""
    property string draftName: ""
    property string draftColor: ""
    property bool finishing: false
    property int insertion: -1
    property int draggingIndex: -1
    property real dragOffset: 0
    property real dragWidth: 0
    signal manageRequested(string board, real menuX, real menuY)
    readonly property color ink: dark ? "#dfdfe0" : "#383a3d"
    readonly property color hoverFill: dark ? "#0cffffff" : "#0c000000"
    readonly property color selectedFill: dark ? "#18ffffff" : "#18000000"
    implicitWidth: contents.width + add.width + 16
    implicitHeight: 40
    function selectBoard(id) { finishEditing(); history.boardId=id; history.pinnedOnly=false }
    function finishEditing(cancel=false) {
        if(!editingId || finishing) return
        const id=editingId, name=draftName.trim() || "未命名", color=draftColor
        finishing=true
        editingId=""
        if(!cancel && !history.renameBoard(id,name,color)) editingId=id
        finishing=false
    }
    function finishOutside(point) {
        if(!editingId) return
        for(let i=0;i<boards.count;i++) {
            const item=boards.itemAt(i)
            if(item.modelData.id===editingId) {
                const local=item.mapFromItem(null,point.x,point.y)
                if(!item.contains(local)) finishEditing()
                return
            }
        }
    }
    Shortcut { sequence: "Escape"; enabled: !!tabs.editingId; onActivated: tabs.finishEditing(true) }
    function reveal(item) {
        if(item.x < scroll.contentX) scroll.contentX=item.x
        else if(item.x+item.width > scroll.contentX+scroll.width) scroll.contentX=item.x+item.width-scroll.width
    }
    function beginRename(id) {
        finishEditing()
        for(const board of history.boards) if(board.id===id) {
            draftName=board.name; draftColor=board.color; editingId=id; return
        }
    }
    function createBoard() {
        finishEditing()
        const colors=["#5aa9f5","#4dca63","#ff4975","#ffb638","#ab7aca"]
        const id=history.createBoard("未命名",colors[history.boards.length%colors.length])
        if(id) beginRename(id)
    }
    component Tab: Button {
        height: tabs.height
        hoverEnabled: true
        leftPadding: 10; rightPadding: 10
        font.family: systemUiFont.family
        font.pixelSize: 14; font.weight: Font.Normal
        palette.buttonText: tabs.ink
        contentItem: Text { text: parent.text; font: parent.font; color: tabs.ink; verticalAlignment: Text.AlignVCenter; textFormat: Text.PlainText }
        background: Rectangle {
            anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 28; radius: height/2
            color: parent.down ? (tabs.dark ? "#24ffffff" : "#24000000") : parent.checked ? tabs.selectedFill : parent.hovered ? tabs.hoverFill : "transparent"
            border.width: parent.visualFocus ? 1 : 0; border.color: "#3898ff"
        }
    }
    Flickable {
        id: scroll; objectName: "boardTabsScroll"
        anchors { left: parent.left; right: add.left; rightMargin: 16; top: parent.top; bottom: parent.bottom }
        contentWidth: contents.width; contentHeight: height; clip: true
        boundsBehavior: Flickable.StopAtBounds; flickableDirection: Flickable.HorizontalFlick
        Row {
            id: contents; height: tabs.height; spacing: 8
            Tab {
                id: clipboard; objectName: "clipboardTab"; text: "剪贴板"
                leftPadding: 9; font.pixelSize: 13; font.weight: Font.DemiBold
                checked: !history.boardId && !history.pinnedOnly
                icon.source: "icons/history.svg"; icon.width: 16; icon.height: 16; icon.color: tabs.ink
                width: clipboardLabel.implicitWidth+42
                contentItem: Row {
                    spacing: 6
                    Impl.IconImage { objectName: "clipboardHistoryIcon"; source: "icons/history.svg"; width: 16; height: 16; anchors.verticalCenter: parent.verticalCenter; color: tabs.ink }
                    Text { id: clipboardLabel; text: "剪贴板"; color: tabs.ink; font: clipboard.font; renderType: Text.NativeRendering; anchors.verticalCenter: parent.verticalCenter }
                }
                onClicked: tabs.selectBoard("")
                onCheckedChanged: if(checked) tabs.reveal(clipboard)
            }
            Repeater {
                id: boards; model: history.boards
                delegate: Tab {
                    id: tab
                    required property var modelData
                    required property int index
                    objectName: "boardTab_"+modelData.id
                    text: modelData.name; checked: history.boardId===modelData.id
                    readonly property bool editing: tabs.editingId===modelData.id
                    readonly property real dragShift: tabs.draggingIndex===index ? tabs.dragOffset
                        : tabs.draggingIndex<index && index<=tabs.insertion ? -tabs.dragWidth
                        : tabs.insertion<=index && index<tabs.draggingIndex ? tabs.dragWidth : 0
                    z: tabs.draggingIndex===index ? 1 : 0
                    transform: Translate { x: tab.dragShift }
                    TextMetrics { id: nameMetrics; font: tab.font; text: tab.editing ? tabs.draftName : tab.modelData.name }
                    width: 38 + Math.min(180,Math.max(26,nameMetrics.advanceWidth)) + (editing ? 1 : 0)
                    Accessible.name: modelData.name
                    onClicked: if(!editing) tabs.selectBoard(modelData.id)
                    onCheckedChanged: if(checked) Qt.callLater(()=>tabs.reveal(tab))
                    Component.onCompleted: if(checked) Qt.callLater(()=>tabs.reveal(tab))
                    contentItem: Item {
                        Rectangle { width: 12; height: width; radius: width/2; anchors.verticalCenter: parent.verticalCenter; color: tab.modelData.color }
                        Text {
                            id: label; x: 18; width: parent.width-x; anchors.verticalCenter: parent.verticalCenter
                            text: tab.modelData.name; textFormat: Text.PlainText; font: tab.font; renderType: Text.NativeRendering; color: tabs.ink; elide: Text.ElideRight; visible: !tab.editing
                        }
                        TextField {
                            objectName: "boardName_"+tab.modelData.id
                            x: label.x; width: parent.width-x; anchors.verticalCenter: parent.verticalCenter
                            visible: tab.editing; text: tabs.draftName; font: tab.font; renderType: Text.NativeRendering; color: tabs.ink
                            onTextChanged: if(tab.editing && !tabs.finishing) tabs.draftName=text
                            padding: 0; leftPadding: 0; selectByMouse: true; maximumLength: 80; Accessible.name: "收藏夹名称"
                            background: null
                            onVisibleChanged: if(visible) Qt.callLater(()=> {tabs.reveal(tab); forceActiveFocus(); selectAll()})
                            Component.onCompleted: if(visible) Qt.callLater(()=> {tabs.reveal(tab); forceActiveFocus(); selectAll()})
                            onAccepted: tabs.finishEditing()
                            Keys.onTabPressed: tabs.finishEditing()
                            Keys.onBacktabPressed: tabs.finishEditing()
                        }
                    }
                    MouseArea {
                        anchors.fill: parent; enabled: !tab.editing; acceptedButtons: Qt.LeftButton | Qt.RightButton
                        preventStealing: true; property real pressX: 0; property bool moving: false
                        onPressed: function(mouse) { tab.forceActiveFocus(Qt.MouseFocusReason); pressX=mouse.x; moving=false; tabs.insertion=-1; tabs.draggingIndex=-1 }
                        onPositionChanged: function(mouse) {
                            if(!(pressedButtons & Qt.LeftButton) || (!moving && Math.abs(mouse.x-pressX)<Qt.styleHints.startDragDistance)) return
                            moving=true
                            const point=mapToItem(contents,mouse.x,mouse.y)
                            tabs.draggingIndex=tab.index
                            tabs.dragWidth=tab.width+contents.spacing
                            tabs.dragOffset=point.x-tab.x-pressX
                            let destination=0
                            for(let i=0;i<boards.count;i++) {
                                const target=boards.itemAt(i)
                                if(i!==tab.index && point.x>=target.x+target.width/2) destination++
                            }
                            tabs.insertion=destination
                            const local=mapToItem(scroll,mouse.x,mouse.y)
                            if(local.x<16) scroll.contentX=Math.max(0,scroll.contentX-12)
                            else if(local.x>scroll.width-16) scroll.contentX=Math.min(Math.max(0,contents.width-scroll.width),scroll.contentX+12)
                        }
                        onReleased: function(mouse) {
                            if(tab.editing) return
                            const to=tabs.insertion, wasMoving=moving; tabs.insertion=-1; tabs.draggingIndex=-1; tabs.dragOffset=0; moving=false
                            if(mouse.button===Qt.RightButton) { const point=tab.mapToItem(null,0,tab.height); tabs.manageRequested(tab.modelData.id,point.x,point.y); return }
                            if(wasMoving) {
                                if(to>=0 && to!==tab.index) {
                                    let ids=history.boards.map(b=>b.id); const id=ids.splice(tab.index,1)[0]; ids.splice(to,0,id); history.reorderBoards(ids)
                                }
                            } else tabs.selectBoard(tab.modelData.id)
                        }
                        onDoubleClicked: { tabs.selectBoard(tab.modelData.id); tabs.beginRename(tab.modelData.id) }
                        onCanceled: { moving=false; tabs.insertion=-1; tabs.draggingIndex=-1; tabs.dragOffset=0 }
                    }
                    Rectangle {
                        anchors.centerIn: parent; width: parent.width; height: 28; radius: height/2
                        visible: tab.editing; color: "transparent"; border.width: 2; border.color: tabs.dark ? "#659dcc" : "#438bc1"
                    }
                    DropArea {
                        id: drop; anchors.fill: parent
                        onDropped: function(event) {
                            if(history.draggedIds.length) {
                                if(history.moveItemsToBoard(history.draggedIds,tab.modelData.id)) event.acceptProposedAction()
                            } else if(!event.formats.includes("application/x-aitools-clipboard-origin") && (event.hasText || event.hasUrls || event.hasHtml)) {
                                if(history.importDropToBoard(event.text,event.urls,event.html,tab.modelData.id)) event.acceptProposedAction()
                            }
                        }
                    }
                    Rectangle { anchors.fill: parent; radius: 6; color: "#203898ff"; visible: drop.containsDrag }
                }
            }
        }
        WheelHandler {
            target: null
            onWheel: function(event) {
                const delta=event.pixelDelta.x || event.pixelDelta.y || (event.angleDelta.x || event.angleDelta.y)/3
                scroll.contentX=Math.max(0,Math.min(Math.max(0,contents.width-scroll.width),scroll.contentX-delta)); event.accepted=true
            }
        }
    }
    ToolButton {
        id: add; objectName: "addBoardButton"; anchors.right: parent.right; height: parent.height; width: 32
        hoverEnabled: true
        text: "新建收藏夹"; Accessible.name: text
        padding: 0
        icon.source: "icons/plus.svg"; icon.width: 20; icon.height: 20; icon.color: tabs.ink; display: AbstractButton.IconOnly
        background: Rectangle { anchors.centerIn: parent; width: 28; height: 28; radius: height/2; color: add.down ? tabs.selectedFill : add.hovered ? tabs.hoverFill : "transparent"; border.width: add.visualFocus ? 1 : 0; border.color: "#3898ff" }
        onClicked: tabs.createBoard()
    }
}
