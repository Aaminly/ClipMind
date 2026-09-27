import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic

Item {
    id: tile
    property int imageRevision: 0
    property string dimensions: ""
    property string sizeLabel: ""
    required property string clipId
    required property string title
    required property string preview
    required property string kind
    required property string sourceId
    required property string sourceApp
    required property string timeLabel
    required property bool pinned
    property bool dark: false
    property bool selected: false
    property bool renaming: false
    property int quickPasteNumber: 0
    property bool showQuickPaste: false
    function beginRename() { renameField.text=tile.title; renaming=true; renameField.forceActiveFocus(); renameField.selectAll() }
    function saveRename() { if(!renaming) return; if(history.renameItem(clipId,renameField.text)) renaming=false }

    signal chosen(int modifiers)
    signal activated()
    signal dragRequested()
    signal contextRequested()
    property real unit: 1
    property real itemSpacing: 0
    readonly property real horizontalInset: 36*unit
    readonly property bool codeSnippet: kind==="text" && /(^|\n)\s*(const |let |var |import |def |function |class |SELECT )/.test(preview)
    readonly property string displayTitle: fileTitle()
    readonly property string fileExtension: {
        const dot=displayTitle.lastIndexOf(".")
        return dot>0 && dot<displayTitle.length-1 ? displayTitle.slice(dot+1).toLowerCase() : ""
    }
    function fileTitle() {
        // Finder file-reference URLs contain an object ID, not a filename or extension.
        if(kind==="file" && (title.startsWith("file:///.file/id=") || preview.startsWith("file:///.file/id="))) return ""
        if(kind!=="file" || (title && !title.startsWith("file:") && title!=="文件" && title!=="文件 / 数据")) return title
        try { return decodeURIComponent(preview.split("\n")[0].split("/").pop().trim()) || title }
        catch(error) { return title }
    }
    function codeMarkup(value) {
        return value.replace(/&/g,"&amp;").replace(/</g,"&lt;").replace(/>/g,"&gt;")
            .replace(/('[^'\n]*'|"[^"\n]*"|\b\d+(?:\.\d+)?\b|\b(?:const|let|var|function|return|import|class|def)\b)/g,
                     token => '<font color="'+(/^(const|let|var|function|return|import|class|def)$/.test(token) ? (tile.dark ? '#78aaff' : '#2672ff') : '#fa5c55')+'">'+token+'</font>')
            .replace(/\n/g,"<br>")
    }
    readonly property color ink: dark ? "#f5f5f7" : "#101216"
    readonly property color secondary: dark ? "#c9cbd1" : "#303844"
    Accessible.role: renaming ? Accessible.Grouping : Accessible.Button
    Accessible.selected: tile.selected
    Accessible.name: title + "，" + sourceApp + (pinned ? "，已收藏" : "")
    Accessible.onPressAction: tile.chosen(0)
    TapHandler { enabled: !tile.renaming; onTapped: tile.chosen(point.modifiers); onDoubleTapped: tile.activated() }
    DragHandler { enabled: !tile.renaming && history.draggedIds.length===0; target: null; onActiveChanged: if(active) tile.dragRequested() }
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: tile.contextRequested() }
    Rectangle { anchors.fill: parent; radius: 12*tile.unit; color: tile.selected ? (tile.dark ? "#2e629be8" : "#302f6fb3") : "transparent" }
    Rectangle { objectName: "cardDivider"; x: parent.width+tile.itemSpacing/2-width/2; anchors.verticalCenter: parent.verticalCenter; height: parent.height-28*tile.unit; width: 1; color: tile.dark ? "#12ffffff" : "#2e35404e" }
    Item {
        id: byline; objectName: "sourceByline"; x: tile.horizontalInset; y: 20*tile.unit; width: parent.width-2*tile.horizontalInset; height: 36*tile.unit
        Image { id: appIcon; width: 34*tile.unit; height: width; anchors.verticalCenter: parent.verticalCenter; source: tile.sourceId==="tools.ai.clipboard" ? "qrc:/brand/clipmind-64.png" : tile.sourceId ? "image://sources/"+encodeURIComponent(tile.sourceId) : ""; sourceSize: Qt.size(80,80); fillMode: Image.PreserveAspectFit }
        Rectangle { visible: appIcon.status!==Image.Ready; width: appIcon.width; height: width; radius: 6*tile.unit; color: tile.dark ? "#404753" : "#f2f3f6"; Text { anchors.centerIn: parent; text: "≡"; color: tile.secondary; font.pixelSize: 28*tile.unit } }
        Text { x: 46*tile.unit; width: Math.max(0,parent.width-time.width-x-12*tile.unit); anchors.verticalCenter: parent.verticalCenter; text: tile.sourceId==="tools.ai.clipboard" ? "ClipMind" : tile.sourceApp || "文本"; color: tile.secondary; font.pixelSize: 18*tile.unit; elide: Text.ElideRight; textFormat: Text.PlainText }
        Text { id: time; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: tile.timeLabel; opacity: tile.dark ? 0.72 : 1; color: tile.secondary; font.pixelSize: 18*tile.unit }
    }
    Item {
        objectName: "cardContent"; x: tile.horizontalInset; y: 77*tile.unit; width: parent.width-2*tile.horizontalInset; height: parent.height-y-61*tile.unit; clip: true
        TextField {
            id: renameField; objectName: "renameField"; visible: tile.renaming; z: 2
            width: parent.width; height: 36*tile.unit; font.pixelSize: 25*tile.unit; color: tile.ink
            selectByMouse: true; maximumLength: 200; leftPadding: 2; rightPadding: 2
            background: Rectangle { radius: 3; color: tile.dark ? "#343841" : "white"; border.color: "#3898ff" }
            onAccepted: tile.saveRename()
            onActiveFocusChanged: if(!activeFocus && tile.renaming) tile.saveRename()
            Keys.onShortcutOverride: function(event) { if(event.key===Qt.Key_Escape) event.accepted=true }
            Keys.onEscapePressed: { tile.renaming=false; tile.forceActiveFocus() }
            Accessible.name: "重命名记录"
        }
        Text {
            objectName: "clipBody"; anchors.fill: parent
            visible: tile.kind!=="image" && tile.kind!=="color" && tile.kind!=="file"; text: tile.codeSnippet ? tile.codeMarkup(tile.preview) : tile.preview
            color: tile.dark && !tile.codeSnippet ? tile.secondary : tile.ink; font.pixelSize: (tile.codeSnippet ? 20 : 21)*tile.unit; lineHeightMode: Text.FixedHeight; lineHeight: 33*tile.unit
            font.family: tile.codeSnippet ? "Menlo" : Qt.application.font.family; wrapMode: tile.codeSnippet ? Text.NoWrap : Text.Wrap; textFormat: tile.codeSnippet ? Text.StyledText : Text.PlainText; elide: Text.ElideRight
        }
        Image {
            id: thumbnail; objectName: "clipImage"; anchors.fill: parent
            visible: tile.kind==="image" || tile.kind==="file"; source: visible ? "image://clips/"+tile.clipId+"?v="+tile.imageRevision : ""; asynchronous: true; sourceSize: Qt.size(600,400); fillMode: Image.PreserveAspectFit
            Text { anchors.centerIn: parent; visible: tile.kind==="image" && parent.status===Image.Error; text: "预览不可用"; color: tile.secondary; font.pixelSize: 18*tile.unit }
        }
        Image {
            visible: tile.kind==="file" && thumbnail.status!==Image.Ready; anchors.centerIn: parent; width: 120*tile.unit; height: Math.min(parent.height,154*tile.unit)
            source: visible ? "image://sources/filetype:"+tile.fileExtension : ""; sourceSize: Qt.size(240,308); fillMode: Image.PreserveAspectFit
        }
        Rectangle {
            anchors.fill: parent; radius: 8*tile.unit; visible: tile.kind==="color"; color: visible ? (tile.preview.trim().startsWith("#") ? tile.preview.trim() : "#"+tile.preview.trim()) : "transparent"
        }
    }
    Text { objectName: "clipMetadata"; visible: ((tile.kind!=="image" && !(tile.kind==="file" && thumbnail.status===Image.Ready)) || tile.dimensions.length>0) && text.length>0; x: tile.horizontalInset; anchors.bottom: parent.bottom; anchors.bottomMargin: 25*tile.unit; text: (tile.kind==="image" || tile.kind==="file") && thumbnail.status===Image.Ready ? tile.dimensions : tile.codeSnippet ? tile.preview.split("\n").length+" 行代码" : tile.kind==="file" ? tile.fileExtension.toUpperCase() : tile.preview.length+(tile.preview.length>=1200 ? "+" : "")+" 个字符"; font.pixelSize: 18*tile.unit; color: tile.secondary }
    Text { objectName: "itemSize"; visible: tile.sizeLabel.length>0; anchors.right: parent.right; anchors.rightMargin: tile.horizontalInset; anchors.bottom: parent.bottom; anchors.bottomMargin: 25*tile.unit; text: tile.sizeLabel; font.pixelSize: 18*tile.unit; color: tile.secondary }
    Rectangle {
        objectName: "quickPasteBadge"
        visible: tile.showQuickPaste && tile.quickPasteNumber>0 && !tile.renaming
        anchors.right: parent.right; anchors.rightMargin: tile.horizontalInset
        anchors.bottom: parent.bottom; anchors.bottomMargin: 21*tile.unit
        width: 18; height: 18; radius: 4
        color: "#252729"
        Text { anchors.centerIn: parent; text: tile.quickPasteNumber; color: "#cccccc"; font.pixelSize: 11; font.weight: Font.Medium }
        Accessible.role: Accessible.StaticText
        Accessible.name: "快速粘贴 "+tile.quickPasteNumber
    }
}
