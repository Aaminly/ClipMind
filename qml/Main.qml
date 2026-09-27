import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Dialogs

ApplicationWindow {
    id: root
    title: "ClipMind"
    width: 1261; height: 324
    readonly property real designScale: 280 / 438
    visible: false
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    color: "transparent"
    background: null
    SystemPalette { id: systemPalette }
    readonly property bool dark: preferences.values.theme === "dark" || (preferences.values.theme === "system" && systemPalette.window.hslLightness < 0.5)
    readonly property color surface: dark ? "#18131820" : "transparent"
    readonly property color card: dark ? "#1d1d1f" : "#ffffff"
    readonly property color ink: dark ? "#f5f5f7" : "#1c222b"
    readonly property color muted: dark ? "#ababaf" : "#414750"
    readonly property color line: dark ? "#515154" : "#d2d2d5"
    readonly property color accent: "#3898ff"
    readonly property color toolbarHover: dark ? "#0cffffff" : "#0c000000"
    readonly property string selectedId: { const revision = history.total; return history.idAt(cards.currentIndex) }
    property bool nativeGlass: false
    readonly property real cornerRadius: 20
    property bool panelMotionEnabled: true
    onPanelMotionEnabledChanged: if(!panelMotionEnabled && panelSlide.running) {
        panelSlide.stop()
        if(panelClosing) { hide(); panelClosing=false } else y=panelRestY
    }
    property bool panelMotionReady: false
    property bool panelClosing: false
    property int panelRestY: 0
    function presentPanel(finalY) {
        const continuing=visible && panelMotionReady
        panelSlide.stop(); panelClosing=false; panelRestY=finalY; panelMotionReady=true
        // Keep one row on screen until hide(): fully off-screen Metal frames can stall input.
        y=continuing ? Math.min(y,finalY+height-1) : finalY+height-1
        show()
        if(!panelMotionEnabled) { y=finalY; return }
        panelSlide.from=y; panelSlide.to=finalY; panelSlide.duration=220; panelSlide.start()
    }
    function dismissPanel() {
        if(!visible || panelClosing) return
        if(!panelMotionEnabled || !panelMotionReady) { hide(); return }
        panelSlide.stop(); panelClosing=true
        panelSlide.from=y; panelSlide.to=panelRestY+height-1; panelSlide.duration=180; panelSlide.start()
    }
    NumberAnimation {
        id: panelSlide; target: root; property: "y"; easing.type: Easing.OutCubic
        onFinished: if(root.panelClosing) { root.hide(); root.panelClosing=false }
    }
    property bool sharingActive: false
    function handleApplicationState(state) {
        if(state===Qt.ApplicationActive) sharingActive=false
        else if(!sharingActive && history.draggedIds.length===0 && !(desktop && desktop.nativePreviewActive())) root.dismissPanel()
    }
    function shareAnchor(id) {
        for(let index=0;index<cards.count;index++) if(history.idAt(index)===id) {
            const item=cards.itemAtIndex(index)
            if(!item) return Qt.rect(0,0,0,0)
            const point=item.mapToItem(root.contentItem,0,0)
            return Qt.rect(point.x,point.y,item.width,item.height)
        }
        return Qt.rect(0,0,0,0)
    }
    function shareSelection() { shareItemsAt(selectedItems(),selectedId) }
    function shareItemsAt(ids,id) {
        const anchor=shareAnchor(id)
        if(anchor.width===0) return
        sharingActive=true
        if(!history.shareItems(ids,root,anchor)) sharingActive=false
    }
    readonly property bool searching: search.activeFocus || search.text.length>0
    readonly property var searchTypes: [{id:"data",name:"Unknown"},{id:"image",name:"Image"},{id:"color",name:"Color"},{id:"file",name:"File"},{id:"link",name:"Link"},{id:"text",name:"Text"}]
    readonly property string typePrefix: search.text.trim().toLowerCase()
    readonly property var suggestedType: typePrefix ? searchTypes.find(type => type.name.toLowerCase().startsWith(typePrefix)) : null
    property string searchType: ""
    property bool pendingSearchPaste: false
    property bool relatedSlotReserved: false
    readonly property bool quickPasteHeld: visible && !panelClosing && desktop && Boolean(desktop.keyboardModifiers & preferences.values.quickPasteModifier)
    Component.onCompleted: if(desktop) desktop.trackKeyboardModifiers(root)
    signal quickPasteRequested(int index,bool plain)
    onQuickPasteRequested: function(index,plain) { history.pasteItems([history.idAt(index)],plain) }
    property string pendingRenameId: ""
    property string menuItemId: ""
    property string menuKind: ""
    property var menuIds: []
    function captureContext(index) {
        const id=history.idAt(index)
        if(!selection.includes(id)) choose(index,0)
        menuItemId=id; menuKind=history.kindAt(index); menuIds=selectedItems().slice()
    }
    function pasteSearchResult() {
        if(!pendingSearchPaste || history.loading || history.query!==search.text) return
        if(!history.idAt(0) && historyIntelligence.searching) return
        pendingSearchPaste=false
        const id=history.idAt(0); if(id) history.paste(id)
    }
    function acceptSearch() {
        searchDelay.stop();
        if(root.suggestedType) { root.applySearch(); return }
        history.query=search.text; pendingSearchPaste=true; pasteSearchResult()
    }
    function applySearch() {
        const type=root.suggestedType
        if(root.searchType && !type) history.kindFilter=""
        root.searchType=type ? type.id : ""
        if(type) history.kindFilter=type.id
        history.query=type ? "" : search.text
    }
    property string menuBoard: ""
    property var selection: []
    property int selectionAnchor: 0
    function selectedItems() { return selection.length ? selection : (selectedId ? [selectedId] : []) }
    function choose(index,modifiers) {
        const id=history.idAt(index)
        if(!id) return
        if(modifiers & Qt.ShiftModifier) {
            let ids=[]; for(let n=Math.min(index,selectionAnchor);n<=Math.max(index,selectionAnchor);n++) ids.push(history.idAt(n))
            selection=ids
        } else if(modifiers & Qt.ControlModifier) {
            let ids=selection.slice(); const pos=ids.indexOf(id); if(pos>=0) ids.splice(pos,1); else ids.push(id); selection=ids; selectionAnchor=index
        } else { selection=[id]; selectionAnchor=index }
        cards.currentIndex=selection.length ? index : -1; cards.forceActiveFocus()
    }
    property string editingBoard: ""
    function focusSearch() { cards.forceActiveFocus() }
    TapHandler {
        parent: root.contentItem
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        gesturePolicy: TapHandler.DragThreshold
        onPressedChanged: if(pressed && search.activeFocus) {
            const position=point.scenePosition
            if(!search.contains(search.mapFromItem(null,position.x,position.y))) cards.forceActiveFocus()
        }
        onTapped: function(eventPoint) { boardTabs.finishOutside(eventPoint.scenePosition) }
    }
    function openSearch() { boardTabs.finishEditing(); search.forceActiveFocus() }
    function renameItem(id) {
        for(let index=0;index<cards.count;index++) if(history.idAt(index)===id) {
            cards.positionViewAtIndex(index,ListView.Contain)
            Qt.callLater(()=> { const item=cards.itemAtIndex(index); if(item && item.clipId===id) item.beginRename() })
            return
        }
    }
    function editText(existing,id=selectedId) {
        editor.itemId = existing ? id : ""
        if(existing) editor.loadHtml(history.editorHtml(id)); else editor.loadText("")
        editor.show(); editor.raise(); editor.requestActivate()
    }
    property bool previewOpened: false
    function updatePreview(id=selectedId) {
        if(!id) { desktop.closePreview(); return }
        const item=cards.itemAtIndex(cards.currentIndex)
        if(!item) return
        const point=item.mapToItem(root.contentItem,0,0)
        previewOpened=history.showPreview(id,root,Qt.rect(point.x,point.y,item.width,item.height),root.dark)
        if(!previewOpened && Qt.platform.os!=="osx") {
            preview.imageSource=history.kindAt(cards.currentIndex)==="image" ? "image://clips/"+id : ""
            preview.sizeLabel=history.itemSizeText(id)
            preview.loadText(history.fullText(id));preview.show();preview.raise();preview.requestActivate()
        }
    }
    function previewItem(id=selectedId,kind=history.kindAt(cards.currentIndex)) {
        if(previewOpened) { desktop.closePreview();return }
        updatePreview(id)
    }
    onVisibleChanged: {
        historyIntelligence.panelVisible=visible
        if(visible) relatedSlotReserved=historyIntelligence.related.length>0
        else {boardTabs.finishEditing();pendingSearchPaste=false;if(desktop) desktop.closePreview()}
    }
    Connections {target:historyIntelligence;function onChanged() {root.pasteSearchResult()}}
    onClosing: function(close) { close.accepted = false; dismissPanel() }
    Shortcut { sequence: "Escape"; enabled: !boardTabs.editingId; onActivated: { root.pendingSearchPaste=false; if(previewOpened) desktop.closePreview(); else if(searching) { search.text=""; cards.forceActiveFocus() } else root.dismissPanel() } }
    Shortcut { sequences: [StandardKey.Find]; onActivated: root.openSearch() }
    Shortcut { sequences: [StandardKey.Undo]; enabled: history.canUndo; onActivated: history.undoDelete() }
    Shortcut { sequence: "Ctrl+N"; onActivated: root.editText(false) }
    Shortcut { sequence: "Ctrl+Shift+V"; onActivated: history.paste(root.selectedId,true) }
    Instantiator {
        model: 18
        delegate: Shortcut {
            required property int index
            sequence: preferences.keySequence(Qt.Key_1+index%9,preferences.values.quickPasteModifier | (index>=9 ? preferences.values.plainModifier : 0))
            enabled: root.visible && !root.panelClosing && index%9<cards.count && !boardTabs.editingId && (!root.activeFocusItem || root.activeFocusItem.objectName!=="renameField")
            autoRepeat: false
            onActivated: root.quickPasteRequested(index%9,index>=9)
        }
    }
    readonly property bool useNativeSettings: typeof nativeSettings!=="undefined" && nativeSettings!==null
    readonly property var settingsWindow: useNativeSettings ? nativeSettings : settingsLoader.item
    readonly property bool settingsVisible: (settingsWindow && settingsWindow.visible) || aiWindow.visible || wikiWindow.visible
    function openWiki(ids) {
        if(wikiWindow.dirty || localWiki.busy) {wikiWindow.reveal();return}
        if(ids.length) {const sources=history.aiSources(ids);if(!sources.length || !localWiki.collect(sources)) return}
        root.dismissPanel();wikiWindow.reveal()
    }
    function openAi(ids) {
        const sources=history.aiSources(ids)
        if(!sources.length) return
        aiWindow.openSources(sources);root.dismissPanel()
    }
    property bool returnToAi: false
    function openSettings() {
        if(aiWindow.visible) {returnToAi=true;aiWindow.hide()}
        root.dismissPanel();settingsWindow.show()
        if(!useNativeSettings) {settingsWindow.raise();settingsWindow.requestActivate()}
    }
    Connections {
        target: settingsWindow
        function onVisibleChanged() {
            if(!settingsWindow.visible && root.returnToAi) {
                root.returnToAi=false;aiWindow.show();aiWindow.raise();aiWindow.requestActivate()
            }
        }
    }
    function cycleBoard(direction) {
        const ids=[""].concat(history.boards.map(b=>b.id))
        const index=ids.indexOf(history.boardId)
        history.boardId=ids[(index+direction+ids.length)%ids.length]
    }
    Shortcut { sequence: preferences.values.nextBoardShortcut; onActivated: root.cycleBoard(1) }
    Shortcut { sequence: preferences.values.previousBoardShortcut; onActivated: root.cycleBoard(-1) }
    component IconButton: ToolButton {
        implicitWidth: 32; implicitHeight: 30
        icon.width: 17; icon.height: 17; icon.color: root.muted
        display: AbstractButton.IconOnly
        background: Rectangle { radius: 6; color: parent.down ? root.line : "transparent" }
        Accessible.name: text
    }
    Rectangle {
        objectName: "panelFrame"; anchors.fill: parent; radius: root.cornerRadius; color: root.nativeGlass ? "transparent" : root.surface; border.color: root.dark ? "#16ffffff" : "#26000000"; border.width: root.nativeGlass ? 0 : 1
        Item {
            id: toolbar; objectName: "shelfToolbar"
            height: 60; anchors.left: parent.left; anchors.right: parent.right
            Row {
                id: navigation; objectName: "toolbarControls"; anchors.centerIn: parent; anchors.alignWhenCentered: false; spacing: 18; height: 32
                TextField {
                    id: search; objectName: "searchField"; width: root.searching ? 180 : 28; height: parent.height
                    placeholderText: root.searching ? "搜索..." : ""; font.family: systemUiFont.family; font.pixelSize: 13; color: root.ink; placeholderTextColor: root.muted
                    leftPadding: root.searching ? 30 : 28; selectByMouse: true
                    verticalAlignment: TextInput.AlignVCenter; topPadding: 0; bottomPadding: 0
                    HoverHandler { id: searchHover }
                    background: Rectangle { anchors.centerIn: parent; width: parent.width; height: 28; radius: height/2; color: root.searching ? (root.dark ? "#263c424d" : "#14313b48") : searchHover.hovered ? root.toolbarHover : "transparent"; border.width: search.activeFocus ? 1 : 0; border.color: root.accent }
                    IconButton { text: "搜索"; padding: 0; icon.source: "icons/search.svg"; icon.color: root.dark ? "#dfdfe0" : "#383a3d"; x: 4; anchors.verticalCenter: parent.verticalCenter; width: 20; height: width; icon.width: width; icon.height: height; background: null; onClicked: root.openSearch() }
                    onActiveFocusChanged: if(activeFocus) boardTabs.finishEditing()
                    onTextChanged: { root.pendingSearchPaste=false; searchDelay.restart() }
                    onAccepted: root.acceptSearch()
                    Keys.onDownPressed: cards.forceActiveFocus()
                    Accessible.name: "搜索历史记录"
                }
                BoardTabs {
                    id: boardTabs; objectName: "boardTabs"; dark: root.dark; unit: root.designScale
                    height: parent.height
                    width: Math.min(implicitWidth,root.width-search.width-navigation.spacing-112)
                    onManageRequested: function(board,menuX,menuY) { root.menuBoard=board; boardMenu.popup(menuX,menuY) }
                }

            }
            ToolButton {
                objectName: "moreButton"
                hoverEnabled: true
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                width: 32; height: 32; text: "更多"; Accessible.name: text
                display: AbstractButton.IconOnly
                icon.width: 21; icon.height: 21; icon.source: "icons/gear.svg"; icon.color: root.muted
                background: Rectangle { anchors.centerIn: parent; width: 28; height: 28; radius: height/2; color: parent.down ? (root.dark ? "#18ffffff" : "#18000000") : parent.hovered ? root.toolbarHover : "transparent"; border.width: parent.visualFocus ? 1 : 0; border.color: root.accent }
                onClicked: moreMenu.popup()
            }
            Timer { id: searchDelay; interval: 100; onTriggered: root.applySearch() }
            RectangularShadow {
                objectName: "typeSuggestionShadow"
                visible: typeSuggestion.visible
                x: typeSuggestion.x; y: typeSuggestion.y; width: typeSuggestion.width; height: typeSuggestion.height; z: 19
                radius: 10; blur: 9; spread: 0; offset: Qt.vector2d(0,2)
                color: root.dark ? "#50000000" : "#30000000"
            }
            Rectangle {
                id: typeSuggestion; objectName: "searchTypeSuggestion"
                property string typeName: root.suggestedType ? root.suggestedType.name : ""
                visible: search.activeFocus && !!root.suggestedType
                x: navigation.x+search.x-8; y: 43; width: 120; height: 34; z: 20
                radius: 10; border.width: 1; border.color: root.dark ? "#55575a" : "#878b90"
                gradient: Gradient {
                    GradientStop { position: 0; color: root.dark ? "#f0212325" : "#f9f9fafb" }
                    GradientStop { position: 1; color: root.dark ? "#e5181a1c" : "#f3f2f3f5" }
                }
                Rectangle { anchors.fill: parent; anchors.margins: 1; radius: 9; color: "transparent"; border.width: 1; border.color: root.dark ? "#19ffffff" : "#27ffffff" }
                Row {
                    x: 14; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                    Image { visible: !!root.suggestedType && root.suggestedType.id==="image"; source: root.dark ? "icons/image.svg" : "icons/image-light.svg"; width: visible ? 16 : 0; height: 16; sourceSize: Qt.size(32,32) }
                    Text { visible: !root.suggestedType || root.suggestedType.id!=="image"; text: root.suggestedType && root.suggestedType.id==="color" ? "●" : root.suggestedType && root.suggestedType.id==="link" ? "↗" : "▤"; color: root.ink; font.pixelSize: 17 }
                    Text { text: typeSuggestion.typeName; color: root.dark ? "#e7e8e9" : root.ink; font.family: systemUiFont.family; font.pixelSize: 15; font.weight: Font.Medium }
                }
                TapHandler { onTapped: { root.applySearch(); cards.forceActiveFocus() } }
                Accessible.role: Accessible.Button
                Accessible.name: typeSuggestion.typeName
            }
            Rectangle { anchors.bottom: parent.bottom; x: 8*root.designScale; width: parent.width-16*root.designScale; height: 1; color: root.dark ? "#10ffffff" : "#2435404e" }
            Rectangle { visible: history.paused; width: 6; height: 6; radius: 3; color: "#ffbc4a"; x: 18; anchors.verticalCenter: parent.verticalCenter; Accessible.name: "已暂停记录" }
        }
        RelatedClips {
            id:relatedClips;records:historyIntelligence.related;dark:root.dark
            visible:root.relatedSlotReserved && search.text.length===0
            x:12;y:toolbar.height+12;width:240;height:240
            onPasteRequested:function(clipId) {history.paste(clipId)}
        }
        ListView {
            id: cards; objectName: "historyList"
            anchors { top: toolbar.bottom; bottom: parent.bottom; left: parent.left; right: parent.right; leftMargin: relatedClips.visible?276:12; rightMargin: 12; topMargin: 12; bottomMargin: 12 }
            orientation: ListView.Horizontal; model: history; spacing: 24; clip: true
            boundsBehavior: Flickable.StopAtBounds; reuseItems: true; cacheBuffer: 440
            highlightMoveDuration: 0; keyNavigationEnabled: true
            onCurrentIndexChanged: if(root.previewOpened) desktop.closePreview()
            WheelHandler {
                target: null
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: function(event) {
                    const precise=event.pixelDelta.x!==0 || event.pixelDelta.y!==0
                    const delta=precise ? event.pixelDelta : event.angleDelta
                    const movement=Math.abs(delta.x)>Math.abs(delta.y) ? delta.x : delta.y
                    const distance=precise ? movement : movement/120*60
                    cards.cancelFlick()
                    const end=cards.originX+Math.max(0,cards.contentWidth-cards.width)
                    cards.contentX=Math.max(cards.originX,Math.min(end,cards.contentX-distance))
                    event.accepted=true
                }
            }
            ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded; height: 4 }
            Keys.onLeftPressed: function(event) { root.choose(Math.max(0,cards.currentIndex-1),event.modifiers) }
            Keys.onRightPressed: function(event) { root.choose(Math.min(cards.count-1,cards.currentIndex+1),event.modifiers) }
            Keys.onReturnPressed: if(root.selectedId) history.pasteItems(root.selectedItems())
            Keys.onSpacePressed: if(root.selectedId) root.previewItem()
            Keys.onDeletePressed: if(root.selectedId) history.removeItems(root.selectedItems())
            Keys.onPressed: function(event) {
                if(event.key===Qt.Key_Backspace) { if(root.selectedId) history.removeItems(root.selectedItems()); event.accepted=true }
                else if(event.key===Qt.Key_C && (event.modifiers & Qt.ControlModifier)) { history.copyItems(root.selectedItems()); event.accepted=true }
                else if(event.text && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) { root.openSearch(); search.text+=event.text; event.accepted=true }
            }
            delegate: ClipCard {
                required property int imageVersion
                required property string imageDimensions
                required property string itemSize
                imageRevision: imageVersion
                dimensions: imageDimensions
                sizeLabel: itemSize
                required property int index
                width: 240; height: 240
                unit: root.designScale; itemSpacing: cards.spacing
                dark: root.dark; selected: root.selection.length ? root.selection.includes(clipId) : ListView.isCurrentItem
                quickPasteNumber: index<9 ? index+1 : 0
                showQuickPaste: root.quickPasteHeld
                onChosen: function(modifiers) {
                    if(modifiers===Qt.NoModifier && root.selection.length>1 && root.selection.includes(clipId)) {
                        cards.currentIndex=index; cards.forceActiveFocus()
                    } else root.choose(index,modifiers)
                }
                onActivated: history.pasteItems(root.selectedItems())
                onDragRequested: {
                    if(!root.selectedItems().includes(clipId)) root.choose(index,0)
                    const ids=root.selectedItems().slice()
                    history.startDragItems(ids,root)
                }
                onContextRequested: { root.captureContext(index); Qt.callLater(()=>contextMenu.popup()) }
            }
            Column {
                anchors.centerIn: parent; spacing: 8; visible: cards.count===0
                Text { anchors.horizontalCenter: parent.horizontalCenter; text: history.loading || historyIntelligence.searching ? "正在搜索…" : history.query ? "没有找到匹配内容" : history.pinnedOnly || history.boardId ? "把常用内容收藏在这里" : "复制一次，随时找回"; font.pixelSize: 18; color: root.ink }
                Text { anchors.horizontalCenter: parent.horizontalCenter; text: history.paused ? "记录已暂停" : "文本、图片、链接和文件"; font.pixelSize: 12; color: root.muted }
            }
        }
    }
    Rectangle {
        id: toast; visible: false; anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 18
        width: Math.min(root.width-48,toastText.implicitWidth+28); height: toastText.implicitHeight+18; radius: 8; color: root.card
        border.width: 1; border.color: root.dark ? "#24ffffff" : "#1a000000"
        Text { id: toastText; anchors.fill: parent; anchors.margins: 9; text: history.status; color: root.ink; font.pixelSize: 12; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter; textFormat: Text.PlainText }
        Timer { id: toastTimer; interval: 4500; onTriggered: toast.visible=false }
    }
    DropArea {
        anchors.fill: parent; anchors.topMargin: toolbar.height
        onDropped: function(drop) { if(history.draggedIds.length || drop.formats.includes("application/x-aitools-clipboard-origin")) { drop.accepted=false; return } if(drop.hasText || drop.hasUrls || drop.hasHtml) { history.importDrop(drop.text,drop.urls,drop.html); drop.acceptProposedAction() } }
    }
    Connections {
        target: desktop
        function onPreviewClosed() { root.previewOpened=false; cards.forceActiveFocus() }
        function onPreviewNavigate(direction) {
            root.choose(Math.max(0,Math.min(cards.count-1,cards.currentIndex+direction)),0)
            cards.positionViewAtIndex(cards.currentIndex,ListView.Contain)
        }
        function onPreviewAction(id,action) {
            if(action==="edit") { if(!history.editPreviewImage(id,root.dark)) { desktop.closePreview(); root.editText(true,id) } }
            else if(action==="createBoard") { desktop.closePreview(); root.editingBoard=""; boardName.text=""; boardDialog.open() }
            else if(action.startsWith("board:")) history.moveToBoard(id,action.slice(6))
        }
    }
    Connections {
        target: history
        function onModelReset() { root.selection=[]; cards.currentIndex=history.idAt(0) ? 0 : -1 }
        function onTotalChanged() { root.selection=[]; cards.currentIndex=history.idAt(0) ? 0 : -1 }
        function onFilterChanged() { root.pendingSearchPaste=false }
        function onLoadingChanged() { root.pasteSearchResult() }
        function onSemanticResultsAdded() {
            if(cards.currentIndex<0 && history.idAt(0)) cards.currentIndex=0
            root.pasteSearchResult()
        }
        function onRecognized(text) { preview.imageSource=""; preview.loadText(text); preview.show(); preview.raise(); preview.requestActivate() }
        function onStatusChanged() { toast.visible=history.status.length>0; toastTimer.restart() }
    }
    Menu {
        popupType: Popup.Native
        id: contextMenu
        function finishRename() {
            if(!visible && root.pendingRenameId) { const id=root.pendingRenameId; root.pendingRenameId=""; Qt.callLater(()=>root.renameItem(id)) }
        }
        onClosed: finishRename()
        MenuItem { text: "粘贴"; onTriggered: history.pasteItems(root.menuIds) }
        MenuItem { objectName: "aiActionMenu"; text: root.menuIds.length>1 ? "AI 多条合成…" : "AI 粘贴…"; onTriggered: root.openAi(root.menuIds) }
        MenuItem { objectName: "wikiCollectAction"; text: "加入本地 Wiki…"; onTriggered: root.openWiki(root.menuIds) }
        MenuItem { text: "粘贴为纯文本"; onTriggered: history.pasteItems(root.menuIds,true) }
        MenuItem { text: root.menuIds.length>1 ? "复制所选记录" : "复制"; onTriggered: history.copyItems(root.menuIds) }
        MenuSeparator {}
        MenuItem { text: "预览"; onTriggered: root.previewItem(root.menuItemId,root.menuKind) }
        MenuItem { text: history.recognizing ? "正在识别…" : "识别图片文字"; enabled: !history.recognizing && root.menuKind==="image"; onTriggered: history.recognizeText(root.menuItemId) }
        MenuItem { text: "编辑文本…"; enabled: ["text","link","color"].includes(root.menuKind); onTriggered: root.editText(true,root.menuItemId) }
        MenuItem { objectName: "renameAction"; text: "重命名…"; onTriggered: { root.pendingRenameId=root.menuItemId; contextMenu.finishRename() } }
        MenuItem { text: "收藏 / 取消收藏"; onTriggered: history.togglePin(root.menuItemId) }
        Menu {
        popupType: Popup.Native
            id: pinMenu
            title: "移到收藏夹"
            Instantiator {
                model: history.boards
                delegate: MenuItem { required property var modelData; text: modelData.name; onTriggered: history.moveItemsToBoard(root.menuIds,modelData.id) }
                onObjectAdded: function(index,object) { pinMenu.insertItem(index,object) }
                onObjectRemoved: function(index,object) { pinMenu.removeItem(object) }
            }
            MenuItem { text: "移出收藏夹"; onTriggered: history.moveItemsToBoard(root.menuIds,"") }
        }
        MenuItem { text: "分享…"; onTriggered: root.shareItemsAt(root.menuIds,root.menuItemId) }
        MenuItem { text: "加入粘贴队列"; onTriggered: { for(const id of root.menuIds) history.enqueue(id) } }
        MenuSeparator {}
        MenuItem { text: root.menuIds.length>1 ? "删除所选 "+root.menuIds.length+" 条" : "删除"; onTriggered: history.removeItems(root.menuIds) }
    }
    Menu {
        popupType: Popup.Native
        id: createMenu
        MenuItem { text: "新建文本…"; onTriggered: root.editText(false) }
        MenuItem { text: "新建收藏夹…"; onTriggered: { root.editingBoard=""; boardName.text=""; boardDialog.open() } }
    }
    BoardMenu {
        id: boardMenu; objectName: "boardMenu"; dark: root.dark; boardId: root.menuBoard
        onRenameRequested: Qt.callLater(()=>boardTabs.beginRename(root.menuBoard))
    }
    Menu {
        popupType: Popup.Native
        id: moreMenu
        MenuItem { text: history.paused ? "继续记录" : "暂停记录"; onTriggered: history.paused=!history.paused }
        MenuItem { text: "暂停一小时"; onTriggered: { preferences.setValue("pauseUntil",Date.now()+3600000); history.paused=true } }
        MenuItem { text: "设置…"; onTriggered: root.openSettings() }
        MenuItem { objectName: "wikiBrowseAction"; text: "个人 Wiki…"; onTriggered: root.openWiki([]) }
        Menu {
            title:"本地语义检索";popupType:Popup.Native
            MenuItem {text:"后台分析与相关推荐";checkable:true;checked:preferences.values.semanticHistory;onTriggered:preferences.setValue("semanticHistory",!preferences.values.semanticHistory)}
            MenuItem {text:historyIntelligence.status || "在本机处理已记录的内容";enabled:false}
            MenuItem {text:"本地模型…";onTriggered:root.openWiki([])}
        }
        MenuItem { text: "撤销删除"; enabled: history.canUndo; onTriggered: history.undoDelete() }
        Menu {
        popupType: Popup.Native
            title: "粘贴队列 · " + history.queueCount
            MenuItem { text: history.stackRecording ? "停止连续收集" : "开始连续收集"; onTriggered: history.stackRecording=!history.stackRecording }
            MenuItem { objectName: "pasteNextAction"; text: "粘贴下一条    "+preferences.shortcutLabel(preferences.values.stackShortcut); enabled: history.queueCount>0; onTriggered: history.pasteNext() }
            MenuItem { text: "反转顺序"; enabled: history.queueCount>1; onTriggered: history.reverseQueue() }
            MenuItem { text: "清空队列"; enabled: history.queueCount>0; onTriggered: history.clearQueue() }
        }
        MenuSeparator {}
        MenuItem { text: "导入归档…"; onTriggered: importDialog.open() }
        MenuItem { text: "导出归档…"; onTriggered: exportDialog.open() }
        MenuSeparator {}
        Menu {
        popupType: Popup.Native
            title: "按类型筛选"
            Repeater {
                model: [{id:"",name:"全部类型"},{id:"text",name:"文本"},{id:"image",name:"图片"},{id:"file",name:"文件"},{id:"link",name:"链接"},{id:"color",name:"颜色"},{id:"data",name:"未知"}]
                MenuItem { required property var modelData; text: modelData.name; checkable: true; checked: history.kindFilter===modelData.id; onTriggered: history.kindFilter=modelData.id }
            }
        }
        MenuItem { text: "收起    "+preferences.shortcutLabel("Esc"); onTriggered: root.dismissPanel() }
    }
    Dialog {
        id: boardDialog; property string boardColor: "#ffb638"; title: root.editingBoard ? "重命名收藏夹" : "新建收藏夹"; anchors.centerIn: parent; width: 320
        modal: true; standardButtons: Dialog.Save | Dialog.Cancel
        onOpened: { standardButton(Dialog.Save).text="保存"; standardButton(Dialog.Cancel).text="取消"; boardName.forceActiveFocus() }
        onAccepted: { if(root.editingBoard) history.renameBoard(root.editingBoard,boardName.text,boardDialog.boardColor); else history.createBoard(boardName.text,"#ffb638") }
        TextField { id: boardName; width: parent.width; placeholderText: "收藏夹名称"; maximumLength: 80; selectByMouse: true; Accessible.name: "收藏夹名称" }
    }
    FileDialog { id: importDialog; title: "导入 ClipMind 归档"; nameFilters: ["ClipMind (*.aiclip)"]; onAccepted: history.importFile(selectedFile) }
    FileDialog { id: exportDialog; title: "导出 ClipMind 归档"; fileMode: FileDialog.SaveFile; defaultSuffix: "aiclip"; nameFilters: ["ClipMind (*.aiclip)"]; onAccepted: history.exportFile(selectedFile) }
    WikiWindow { id: wikiWindow; dark: root.dark }
    Loader { id: settingsLoader; active: !root.useNativeSettings; sourceComponent: Component { SettingsWindow { dark: root.dark } } }
    AiWindow { id: aiWindow; dark: root.dark; onConfigureRequested: {settingsWindow.page=3;root.openSettings()} }
    TextWindow { id: editor; dark: root.dark }
    TextWindow { id: preview; dark: root.dark; readOnly: true }
}
