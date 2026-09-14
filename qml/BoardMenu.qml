import QtQuick
import QtQuick.Controls.Basic

Menu {
    id: menu
    property bool dark: false
    property string boardId: ""
    readonly property string boardColor: {
        for(const board of history.boards) if(board.id===boardId) return board.color.toLowerCase()
        return ""
    }
    readonly property color ink: dark ? "#e5e5e7" : "#25272b"
    signal renameRequested()
    popupType: Popup.Item
    width: 232; padding: 6
    palette.windowText: menu.ink
    palette.text: menu.ink
    palette.highlight: dark ? "#385c8e" : "#d0dff2"
    palette.highlightedText: menu.ink
    font.family: systemUiFont.family; font.pixelSize: 13
    background: Rectangle {
        radius: 12; color: menu.dark ? "#f2222427" : "#f2f5f5f7"
        border.color: menu.dark ? "#626368" : "#bcbec3"
    }
    MenuItem { text: "重命名…"; implicitHeight: 26; onTriggered: menu.renameRequested() }
    MenuItem {
        text: "移到最前"; implicitHeight: 26
        onTriggered: {
            const ids=history.boards.map(board=>board.id).filter(id=>id!==menu.boardId)
            ids.unshift(menu.boardId); history.reorderBoards(ids)
        }
    }
    MenuItem { text: "删除收藏夹（保留记录）"; implicitHeight: 26; onTriggered: history.deleteBoard(menu.boardId) }
    MenuSeparator {
        padding: 6
        contentItem: Rectangle { implicitHeight: 1; color: menu.dark ? "#45474d" : "#d0d1d5" }
    }
    Row {
        height: 32; width: menu.availableWidth
        Repeater {
            model: [
                {name:"红色",color:"#f4514e",aliases:[]},
                {name:"橙色",color:"#ff9500",aliases:[]},
                {name:"金色",color:"#ffb638",aliases:[]},
                {name:"绿色",color:"#4dca63",aliases:["#50aa70"]},
                {name:"蓝色",color:"#5aa9f5",aliases:["#4c9aff"]},
                {name:"紫色",color:"#ab7aca",aliases:[]},
                {name:"粉色",color:"#ff4975",aliases:["#e2757d"]},
                {name:"灰色",color:"#909095",aliases:[]}
            ]
            ToolButton {
                required property var modelData
                objectName: "boardColor_"+modelData.name
                width: menu.availableWidth/8; height: 32
                checked: menu.boardColor===modelData.color || modelData.aliases.includes(menu.boardColor)
                Accessible.name: modelData.name; Accessible.role: Accessible.RadioButton; Accessible.checked: checked
                background: Rectangle {
                    anchors.centerIn: parent; width: 22; height: 22; radius: 11; color: "transparent"
                    border.width: parent.checked || parent.visualFocus || parent.hovered ? 1 : 0
                    border.color: menu.dark ? "#92959c" : "#626771"
                }
                contentItem: Item { Rectangle { anchors.centerIn: parent; width: 14; height: 14; radius: 7; color: modelData.color } }
                onClicked: {
                    for(const board of history.boards) if(board.id===menu.boardId) {
                        if(history.renameBoard(board.id,board.name,modelData.color)) menu.close()
                        return
                    }
                }
            }
        }
    }
}
