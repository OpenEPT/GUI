import QtQuick 2.12
import QtQuick.Controls 2.12

Button {
    id: ctrl
    font.capitalization: Font.MixedCase
    font.pixelSize: 13
    topPadding: 7
    bottomPadding: 7
    leftPadding: 16
    rightPadding: 16

    contentItem: Text {
        text: ctrl.text
        font: ctrl.font
        color: ctrl.enabled ? "#7a3d12" : "#b4a89c"
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Item {
        implicitHeight: 32
        implicitWidth: 90

        // soft drop shadow
        Rectangle {
            anchors.fill: faceRect
            anchors.topMargin: ctrl.pressed ? 0 : 2
            radius: 9
            color: "#1f000000"
            visible: ctrl.enabled
            z: -1
        }

        Rectangle {
            id: faceRect
            anchors.fill: parent
            anchors.topMargin: ctrl.pressed ? 1 : 0
            radius: 8
            border.width: 1
            border.color: ctrl.enabled ? "#e09255" : "#dcd2c8"
            gradient: Gradient {
                GradientStop {
                    position: 0.0
                    color: !ctrl.enabled ? "#f0ebe5"
                         : ctrl.pressed ? "#eeb57f"
                         : ctrl.hovered ? "#ffe6cc"
                         : "#fdecd9"
                }
                GradientStop {
                    position: 1.0
                    color: !ctrl.enabled ? "#e8e1da"
                         : ctrl.pressed ? "#e59a52"
                         : ctrl.hovered ? "#f7c793"
                         : "#f6d3ac"
                }
            }
        }
    }
}
