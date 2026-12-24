import QtQuick
import QtQuick.Templates as T

T.RadioButton {
    id: button

    implicitWidth: 28 + label.implicitWidth
    implicitHeight: 24
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    opacity: enabled ? 1 : Look.disabled

    indicator: Rectangle {
        y: 2
        width: 20
        height: 20
        radius: 10
        color: button.checked ? Look.accent : Qt.alpha(Look.ink, button.hovered ? 0.07 : 0.03)
        border.width: button.visualFocus ? 2 : button.checked ? 0 : 1
        border.color: button.visualFocus ? Look.ink : Qt.alpha(Look.ink, 0.5)
        Rectangle {
            anchors.centerIn: parent
            width: button.down ? 8 : button.hovered ? 12 : 10
            height: width
            radius: width / 2
            visible: button.checked
            color: Look.onAccent
            Behavior on width {
                NumberAnimation { duration: 100 }
            }
        }
    }
    contentItem: Label {
        id: label
        leftPadding: 28
        verticalAlignment: Text.AlignVCenter
        text: button.text
    }
}
