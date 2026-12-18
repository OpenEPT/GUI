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
        anchors.fill: parent
        anchors.margins: 12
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
            Button { text: "Apply"; flat: true; onClicked: if (presetBox.currentText.length) { publish.applyPreset(presetBox.currentText) } }
            Button { text: "Save as..."; flat: true; onClicked: savePresetDlg.open() }
            Button { text: "Delete"; flat: true; onClicked: if (presetBox.currentText.length) { publish.deletePreset(presetBox.currentText); rebuild() } }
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
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            ColumnLayout {
                width: root.width - 40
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
                                Button {
                                    visible: groupCol.grp.group === "measurement_summary"
                                    text: "Compute statistics"
                                    flat: true
                                    onClicked: publish.computeStatistics()
                                }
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
                                wrapMode: Text.WordWrap
                                color: "#5b6572"
                            }

                            // string / number / int / array / image / images
                            TextField {
                                visible: ["string","number","int","array","image","images"].indexOf(modelData.type) >= 0
                                Layout.fillWidth: true
                                text: modelData.value
                                readOnly: modelData.source === "automatic"
                                placeholderText: modelData.type === "images" ? "figures copied on Generate JSON" : ""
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
                            Button {
                                visible: modelData.type === "date"
                                text: "Calendar"
                                enabled: modelData.source !== "automatic"
                                onClicked: calPopup.openFor(modelData.group, modelData.key, modelData.value)
                            }
                            Button {
                                visible: modelData.type === "image"
                                text: "Browse..."
                                onClicked: { imgDlg.tGroup = modelData.group; imgDlg.tKey = modelData.key; imgDlg.tMulti = false; imgDlg.open() }
                            }
                            Button {
                                visible: modelData.type === "images"
                                text: "Add..."
                                onClicked: { imgDlg.tGroup = modelData.group; imgDlg.tKey = modelData.key; imgDlg.tMulti = true; imgDlg.open() }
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

                            // text
                            TextArea {
                                visible: modelData.type === "text"
                                Layout.fillWidth: true
                                Layout.preferredHeight: 56
                                text: modelData.value
                                wrapMode: TextArea.Wrap
                                onTextChanged: publish.setFieldValue(modelData.group, modelData.key, text)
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
                    }
                }
            }
        }

        // Status + progress + cancel (hidden while the pipeline panel is shown)
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: !publish.pipelineActive
            Label { text: publish.statusText; Layout.fillWidth: true; elide: Text.ElideRight; color: "#1f2a37" }
            ProgressBar {
                Layout.preferredWidth: 220
                indeterminate: publish.progressValue < 0
                from: 0; to: 100
                value: publish.progressValue < 0 ? 0 : publish.progressValue
            }
            Button { text: "Cancel"; flat: true; onClicked: publish.cancelOp() }
        }

        // Action bar
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            Label { text: "Compression:" }
            ComboBox {
                id: compBox
                Layout.preferredWidth: 180
                property var levels: [9, 6, 1, 0]
                model: ["Smallest (max)", "Normal", "Fast", "Store"]
                currentIndex: 0
                onActivated: publish.setCompression(levels[index])
            }
            Button {
                text: "Generate JSON"
                ToolTip.visible: hovered && !publish.requiredComplete
                ToolTip.text: "Required (*) fields are still empty"
                onClicked: publish.generateJson()
            }
            Button {
                text: "Zip"
                enabled: publish.jsonReady
                ToolTip.visible: hovered && !publish.jsonReady
                ToolTip.text: "Generate the JSON first"
                onClicked: publish.zipMeasurement()
            }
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
            Button {
                text: "Upload to server"
                highlighted: true
                enabled: !publish.publishBusy
                ToolTip.visible: hovered
                ToolTip.text: "Generates the JSON, zips with max compression, then uploads — all in one step"
                onClicked: {
                    if (rememberToken.checked) publish.saveToken(tokenField.text)
                    publish.publishAll(tokenField.text, publishSwitch.checked)
                }
            }
            Item { Layout.fillWidth: true }
        }

        // Publish pipeline — appears after clicking "Upload to server"
        Frame {
            Layout.fillWidth: true
            visible: publish.pipelineActive
            padding: 8
            background: Rectangle { color: "#faf6f2"; border.color: "#e4d8cd"; radius: 6 }
            ColumnLayout {
                anchors.fill: parent
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    Label { text: "Publishing"; font.bold: true; font.pixelSize: 12; color: "#e07b39" }
                    Item { Layout.fillWidth: true }
                    Button { text: "Cancel"; flat: true; visible: publish.publishBusy; onClicked: publish.cancelOp() }
                }

                Repeater {
                    model: publish.pipeline
                    delegate: RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        // status icon: done / error / active-spinner
                        Item {
                            Layout.preferredWidth: 20
                            Layout.preferredHeight: 20
                            Label {
                                anchors.centerIn: parent
                                visible: modelData.progress === 100
                                text: "✓"; color: "#2e7d32"; font.bold: true; font.pixelSize: 14
                            }
                            Label {
                                anchors.centerIn: parent
                                visible: modelData.progress === -2
                                text: "✗"; color: "#c62828"; font.bold: true; font.pixelSize: 14
                            }
                            BusyIndicator {
                                anchors.fill: parent
                                running: modelData.progress !== 100 && modelData.progress !== -2
                                visible: running
                            }
                        }

                        Label {
                            text: modelData.title
                            Layout.preferredWidth: 290
                            elide: Text.ElideRight
                            color: modelData.progress === -2 ? "#c62828" : "#1f2a37"
                            font.pixelSize: 12
                        }
                        ProgressBar {
                            Layout.fillWidth: true
                            indeterminate: modelData.progress === -1
                            from: 0; to: 100
                            value: modelData.progress >= 0 ? modelData.progress : 0
                        }
                        Label {
                            text: modelData.progress === 100 ? "100%"
                                : modelData.progress === -2 ? "error"
                                : modelData.progress >= 0 ? (modelData.progress + "%") : ""
                            Layout.preferredWidth: 42
                            horizontalAlignment: Text.AlignRight
                            color: "#5b6572"
                            font.pixelSize: 11
                        }
                    }
                }
            }
        }

        // Log
        RowLayout {
            Layout.fillWidth: true
            Label { text: "Log"; color: "#5b6572"; font.pixelSize: 11 }
            Item { Layout.fillWidth: true }
            Button { text: "Copy log"; flat: true; onClicked: { logArea.selectAll(); logArea.copy(); logArea.deselect() } }
        }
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
                    MenuItem { text: "Copy"; enabled: logArea.selectedText.length > 0; onTriggered: logArea.copy() }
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
