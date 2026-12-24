import QtQuick 2.12
import QtQuick.Controls 2.12
import QtQuick.Controls.Material 2.12
import QtQuick.Layouts 1.12
import QtQuick.Dialogs 1.3 as Dlg

Pane {
    id: root
    padding: 0
    Material.theme: Material.Light
    Material.accent: "#e07b39"
    Material.primary: "#e07b39"

    property var groupModel: []
    property bool advanced: false
    property var expanded: ({})

    function localPath(u) { return decodeURIComponent(("" + u).replace("file://", "")); }

    function rebuild() {
        var all = publish.fieldList();
        var groups = [];
        var byGroup = {};
        for (var i = 0; i < all.length; i++) {
            var f = all[i];
            if (!f.applies) continue;
            if (!root.advanced && !f.required) continue;
            if (!byGroup[f.group]) {
                byGroup[f.group] = { group: f.group, label: ("" + f.group).replace(/_/g, " ").toUpperCase(), fields: [] };
                groups.push(byGroup[f.group]);
            }
            byGroup[f.group].fields.push(f);
        }
        groupModel = groups;
        presetBox.model = publish.presetList();
    }

    function toggleGroup(g) {
        var e = root.expanded;
        e[g] = (e[g] === false);
        root.expanded = Object.assign({}, e);
    }

    function removeImage(g, k, idx) {
        var list = ("" + publish.fieldValue(g, k)).split(",").map(function(s){ return s.trim() }).filter(function(s){ return s.length > 0 });
        if (idx >= 0 && idx < list.length) {
            list.splice(idx, 1);
            publish.setFieldValue(g, k, list.join(", "));
            rebuild();
        }
    }

    Component.onCompleted: rebuild()

    Connections {
        target: publish
        function onFieldsChanged() { rebuild() }
    }

    Dlg.MessageDialog {
        id: msgDlg
        title: ""
        text: ""
    }
    Connections {
        target: publish
        function onMessage(t, tx, err) {
            msgDlg.title = t
            msgDlg.text = tx
            msgDlg.icon = (t === "Error") ? Dlg.StandardIcon.Critical
                        : (t === "Warning") ? Dlg.StandardIcon.Warning
                        : Dlg.StandardIcon.Information
            msgDlg.open()
        }
    }

    Dlg.FileDialog {
        id: imgDlg
        title: "Select image(s)"
        nameFilters: ["Images (*.png *.jpg *.jpeg *.bmp *.gif)", "All files (*)"]
        property string tGroup
        property string tKey
        property bool tMulti: false
        selectMultiple: tMulti
        onAccepted: {
            var paths = [];
            for (var i = 0; i < fileUrls.length; i++) paths.push(root.localPath(fileUrls[i]));
            var joined = paths.join(", ");
            if (tMulti) {
                var cur = publish.fieldValue(tGroup, tKey).trim();
                joined = (cur.length > 0 ? cur + ", " : "") + joined;
            }
            publish.setFieldValue(tGroup, tKey, joined);
            rebuild();
        }
    }

    // Dedicated large editor for multi-line "text" fields (e.g. Setup description)
    Dialog {
        id: descDlg
        modal: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(root.width * 0.85, 760)
        height: Math.min(root.height * 0.85, 560)
        standardButtons: Dialog.Ok | Dialog.Cancel
        property string tGroup
        property string tKey
        function openFor(g, k, label, val) {
            tGroup = g; tKey = k
            title = "Edit " + label
            descDlgArea.text = val
            open()
            descDlgArea.forceActiveFocus()
        }
        contentItem: ScrollView {
            clip: true
            background: Rectangle { border.color: "#d8dde3"; radius: 4; color: "#ffffff" }
            TextArea {
                id: descDlgArea
                textFormat: TextEdit.PlainText
                wrapMode: TextArea.Wrap
                selectByMouse: true
                persistentSelection: true
                placeholderText: "Type the description here — line breaks are kept exactly as typed."
            }
        }
        onAccepted: { publish.setFieldValue(tGroup, tKey, descDlgArea.text); root.rebuild() }
    }

    Popup {
        id: calPopup
        modal: true
        dim: true
        focus: true
        anchors.centerIn: Overlay.overlay
        padding: 12
        width: 300

        property string tGroup
        property string tKey
        property int yy: 2026
        property int mm: 0
        readonly property var monthNames: ["January","February","March","April","May","June",
                                           "July","August","September","October","November","December"]

        function pad(n) { return (n < 10 ? "0" : "") + n }
        function cells() {
            var first = new Date(yy, mm, 1)
            var offset = (first.getDay() + 6) % 7
            var dim = new Date(yy, mm + 1, 0).getDate()
            var arr = []
            for (var i = 0; i < offset; i++) arr.push(0)
            for (var d = 1; d <= dim; d++) arr.push(d)
            return arr
        }
        function openFor(g, k, val) {
            tGroup = g; tKey = k
            var m = ("" + val).match(/(\d{4})-(\d{2})-(\d{2})/)
            if (m) { yy = parseInt(m[1]); mm = parseInt(m[2]) - 1 }
            else { var now = new Date(); yy = now.getFullYear(); mm = now.getMonth() }
            dayRepeater.model = cells()
            open()
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Button { text: "◀"; flat: true; onClicked: { if (calPopup.mm === 0) { calPopup.mm = 11; calPopup.yy-- } else calPopup.mm--; dayRepeater.model = calPopup.cells() } }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    font.bold: true
                    color: "#1f2a37"
                    text: calPopup.monthNames[calPopup.mm] + " " + calPopup.yy
                }
                Button { text: "▶"; flat: true; onClicked: { if (calPopup.mm === 11) { calPopup.mm = 0; calPopup.yy++ } else calPopup.mm++; dayRepeater.model = calPopup.cells() } }
            }
            Grid {
                Layout.alignment: Qt.AlignHCenter
                columns: 7
                spacing: 2
                Repeater {
                    model: ["Mo","Tu","We","Th","Fr","Sa","Su"]
                    delegate: Label {
                        width: 36
                        horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: 11
                        color: "#9aa4b0"
                        text: modelData
                    }
                }
                Repeater {
                    id: dayRepeater
                    delegate: Button {
                        width: 36; height: 32
                        flat: true
                        visible: modelData > 0
                        text: modelData > 0 ? modelData : ""
                        onClicked: {
                            publish.setFieldValue(calPopup.tGroup, calPopup.tKey,
                                                  calPopup.yy + "-" + calPopup.pad(calPopup.mm + 1) + "-" + calPopup.pad(modelData))
                            calPopup.close()
                            root.rebuild()
                        }
                    }
                }
            }
        }
    }

    ColumnLayout {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 12
        anchors.bottomMargin: 12
        width: Math.min(parent.width - 24, 1180)
        spacing: 10

        Label {
            text: "Publish dataset — " + publish.datasetTitle
            font.pixelSize: 20
            font.bold: true
            color: "#1f2a37"
        }

        RowLayout {
            spacing: 8
            Label { text: "Preset:" }
            ComboBox { id: presetBox; Layout.preferredWidth: 220 }
            AppButton { text: "Apply"; onClicked: if (presetBox.currentText.length) { publish.applyPreset(presetBox.currentText) } }
            AppButton { text: "Save as..."; onClicked: savePresetDlg.open() }
            AppButton { text: "Delete"; onClicked: if (presetBox.currentText.length) { publish.deletePreset(presetBox.currentText); rebuild() } }
            Item { Layout.fillWidth: true }
        }

        Dialog {
            id: savePresetDlg
            title: "Save preset"
            modal: true
            standardButtons: Dialog.Ok | Dialog.Cancel
            anchors.centerIn: Overlay.overlay
            TextField { id: presetName; placeholderText: "Preset name"; width: 260 }
            onAccepted: { if (presetName.text.length) { publish.savePreset(presetName.text); presetName.text = ""; rebuild() } }
        }

        TabBar {
            id: modeTabs
            Layout.fillWidth: true
            currentIndex: root.advanced ? 1 : 0
            onCurrentIndexChanged: {
                var adv = (currentIndex === 1)
                if (adv !== root.advanced) { root.advanced = adv; root.rebuild() }
            }
            TabButton { text: "Basic" }
            TabButton { text: "Advanced" }
        }

        ScrollView {
            id: fieldsScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                width: fieldsScroll.availableWidth
                spacing: 6

                Repeater {
                    model: root.groupModel
                    delegate: ColumnLayout {
                        id: groupCol
                        property var grp: modelData
                        Layout.fillWidth: true
                        spacing: 4

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.topMargin: 8
                            Layout.preferredHeight: 30
                            radius: 4
                            color: hdrMouse.containsMouse ? "#f3e7dc" : "#faf4ee"
                            MouseArea {
                                id: hdrMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: root.toggleGroup(groupCol.grp.group)
                            }
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8
                                Label {
                                    text: (root.expanded[groupCol.grp.group] !== false ? "▾  " : "▸  ") + groupCol.grp.label
                                    font.bold: true
                                    font.pixelSize: 13
                                    color: "#e07b39"
                                }
                                Item { Layout.fillWidth: true }
                            }
                        }

                        Repeater {
                            model: groupCol.grp.fields
                            delegate: RowLayout {
                            visible: root.expanded[groupCol.grp.group] !== false
                            Layout.fillWidth: true
                            spacing: 8
                            Label {
                                text: modelData.label + (modelData.required ? " *" : "")
                                Layout.preferredWidth: 230
                                Layout.alignment: (modelData.type === "text" || modelData.type === "image" || modelData.type === "images") ? Qt.AlignTop : Qt.AlignVCenter
                                topPadding: (modelData.type === "text" || modelData.type === "image" || modelData.type === "images") ? 6 : 0
                                wrapMode: Text.WordWrap
                                color: "#5b6572"
                            }

                            // string / number / int / array
                            TextField {
                                visible: ["string","number","int","array"].indexOf(modelData.type) >= 0
                                Layout.fillWidth: true
                                text: modelData.value
                                readOnly: modelData.source === "automatic"
                                onEditingFinished: publish.setFieldValue(modelData.group, modelData.key, text)
                            }

                            // date (click opens a calendar)
                            TextField {
                                visible: modelData.type === "date"
                                Layout.fillWidth: true
                                text: modelData.value
                                readOnly: true
                                placeholderText: "Click to pick a date"
                                MouseArea {
                                    anchors.fill: parent
                                    enabled: modelData.source !== "automatic"
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: calPopup.openFor(modelData.group, modelData.key, modelData.value)
                                }
                            }
                            AppButton {
                                visible: modelData.type === "date"
                                text: "Calendar"
                                enabled: modelData.source !== "automatic"
                                onClicked: calPopup.openFor(modelData.group, modelData.key, modelData.value)
                            }

                            // image / images — thumbnail gallery with an Add button below
                            ColumnLayout {
                                id: imgField
                                visible: modelData.type === "image" || modelData.type === "images"
                                Layout.fillWidth: true
                                spacing: 4
                                property string fgroup: modelData.group
                                property string fkey: modelData.key
                                property bool multi: modelData.type === "images"

                                ScrollView {
                                    id: galScroll
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 96
                                    clip: true
                                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                    background: Rectangle { border.color: "#d8dde3"; radius: 4; color: "#ffffff" }
                                    Flow {
                                        width: galScroll.availableWidth
                                        spacing: 6
                                        padding: 6
                                        Label {
                                            visible: imgField.pics.length === 0
                                            width: galScroll.availableWidth - 12
                                            color: "#9aa4b0"
                                            wrapMode: Text.WordWrap
                                            text: imgField.multi ? "No pictures added yet — click Add pictures…"
                                                                 : "No picture chosen — click Choose picture…"
                                        }
                                        Repeater {
                                            model: imgField.pics
                                            delegate: Rectangle {
                                                width: 76; height: 76; radius: 4
                                                color: "#f6f4f1"; border.color: "#d8dde3"
                                                Image {
                                                    anchors.fill: parent; anchors.margins: 2
                                                    source: publish.imageUrl(modelData)
                                                    fillMode: Image.PreserveAspectCrop
                                                    asynchronous: true; cache: true; clip: true
                                                }
                                                Rectangle {
                                                    anchors.top: parent.top; anchors.right: parent.right
                                                    width: 18; height: 18; radius: 9
                                                    color: "#c0392b"
                                                    Label { anchors.centerIn: parent; text: "✕"; color: "#ffffff"; font.pixelSize: 11 }
                                                    MouseArea {
                                                        anchors.fill: parent
                                                        onClicked: root.removeImage(imgField.fgroup, imgField.fkey, index)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    Item { Layout.fillWidth: true }
                                    AppButton {
                                        text: imgField.multi ? "Add pictures…" : "Choose picture…"
                                        onClicked: { imgDlg.tGroup = imgField.fgroup; imgDlg.tKey = imgField.fkey; imgDlg.tMulti = imgField.multi; imgDlg.open() }
                                    }
                                }

                                property var pics: ("" + modelData.value).split(",").map(function(s){ return s.trim() }).filter(function(s){ return s.length > 0 })
                            }

                            // enum
                            ComboBox {
                                visible: modelData.type === "enum"
                                Layout.fillWidth: true
                                enabled: modelData.source !== "automatic"
                                model: (modelData.required ? [] : [""]).concat(modelData.allowed)
                                currentIndex: Math.max(0, model.indexOf(modelData.value))
                                onActivated: publish.setFieldValue(modelData.group, modelData.key, currentText)
                            }

                            // bool
                            ComboBox {
                                visible: modelData.type === "bool"
                                Layout.preferredWidth: 120
                                enabled: modelData.source !== "automatic"
                                model: ["", "true", "false"]
                                currentIndex: Math.max(0, model.indexOf(modelData.value))
                                onActivated: publish.setFieldValue(modelData.group, modelData.key, currentText)
                            }

                            // text (fixed box; Expand opens a dedicated editor window)
                            ColumnLayout {
                                visible: modelData.type === "text"
                                Layout.fillWidth: true
                                spacing: 2
                                RowLayout {
                                    Layout.fillWidth: true
                                    Item { Layout.fillWidth: true }
                                    AppButton {
                                        text: "Expand ⤢"
                                        onClicked: descDlg.openFor(modelData.group, modelData.key, modelData.label, modelData.value)
                                    }
                                }
                                ScrollView {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 100
                                    clip: true
                                    background: Rectangle { border.color: "#d8dde3"; radius: 4; color: "#ffffff" }
                                    TextArea {
                                        text: modelData.value
                                        textFormat: TextEdit.PlainText
                                        wrapMode: TextArea.Wrap
                                        selectByMouse: true
                                        persistentSelection: true
                                        placeholderText: "Describe the measurement setup… (or click Expand for a larger editor)"
                                        onTextChanged: publish.setFieldValue(modelData.group, modelData.key, text)
                                    }
                                }
                            }

                            // cycles (detected multicycle cycles with per-cycle upload checkboxes)
                            ScrollView {
                                id: cyclesScroll
                                visible: modelData.type === "cycles"
                                Layout.fillWidth: true
                                Layout.preferredHeight: 190
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                background: Rectangle { border.color: "#d8dde3"; radius: 6; color: "#ffffff" }
                                Flow {
                                    width: cyclesScroll.availableWidth
                                    spacing: 8
                                    padding: 8
                                    Label {
                                        visible: !publish.cycleSelectionAvailable()
                                        width: cyclesScroll.availableWidth - 16
                                        wrapMode: Text.WordWrap
                                        color: "#9aa4b0"
                                        text: "Per-cycle selection needs 7-Zip (7z on PATH). All cycles will be uploaded."
                                    }
                                    Repeater {
                                        model: publish.cycleList()
                                        delegate: CheckBox {
                                            text: modelData
                                            enabled: publish.cycleSelectionAvailable()
                                            checked: publish.cycleSelected(modelData)
                                            onToggled: publish.setCycleSelected(modelData, checked)
                                        }
                                    }
                                }
                            }
                        }
                        }

                        RowLayout {
                            visible: groupCol.grp.group === "measurement_summary"
                                     && root.expanded[groupCol.grp.group] !== false
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            Item { Layout.fillWidth: true }
                            AppButton {
                                text: "Compute statistics"
                                onClicked: publish.computeStatistics()
                            }
                        }
                    }
                }
            }
        }

        // separator between the form and the upload controls
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            Layout.topMargin: 4
            Layout.bottomMargin: 2
            color: "#d8d2ca"
        }

        // Upload bar
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            TextField {
                id: tokenField
                Layout.preferredWidth: 260
                placeholderText: "API token"
                echoMode: TextInput.Password
                text: publish.savedToken()
                onEditingFinished: if (rememberToken.checked) publish.saveToken(text)
            }
            CheckBox {
                id: rememberToken
                text: "Remember token"
                checked: publish.savedToken().length > 0
                onToggled: {
                    if (checked) publish.saveToken(tokenField.text)
                    else publish.clearToken()
                }
            }
            Switch { id: publishSwitch; text: "Request to publish publicly" }
            Label {
                text: "ⓘ"
                color: "#e07b39"
                font.pixelSize: 15
                ToolTip.visible: helpMouse.containsMouse
                ToolTip.text: "Off: uploads as a private draft visible only to you.\nOn: requests public listing — a reviewer approves it before it appears publicly."
                MouseArea { id: helpMouse; anchors.fill: parent; hoverEnabled: true }
            }
            Item { Layout.fillWidth: true }
            AppButton {
                text: "Upload to server"
                font.bold: true
                enabled: !publish.publishBusy
                onClicked: {
                    if (rememberToken.checked) publish.saveToken(tokenField.text)
                    publish.publishAll(tokenField.text, publishSwitch.checked)
                }
            }
        }

        // Publish pipeline — appears after clicking "Upload to server"
        Frame {
            Layout.fillWidth: true
            visible: publish.pipelineActive
            padding: 8
            background: Rectangle { color: "#faf6f2"; border.color: "#e4d8cd"; radius: 6 }
            ColumnLayout {
                id: pipeCol
                anchors.fill: parent
                spacing: 4

                property var cur: (publish.pipeline && publish.pipeline.length)
                                  ? publish.pipeline[publish.pipeline.length - 1] : null
                property int curProgress: cur ? cur.progress : -1

                RowLayout {
                    Layout.fillWidth: true
                    Label { text: "Publishing"; font.bold: true; font.pixelSize: 12; color: "#e07b39" }
                    Item { Layout.fillWidth: true }
                    AppButton { text: "Cancel"; visible: publish.publishBusy; onClicked: publish.cancelOp() }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    visible: pipeCol.cur !== null

                    // status icon: done / error / active-spinner
                    Item {
                        Layout.preferredWidth: 20
                        Layout.preferredHeight: 20
                        Label {
                            anchors.centerIn: parent
                            visible: pipeCol.curProgress === 100
                            text: "✓"; color: "#2e7d32"; font.bold: true; font.pixelSize: 14
                        }
                        Label {
                            anchors.centerIn: parent
                            visible: pipeCol.curProgress === -2
                            text: "✗"; color: "#c62828"; font.bold: true; font.pixelSize: 14
                        }
                        BusyIndicator {
                            anchors.fill: parent
                            running: pipeCol.curProgress !== 100 && pipeCol.curProgress !== -2
                            visible: running
                        }
                    }

                    Label {
                        text: pipeCol.cur ? pipeCol.cur.title : ""
                        Layout.preferredWidth: 290
                        elide: Text.ElideRight
                        color: pipeCol.curProgress === -2 ? "#c62828" : "#1f2a37"
                        font.pixelSize: 12
                    }
                    ProgressBar {
                        Layout.fillWidth: true
                        indeterminate: pipeCol.curProgress === -1
                        from: 0; to: 100
                        value: pipeCol.curProgress >= 0 ? pipeCol.curProgress : 0
                    }
                    Label {
                        text: pipeCol.curProgress === 100 ? "100%"
                            : pipeCol.curProgress === -2 ? "error"
                            : pipeCol.curProgress >= 0 ? (pipeCol.curProgress + "%") : ""
                        Layout.preferredWidth: 42
                        horizontalAlignment: Text.AlignRight
                        color: "#5b6572"
                        font.pixelSize: 11
                    }
                }
            }
        }

        // Log
        Label { text: "Log  (select text, right-click to copy)"; color: "#5b6572"; font.pixelSize: 11 }
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: 140
            clip: true
            TextArea {
                id: logArea
                readOnly: true
                selectByMouse: true
                persistentSelection: true
                text: publish.logText
                wrapMode: TextArea.Wrap
                font.family: "monospace"
                font.pixelSize: 11
                onTextChanged: if (selectedText.length === 0) cursorPosition = length

                Menu {
                    id: logMenu
                    MenuItem { text: "Copy selected"; enabled: logArea.selectedText.length > 0; onTriggered: logArea.copy() }
                    MenuItem { text: "Copy all"; onTriggered: { logArea.selectAll(); logArea.copy(); logArea.deselect() } }
                    MenuItem { text: "Select all"; onTriggered: logArea.selectAll() }
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    onClicked: logMenu.popup()
                }
            }
        }
    }
}
