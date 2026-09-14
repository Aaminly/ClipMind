import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import QtQuick.Dialogs as NativeDialogs
Window {
    id: root
    width: 680; height: 600; minimumWidth: 680; minimumHeight: 600
    title: "ClipMind 设置"; flags: Qt.Window | Qt.FramelessWindowHint
    objectName: "settingsWindow"
    readonly property string uiFont: Qt.platform.os==="osx" ? "PingFang SC" : "Segoe UI"
    property bool nativeGlass: false
    readonly property real cornerRadius: 26
    property bool dark: false
    property int page: 0
    property string selectedExcludedApp: ""
    property string feedback: ""
    readonly property color ink: dark ? "#dedede" : "#262932"
    readonly property color muted: dark ? "#a0a1a3" : "#697080"
    color: "transparent"
    Rectangle { anchors.fill: parent; radius: root.cornerRadius; color: root.nativeGlass ? "transparent" : (root.dark ? "#1e2022" : "#f5f5f7"); border.width: root.nativeGlass ? 0 : 1; border.color: root.dark ? "#535557" : "#d6d8de" }
    onVisibleChanged: if(visible && desktop) {desktop.keepWindowOnScreen(root);preferences.setValue("launchAtLogin",desktop.launchAtLogin())}
    function saveShortcut(key,value) {
        feedback=preferences.shortcutConflict(value,key)
        if(feedback) { conflict.open(); return false }
        const previous=preferences.values[key]
        if(desktop && !desktop.setShortcut(value,key==="stackShortcut",key!=="shortcut" && key!=="stackShortcut")) { feedback=desktop.lastError(); conflict.open(); return false }
        if(!preferences.setValue(key,value)) {
            feedback=preferences.error
            if((key==="shortcut" || key==="stackShortcut") && desktop && !desktop.setShortcut(previous,key==="stackShortcut")) feedback+="；"+desktop.lastError()
             conflict.open(); return false
        }
        return true
    }
    function resetShortcuts() {
        const next=preferences.shortcutDefaults()
        const oldShow=preferences.values.shortcut,oldStack=preferences.values.stackShortcut
        feedback=preferences.shortcutSettingsConflict(next)
        if(feedback) { conflict.open(); return }
        if(desktop && !desktop.setShortcuts(next.shortcut,next.stackShortcut)) { feedback=desktop.lastError(); conflict.open(); return }
        if(!preferences.setValues(next)) {
            feedback=preferences.error
            if(desktop && !desktop.setShortcuts(oldShow,oldStack)) feedback+="；"+desktop.lastError()
            conflict.open()
        }
    }
    function saveModifier(key,value) {
        let next={}; next[key]=value
        feedback=preferences.shortcutSettingsConflict(next)
        if(feedback) conflict.open(); else preferences.setValues(next)
    }
    component SettingsDialog: NativeDialogs.MessageDialog {
        parentWindow: root
        // Qt 6.11 disables native window-modal alerts on macOS 26; application modality keeps NSAlert.
        modality: Qt.ApplicationModal
        popupType: Popup.Native
        text: title
        buttons: NativeDialogs.MessageDialog.Ok | NativeDialogs.MessageDialog.Cancel
    }
    component Section: ColumnLayout {
        property string heading: ""
        default property alias entries: groupContent.data
        spacing: 10; Layout.fillWidth: true
        Text { font.family: root.uiFont; text: parent.heading; visible: text.length>0; color: root.muted; font.pixelSize: 12; font.weight: Font.DemiBold; Layout.leftMargin: 10; Layout.topMargin: 2 }
        Rectangle {
            Layout.fillWidth: true; implicitHeight: groupContent.implicitHeight; radius: 10
            color: root.dark ? "#252729" : "#ffffff"; border.color: root.dark ? "#252729" : "#edeef2"
            ColumnLayout { id: groupContent; anchors.left: parent.left; anchors.right: parent.right; anchors.margins: 11; y: 0; spacing: 0 }
        }
    }
    component SettingRow: Item {
        id: row
        property string label: ""
        property string help: ""
        property bool divider: false
        Rectangle { width: parent.width; height: 1; visible: row.divider; color: root.dark ? "#2d2e32" : "#edeef2" }
        default property alias controls: right.data
        Layout.fillWidth: true; implicitHeight: help ? 54 : 43
        Column {
            anchors.left: parent.left; anchors.right: right.left; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; spacing: 3
            Text { font.family: root.uiFont; text: row.label; color: root.ink; font.pixelSize: 13 }
            Text { font.family: root.uiFont; text: row.help; visible: text.length>0; color: root.muted; font.pixelSize: 11; wrapMode: Text.Wrap; width: parent.width }
        }
        RowLayout { id: right; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; spacing: 8 }
    }
    component ActionButton: NativeActionButton {
        implicitWidth: Math.max(80,implicitContentWidth+28)
    }
    component ListActionButton: NativeActionButton {
        // Native bezels cannot shrink below their platform minimum, even when flat.
        implicitWidth: Math.max(28,background.minimumSize.width)
        implicitHeight: Math.max(28,background.minimumSize.height)
        // Icon-only flat controls center in their hit area, not the text-button bezel.
        leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
        flat: true
        display: AbstractButton.IconOnly
        icon.width: 14; icon.height: 14
        icon.color: enabled ? root.ink : (root.dark ? "#626568" : "#b7b9be")
    }
    component OptionMenu: ComboBox {
        id: option
        implicitWidth: 140
        font.family: root.uiFont; font.pixelSize: 13
        popup: Menu {
            id: options
            popupType: Popup.Native
            Instantiator {
                model: option.model
                delegate: MenuItem {
                    required property int index
                    required property string modelData
                    text: modelData
                    checkable: true
                    checked: option.currentIndex===index
                    onTriggered: option.activated(index)
                }
                onObjectAdded: (index, item)=>options.insertItem(index,item)
                onObjectRemoved: (index, item)=>options.removeItem(item)
            }
        }
    }
    component Toggle: Switch { padding: 0; scale: Qt.platform.os==="osx" ? 0.64 : 1; transformOrigin: Item.Right; Accessible.name: parent.parent.label || text }
    component Choice: RadioButton { font.family: root.uiFont; font.pixelSize: 13; padding: 0 }
    Rectangle {
        objectName: "settingsSidebar"; x: 8; y: 8; width: 200; height: parent.height-16; radius: 18; color: root.nativeGlass ? (root.dark ? "#281b1d1d" : "#30ffffff") : (root.dark ? "#1b1d1d" : "#e8e8e8"); border.width: root.dark ? 0 : 1; border.color: "#14000000"
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 10; spacing: 0
            Item { Layout.preferredHeight: 32; Layout.fillWidth: true
                Row { x: 0; y: 2; spacing: 8
                    Repeater { model: ["#ff6057","#febc2e","#28c840"]
                        delegate: Basic.ToolButton { required property int index; required property string modelData; width: 12; height: 12
                            Accessible.name: ["关闭设置","最小化","缩放窗口"][index]
                            background: Rectangle { radius: 6; color: parent.modelData }
                            onClicked: { if(index===0) root.hide(); else if(index===1) root.showMinimized(); else if(root.visibility===Window.Maximized) root.showNormal(); else root.showMaximized() }
                        }
                    }
                }
            }
            Repeater {
                model: ["通用","隐私","键盘快捷键","MCP 与 AI 工具"]
                delegate: Basic.Button {
                    required property int index; required property string modelData
                    padding: 0; Layout.fillWidth: true; Layout.preferredHeight: 32; text: modelData; Accessible.role: Accessible.PageTab; checkable: true; checked: root.page===index
                    onClicked: root.page=index
                    contentItem: Text { font.family: root.uiFont; text: parent.text; color: parent.checked && root.active ? "white" : root.ink; font.pixelSize: 13; verticalAlignment: Text.AlignVCenter; leftPadding: 32
                        Image { x: 8; y: (parent.height-height)/2; width: 16; height: 16; sourceSize: Qt.size(32,32)
                            source: "data:image/svg+xml,"+encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16"><path fill="none" stroke="'+parent.color+'" stroke-width="1.5" stroke-linecap="round" d="'+["M8 2v3m0 6v3M2 8h3m6 0h3M4 4l2 2m4 4 2 2M4 12l2-2m4-4 2-2M11 8a3 3 0 1 1-6 0 3 3 0 0 1 6 0","M8 2 3 4v4c0 3 5 6 5 6s5-3 5-6V4Z","M2 4h12v8H2ZM4 6h1m2 0h1m2 0h1M4 9h8","M8 2v12M2 8h12M4 4l8 8m0-8-8 8"][index]+'"/></svg>')
                        }
                    }
                    background: Rectangle { radius: 7; color: parent.checked ? (root.active ? "#0059d0" : (root.dark ? "#444648" : "#d9dce5")) : "transparent" }
                }
            }
            Item { Layout.fillHeight: true }
            RowLayout {
                spacing: 8; Layout.margins: 10; Layout.bottomMargin: 16
                Image { objectName: "brandLogo"; source: "qrc:/brand/clipmind-64.png"; sourceSize: Qt.size(64,64); Layout.preferredWidth: 32; Layout.preferredHeight: 32; fillMode: Image.PreserveAspectFit; Accessible.ignored: true }
                Text { font.family: root.uiFont; text: "ClipMind\n本地剪贴板工具"; lineHeightMode: Text.FixedHeight; lineHeight: 18; color: root.muted; font.pixelSize: 11 }
            }
        }
    }
    ScrollView {
        x: 208; width: parent.width-208; height: parent.height-2; y: 1; contentWidth: availableWidth; contentHeight: settingsContent.implicitHeight
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: ScrollBar { orientation: Qt.Vertical; x: parent.width-width; height: parent.height; policy: ScrollBar.AsNeeded }

        ColumnLayout {
            id: settingsContent; width: root.width-248; x: 20; y: 17; spacing: 12
            Text { font.family: root.uiFont; text: ["通用","隐私","键盘快捷键","MCP 与 AI 工具"][root.page]; color: root.ink; font.pixelSize: 15; font.weight: Font.DemiBold; Layout.preferredHeight: 22 }
            Item {
                visible: root.page===0; Layout.fillWidth: true; implicitHeight: 540
                Rectangle {
                    id: generalGroup; objectName: "generalGroup"; width: parent.width; height: 144; radius: 10; color: root.dark ? "#252729" : "#ffffff"; border.color: root.dark ? "#252729" : "#edeef2"
                    SettingRow { x: 12; y: 1; width: parent.width-24; height: 36; label: "登录时打开"
                        Toggle { objectName: "loginToggle"; checked: preferences.values.launchAtLogin; onClicked: {
                            if(desktop && desktop.setLaunchAtLogin(checked)) preferences.setValue("launchAtLogin",checked)
                            else { root.feedback=desktop ? desktop.lastError() : "当前环境不支持登录启动"; conflict.open() }
                            checked=Qt.binding(()=>preferences.values.launchAtLogin)
                        } }
                    }
                    SettingRow { x: 12; y: 36; width: parent.width-24; height: 36; label: "后台运行"; Toggle { objectName: "backgroundToggle"; checked: preferences.values.backgroundCapture; onClicked: preferences.setValue("backgroundCapture",checked) } }
                    SettingRow { x: 12; y: 72; width: parent.width-24; height: 36; label: "音效"; Toggle { objectName: "soundToggle"; checked: preferences.values.soundEnabled; onClicked: preferences.setValue("soundEnabled",checked) } }
                    SettingRow { x: 12; y: 108; width: parent.width-24; height: 36; label: "外观"; OptionMenu { objectName: "themeMenu"; model: ["跟随系统","浅色","深色"]; currentIndex: ["system","light","dark"].indexOf(preferences.values.theme); onActivated: index=>preferences.setValue("theme",["system","light","dark"][index]) } }
                    Repeater { model: 3; Rectangle { required property int index; x: 12; y: 36+36*index; width: parent.width-24; height: 1; color: root.dark ? "#2d2e32" : "#edeef2" } }
                }
                Text { font.family: root.uiFont; x: 10; y: 174; text: "粘贴项目"; font.pixelSize: 12; font.weight: Font.DemiBold; color: root.dark ? "#c5c8d0" : root.muted }
                Rectangle {
                    y: 202; width: parent.width; height: 166; radius: 10; color: generalGroup.color; border.color: generalGroup.border.color
                    Choice { x: 12; y: 12; text: "到当前活动应用"; checked: preferences.values.destination==="application"; onClicked: preferences.setValue("destination","application") }
                    Text { font.family: root.uiFont; x: 34; y: 37; text: "将选定内容直接粘贴到你正在使用的应用。"; font.pixelSize: 11; color: root.muted }
                    Choice { x: 12; y: 67; text: "到剪贴板"; checked: preferences.values.destination==="clipboard"; onClicked: preferences.setValue("destination","clipboard") }
                    Text { font.family: root.uiFont; x: 34; y: 98; text: "复制到系统剪贴板，稍后手动粘贴。"; font.pixelSize: 11; color: root.muted }
                    SettingRow { x: 12; y: 130; width: parent.width-24; height: 30; CheckBox { Layout.preferredWidth: 408; text: "始终以纯文本粘贴"; checked: preferences.values.plainText; onClicked: preferences.setValue("plainText",checked) } }
                }
                Text { font.family: root.uiFont; x: 10; y: 398; text: "保留历史"; font.pixelSize: 12; font.weight: Font.DemiBold; color: root.dark ? "#c5c8d0" : root.muted }
                Rectangle {
                    y: 422; width: parent.width; height: 114; radius: 10; color: generalGroup.color; border.color: generalGroup.border.color
                    Slider {
                        id: retentionSlider; objectName: "retentionSlider"; x: 12; y: 15; width: parent.width-24; height: 26; padding: 0; from: 0; to: 4; stepSize: 1; snapMode: Slider.SnapAlways
                        value: preferences.values.keepDays===0 ? 4 : preferences.values.keepDays<=1 ? 0 : preferences.values.keepDays<=7 ? 1 : preferences.values.keepDays<=30 ? 2 : 3
                        Accessible.name: "保留历史"; Accessible.description: ["1 天","1 周","1 个月","1 年","永久"][Math.round(value)]
                        onPressedChanged: if(!pressed) commit()
                        Keys.onReleased: commit()
                        function commit() { const days=[1,7,30,365,0][Math.round(value)]; if(days===preferences.values.keepDays) return; retention.days=days; if(days) retention.open(); else preferences.setValue("keepDays",0) }

                    }
                    Item { x: 12; y: 47; width: parent.width-24
                        Repeater { model: ["天","周","个月","年","永久"]; Text { font.family: root.uiFont; required property string modelData; required property int index; text: modelData; x: index*(parent.width-24)/4; width: 24; horizontalAlignment: index===0 ? Text.AlignLeft : index===4 ? Text.AlignRight : Text.AlignHCenter; color: root.muted; font.pixelSize: 11 } }
                    }
                }
                Rectangle { x: 12; y: 490; width: parent.width-24; height: 1; color: root.dark ? "#353637" : "#d9d9db" }
                ActionButton { objectName: "deleteHistoryButton"; y: 500; anchors.right: parent.right; anchors.rightMargin: 12; text: "删除历史…"; onClicked: clearHistoryDialog.open() }
            }
            ColumnLayout {
                visible: root.page===1; Layout.fillWidth: true; spacing: 24
                Section {
                    SettingRow { label: "在屏幕共享期间显示"; help: desktop && !desktop.supportsWindowSharing() ? "当前 macOS 不支持可靠的屏幕捕获排除。" : "决定共享屏幕时是否展示剪贴板窗口。"; Toggle { objectName: "sharingToggle"; enabled: !desktop || desktop.supportsWindowSharing(); checked: preferences.values.showDuringSharing; onClicked: { if(checked) { privacyPermission.value=true; privacyPermission.key="showDuringSharing"; privacyPermission.message="开启后，屏幕共享或录制可能包含剪贴板内容。是否允许？"; privacyPermission.open() } else preferences.setValue("showDuringSharing",false); checked=Qt.binding(()=>preferences.values.showDuringSharing) } } }
                    SettingRow { divider: true; label: "生成链接预览"; help: "可能访问原始网址，影响一次性或敏感链接。"; Toggle { objectName: "linkPreviewToggle"; checked: preferences.values.linkPreviews; onClicked: {if(checked) {privacyPermission.value=true; privacyPermission.key="linkPreviews"; privacyPermission.message="开启后将访问新复制链接的原始网址以读取页面标题，可能触发一次性链接。不会发送其他历史内容。是否允许？"; privacyPermission.open()} else preferences.setValue("linkPreviews",false); checked=Qt.binding(()=>preferences.values.linkPreviews) } } }
                }
                Section { heading: "内容过滤"
                    SettingRow { label: "忽略机密内容"; help: "不保存应用标记为机密的剪贴板数据。"; Toggle { objectName: "confidentialToggle"; checked: preferences.values.ignoreConfidential; onClicked: {if(!checked) {privacyPermission.key="ignoreConfidential"; privacyPermission.value=false; privacyPermission.message="关闭后会记录应用标记为机密的数据。内置密码应用排除仍然保留。是否关闭？"; privacyPermission.open()} else preferences.setValue("ignoreConfidential",true); checked=Qt.binding(()=>preferences.values.ignoreConfidential) } } }
                    SettingRow { divider: true; label: "忽略临时内容"; help: "不保存其他应用生成的瞬时数据。"; Toggle { objectName: "transientToggle"; checked: preferences.values.ignoreTransient; onClicked: preferences.setValue("ignoreTransient",checked) } }
                }
                Section { objectName: "excludedAppsSection"; heading: "忽略应用"
                    Repeater {
                        model: preferences.values.excludedApps
                        delegate: ItemDelegate {
                            required property string modelData
                            Layout.fillWidth: true; implicitHeight: 43; leftPadding: 0; rightPadding: 0
                            text: desktop ? desktop.applicationName(modelData) : modelData
                            onClicked: root.selectedExcludedApp=modelData
                            contentItem: Text { font.family: root.uiFont; text: parent.text; color: root.ink; font.pixelSize: 13; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight }
                            background: Rectangle { radius: 5; color: root.selectedExcludedApp===parent.modelData ? (root.dark ? "#424652" : "#dce2f4") : "transparent" }
                        }
                    }
                    Text {
                        objectName: "excludedAppsEmpty"
                        font.family: root.uiFont; text: "还没有添加应用"
                        visible: preferences.values.excludedApps.length===0
                        color: root.muted; font.pixelSize: 12
                        Layout.fillWidth: true; Layout.preferredHeight: 56
                        verticalAlignment: Text.AlignVCenter
                    }
                    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: root.dark ? "#353637" : "#e5e5e7" }
                    RowLayout {
                        objectName: "excludedAppsToolbar"
                        Layout.fillWidth: true; Layout.preferredHeight: 36; spacing: 2
                        ListActionButton {
                            objectName: "addExcludedApp"; icon.source: "icons/plus.svg"
                            Accessible.name: "添加忽略应用"
                            onClicked: { const app=desktop ? desktop.chooseExcludedApp() : ""; if(app && !preferences.values.excludedApps.includes(app)) preferences.setExcludedApps(preferences.values.excludedApps.concat([app])) }
                        }
                        ListActionButton {
                            objectName: "removeExcludedApp"; icon.source: "icons/minus.svg"
                            Accessible.name: "移除忽略应用"
                            enabled: preferences.values.excludedApps.includes(root.selectedExcludedApp)
                            onClicked: { preferences.setExcludedApps(preferences.values.excludedApps.filter(app=>app!==root.selectedExcludedApp)); root.selectedExcludedApp="" }
                        }
                        Item { Layout.fillWidth: true }
                    }
                }
                Text { font.family: root.uiFont; text: "从系统应用选择器添加，无需输入应用标识。"; Layout.leftMargin: 10; color: root.muted; font.pixelSize: 11 }
            }
            ColumnLayout {
                visible: root.page===2; Layout.fillWidth: true; spacing: 24
                Section {
                    SettingRow { label: "打开剪贴板"; ShortcutRecorder { objectName: "showShortcut"; dark: root.dark; sequence: preferences.values.shortcut; onSubmitted: value=>root.saveShortcut("shortcut",value) } }
                    SettingRow { divider: true; label: "打开粘贴队列"; ShortcutRecorder { dark: root.dark; sequence: preferences.values.stackShortcut; onSubmitted: value=>root.saveShortcut("stackShortcut",value) } }
                }
                Section {
                    SettingRow { label: "下一个收藏夹"; ShortcutRecorder { dark: root.dark; sequence: preferences.values.nextBoardShortcut; onSubmitted: value=>root.saveShortcut("nextBoardShortcut",value) } }
                    SettingRow { divider: true; label: "上一个收藏夹"; ShortcutRecorder { dark: root.dark; sequence: preferences.values.previousBoardShortcut; onSubmitted: value=>root.saveShortcut("previousBoardShortcut",value) } }
                }
                Section {
                    SettingRow { label: "快速粘贴"; OptionMenu { model: Qt.platform.os==="osx" ? ["⌘ Command","⌥ Option","⌃ Control"] : ["Ctrl","Alt","Win"]; currentIndex: [Qt.ControlModifier,Qt.AltModifier,Qt.MetaModifier].indexOf(preferences.values.quickPasteModifier); onActivated: index=>root.saveModifier("quickPasteModifier",[Qt.ControlModifier,Qt.AltModifier,Qt.MetaModifier][index]) } Text { font.family: root.uiFont; text: "+ 1…9"; color: root.muted } }
                    SettingRow { divider: true; label: "纯文本模式"; OptionMenu { model: Qt.platform.os==="osx" ? ["⇧ Shift","⌥ Option","⌃ Control"] : ["Shift","Alt","Win"]; currentIndex: [Qt.ShiftModifier,Qt.AltModifier,Qt.MetaModifier].indexOf(preferences.values.plainModifier); onActivated: index=>root.saveModifier("plainModifier",[Qt.ShiftModifier,Qt.AltModifier,Qt.MetaModifier][index]) } }
                }
                Text { font.family: root.uiFont; text: "点击快捷键后直接按键。Esc 取消，Delete 清除。\n冲突时保留原快捷键；通过校验后立即生效。"; lineHeight: 1.6; Layout.topMargin: -13; Layout.leftMargin: 10; color: root.muted; font.pixelSize: 11 }
                ActionButton { text: "恢复默认…"; Layout.alignment: Qt.AlignRight; onClicked: resetKeys.open() }
            }
            ColumnLayout {
                visible: root.page===3; Layout.fillWidth: true; spacing: 24
                AiSettings { dark: root.dark }
                Section { SettingRow { label: "MCP 访问权限"; help: "只有明确授权的本机 AI 客户端可以访问内容。"; OptionMenu { objectName: "mcpAccessMenu"; model: ["关闭","只读","读取与新建文本"]; currentIndex: ["disabled","read","write"].indexOf(preferences.values.mcpAccess); onActivated: index=>{if(index===0) preferences.setValue("mcpAccess","disabled");else {mcpDialog.requested=index;mcpDialog.open()} currentIndex=Qt.binding(()=>["disabled","read","write"].indexOf(preferences.values.mcpAccess))} } } }
                Section { heading: "MCP 连接方式"
                    SettingRow { label: "本机 stdio"; help: "使用现有 MCP 程序，不开放网络端口。" }
                    SettingRow { id: mcpPathRow; divider: true; implicitHeight: Math.max(48,pathText.implicitHeight+24)
                        Text { id: pathText; text: mcpCommand; Layout.preferredWidth: mcpPathRow.width-copyPath.implicitWidth-8; wrapMode: Text.WrapAnywhere; font.family: Qt.platform.os==="osx" ? "Menlo" : "Consolas"; font.pixelSize: 11; color: root.dark ? "#b2bddf" : root.muted }
                        ActionButton { id: copyPath; objectName: "copyMcpPath"; text: "复制"; onClicked: if(desktop) desktop.copyText(mcpCommand) }
                    }
                }
                Text { font.family: root.uiFont; text: "权限扩大前显示明确说明并确认，关闭后立即拒绝后续请求。"; wrapMode: Text.Wrap; Layout.fillWidth: true; color: root.muted; font.pixelSize: 11; lineHeight: 1.6 }
            }
            Text { font.family: root.uiFont; text: preferences.error; visible: text.length>0; color: "#e46b6b"; Layout.fillWidth: true; wrapMode: Text.Wrap }
        }
    }
    MouseArea { objectName: "settingsTitleDrag"; x: 76; y: 0; width: root.width-76; height: 50; onPressed: root.startSystemMove() }
    MouseArea { x: 0; y: 40; width: 208; height: 8; onPressed: root.startSystemMove() }
    SettingsDialog {
        id: privacyPermission; objectName: "privacyPermission"
        property string key: ""
        property string message: ""
        property bool value: true
        title: "确认隐私设置"
        informativeText: message
        onAccepted: preferences.setValue(key,value)
        onRejected: value=true
    }
    SettingsDialog {
        id: clearHistoryDialog
        title: "删除历史？"
        informativeText: "删除全部未收藏历史记录。收藏夹内容保留，此操作无法撤销。"
        onAccepted: if(!history.clearHistory()) { root.feedback=history.status; conflict.open() }
    }
    SettingsDialog {
        id: conflict
        title: "无法完成操作"
        buttons: NativeDialogs.MessageDialog.Ok
        informativeText: root.feedback
    }
    SettingsDialog {
        id: resetKeys
        title: "恢复默认快捷键？"
        onAccepted: root.resetShortcuts()
    }
    SettingsDialog {
        id: mcpDialog; objectName: "mcpPermission"
        property int requested: 0
        title: requested===2 ? "允许读取与新建文本？" : "允许读取剪贴板？"
        informativeText: "允许你配置的本机 AI 客户端读取全部未删除记录的文本及收藏夹信息。"
            +(requested===2 ? "另允许新建文本。" : "不允许新建文本。")
            +"客户端使用本机 stdio 连接，不开放网络端口。关闭权限后，已有连接的后续请求也会被拒绝。"
        onAccepted: preferences.setValue("mcpAccess",["disabled","read","write"][requested])
    }
    SettingsDialog {
        id: retention
        property int days: 0
        title: "清理过期记录？"
        informativeText: "设置后将删除超过 " + days + " 天的未收藏记录；收藏夹内容会保留。此清理无法撤销。"
        onVisibleChanged: if(!visible) retentionSlider.value=Qt.binding(()=>preferences.values.keepDays===0 ? 4 : preferences.values.keepDays<=1 ? 0 : preferences.values.keepDays<=7 ? 1 : preferences.values.keepDays<=30 ? 2 : 3)
        onAccepted: preferences.setValue("keepDays",days)
    }
}
