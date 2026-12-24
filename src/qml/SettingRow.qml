import QtQuick

/** One of the options of "Settings": its card, with what it is on the right. */
Rectangle {
    id: row

    property string title
    property string description
    default property alias control: side.data

    width: parent?.width ?? 0
    implicitHeight: Math.max(62, texts.height + 24)
    radius: 4
    color: Look.dark ? Qt.alpha("white", 0.045) : Qt.alpha("white", 0.7)
    border.width: 1
    border.color: Look.line
    Accessible.role: Accessible.Grouping
    Accessible.name: title

    Column {
        id: texts
        x: 18
        anchors.verticalCenter: parent.verticalCenter
        width: side.x - x - 14
        Label {
            width: parent.width
            text: row.title
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
        Label {
            width: parent.width
            visible: text.length > 0
            small: true
            dim: true
            text: row.description
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
    }
    Row {
        id: side
        anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
        spacing: 10
    }
}
