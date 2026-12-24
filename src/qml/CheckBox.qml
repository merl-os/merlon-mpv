import QtQuick
import QtQuick.Templates as T

T.CheckBox {
    id: box

    implicitWidth: 28 + label.implicitWidth
    implicitHeight: 24
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    opacity: enabled ? 1 : Look.disabled

    indicator: Rectangle {
        y: 2
        width: 20
        height: 20
        radius: 4
        color: box.checked ? Look.accent : Qt.alpha(Look.ink, box.hovered ? 0.07 : 0.03)
        border.width: box.visualFocus ? 2 : box.checked ? 0 : 1
        border.color: box.visualFocus ? Look.ink : Qt.alpha(Look.ink, 0.5)
        Glyph {
            anchors.centerIn: parent
            implicitWidth: 14
            implicitHeight: 14
            visible: box.checked
            name: "checkmark"
            color: Look.onAccent
        }
    }
    contentItem: Label {
        id: label
        leftPadding: 28
        verticalAlignment: Text.AlignVCenter
        text: box.text
    }
}
