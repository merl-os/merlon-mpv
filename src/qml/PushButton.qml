import QtQuick
import QtQuick.Templates as T

/** A button of a dialog. */
T.Button {
    id: button

    implicitWidth: Math.max(96, label.implicitWidth + 28)
    implicitHeight: 32
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    opacity: enabled ? 1 : Look.disabled
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    background: Rectangle {
        radius: 4
        color: button.highlighted ? Qt.alpha(Look.accent, button.down ? 0.8 : button.hovered ? 0.9 : 1)
             : Look.dark ? Qt.alpha("white", button.down ? 0.03 : button.hovered ? 0.085 : 0.06)
                         : Qt.alpha("white", button.down ? 0.3 : button.hovered ? 0.5 : 0.7)
        border.width: 1
        border.color: button.visualFocus ? Look.ink : Look.line
    }
    contentItem: Label {
        id: label
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        text: button.text
        color: button.highlighted ? Look.onAccent : Look.ink
    }
}
