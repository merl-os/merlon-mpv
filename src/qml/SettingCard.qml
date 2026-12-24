import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

/** A row of "Settings". It opens if there is something inside; if not, its control goes on the right. */
Rectangle {
    id: card

    property string glyph
    property string title
    property string description
    /** What is chosen, to see it without opening the card. */
    property string value
    property bool expandable: false
    property bool expanded: false
    default property alias content: inside.data
    property alias control: side.data

    implicitHeight: head.height + (body.visible ? body.height : 0)
    radius: 4
    color: Look.dark ? Qt.alpha("white", 0.045) : Qt.alpha("white", 0.7)
    border.width: 1
    border.color: Look.line
    clip: true

    Accessible.role: Accessible.Grouping
    Accessible.name: title

    T.AbstractButton {
        id: head
        width: parent.width
        height: Math.max(69, texts.implicitHeight + 26)
        enabled: card.expandable
        hoverEnabled: true
        focusPolicy: Qt.TabFocus
        text: card.title
        Accessible.expandable: card.expandable
        Accessible.expanded: card.expanded
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        onClicked: card.expanded = !card.expanded

        background: Rectangle {
            radius: 4
            color: head.down ? Look.pressed : head.hovered ? Look.hover : "transparent"
            border.width: head.visualFocus ? 2 : 0
            border.color: Look.ink
        }
    }
    Glyph {
        x: 23
        y: Math.round((head.height - height) / 2)
        name: card.glyph
    }
    Column {
        id: texts
        x: 67
        y: Math.round((head.height - height) / 2)
        width: side.x - x - 12
        Label {
            width: parent.width
            text: card.title
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
        Label {
            width: parent.width
            small: true
            dim: true
            text: card.description
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
    }
    Row {
        id: side
        anchors.right: parent.right
        anchors.rightMargin: 16
        y: Math.round((head.height - height) / 2)
        spacing: 14
        Label {
            anchors.verticalCenter: parent.verticalCenter
            visible: text.length > 0 && !card.expanded && card.width > 460
            dim: true
            text: card.value
        }
        Glyph {
            anchors.verticalCenter: parent.verticalCenter
            visible: card.expandable
            implicitWidth: 16
            implicitHeight: 16
            name: card.expanded ? "chevron_up" : "chevron_down"
        }
    }
    Item {
        id: body
        y: head.height
        width: parent.width
        height: inside.height
        visible: card.expandable && card.expanded
        Column {
            id: inside
            width: parent.width
            bottomPadding: 8
        }
    }
}
