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

    property var fieldModel: []

    function localPath(u) { return decodeURIComponent(("" + u).replace("file://", "")); }

    function rebuild() {
        var all = publish.fieldList();
        var out = [];
        var lastGroup = "";
        for (var i = 0; i < all.length; i++) {
            var f = all[i];
            if (!f.applies) continue;
            f.newGroup = (f.group !== lastGroup);
            lastGroup = f.group;
            out.push(f);
        }
        fieldModel = out;
        presetBox.model = publish.presetList();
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
        function onMessage(t, tx, err) { msgDlg.title = t; msgDlg.text = tx; msgDlg.icon = err ? Dlg.StandardIcon.Warning : Dlg.StandardIcon.Information; msgDlg.open() }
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

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            ColumnLayout {
                width: root.width - 40
                spacing: 6

                Repeater {
                    model: root.fieldModel
                    delegate: ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        RowLayout {
                            visible: modelData.newGroup
                            Layout.fillWidth: true
                            Layout.topMargin: 10
                            spacing: 10
                            Label {
                                text: ("" + modelData.group).replace(/_/g, " ").toUpperCase()
                                font.bold: true
                                font.pixelSize: 13
                                color: "#e07b39"
                            }
                            Button {
                                visible: modelData.group === "measurement_summary"
                                text: "Compute statistics"
                                flat: true
                                onClicked: publish.computeStatistics()
                            }
                            Item { Layout.fillWidth: true }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label {
                                text: modelData.label + (modelData.required ? " *" : "")
                                Layout.preferredWidth: 230
                                wrapMode: Text.WordWrap
                                color: "#5b6572"
                            }

                            // string / number / int / date / array / image / images
                            TextField {
                                visible: ["string","number","int","date","array","image","images"].indexOf(modelData.type) >= 0
                                Layout.fillWidth: true
                                text: modelData.value
                                readOnly: modelData.source === "automatic"
                                placeholderText: modelData.type === "date" ? "YYYY-MM-DDTHH:MM:SS+01:00"
                                                 : (modelData.type === "images" ? "figures copied on Generate JSON" : "")
                                onEditingFinished: publish.setFieldValue(modelData.group, modelData.key, text)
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

        // Status + progress + cancel
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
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
            Button { text: "Generate JSON"; onClicked: publish.generateJson() }
            Button { text: "Zip"; onClicked: publish.zipMeasurement() }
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
            }
            Switch { id: publishSwitch; text: "Request to publish publicly" }
            Button {
                text: "Upload to server"
                highlighted: true
                enabled: publish.uploadEnabled
                onClicked: publish.uploadToServer(tokenField.text, publishSwitch.checked)
            }
            Item { Layout.fillWidth: true }
        }

        // Log
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: 120
            TextArea {
                readOnly: true
                text: publish.logText
                wrapMode: TextArea.Wrap
                font.family: "monospace"
                font.pixelSize: 11
            }
        }
    }
}
