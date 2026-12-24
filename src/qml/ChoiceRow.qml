import QtQuick
import QtQuick.Templates as T

/** One of a list, with the line that Windows puts on the chosen one. */
T.AbstractButton {
    id: row

    property bool chosen: false
    property string details
    property string glyph
    default property alias extra: side.data

    width: parent?.width ?? ListView.view?.width ?? 0
    implicitHeight: Math.max(36, texts.height + 14)
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    Accessible.role: Accessible.RadioButton
    Accessible.checked: chosen
    Keys.onReturnPressed: click()

    background: Rectangle {
        radius: 4
        color: row.down ? Look.pressed : row.hovered || row.chosen ? Look.hover : "transparent"
        border.width: row.visualFocus ? 2 : 0
        border.color: Look.ink
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 3
            height: 16
            radius: 1.5
            visible: row.chosen
            color: Look.accent
        }
    }
    contentItem: Item {
        Glyph {
            id: icon
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            visible: row.glyph.length > 0
            implicitWidth: 16
            implicitHeight: 16
            name: row.glyph
        }
        Column {
            id: texts
            x: icon.visible ? 38 : 12
            anchors.verticalCenter: parent.verticalCenter
            width: side.x - x - 8
            Label {
                width: parent.width
                text: row.text
            }
            Label {
                width: parent.width
                visible: text.length > 0
                small: true
                dim: true
                text: row.details
            }
        }
        Row {
            id: side
            anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
        }
    }
}
