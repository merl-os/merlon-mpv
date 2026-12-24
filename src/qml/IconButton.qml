import QtQuick
import QtQuick.Templates as T

T.AbstractButton {
    id: button

    property string glyph
    property int glyphSize: 20
    /** Once it is used, what it is called only gets in the way of what it opens. */
    property bool used: false

    implicitWidth: 36
    implicitHeight: 32
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    opacity: enabled ? 1 : Look.disabled
    onClicked: used = true
    onHoveredChanged: used = false
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    background: Rectangle {
        radius: 4
        color: button.down ? Look.pressed : button.hovered || button.checked ? Look.hover : "transparent"
        border.width: button.visualFocus ? 2 : 0
        border.color: Look.ink
    }
    contentItem: Item {
        Glyph {
            anchors.centerIn: parent
            implicitWidth: button.glyphSize
            implicitHeight: button.glyphSize
            name: button.glyph
        }
    }
    Tip {
        text: button.text
        visible: button.hovered && !button.down && !button.used
    }
}
