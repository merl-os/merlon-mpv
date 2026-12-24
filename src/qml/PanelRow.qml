import QtQuick

/** A name on the left and what it is on the right. */
Item {
    id: row

    property string text
    property string note
    default property alias control: side.data

    width: parent?.width ?? 0
    implicitHeight: Math.max(38, texts.height + 10)

    Column {
        id: texts
        anchors.verticalCenter: parent.verticalCenter
        width: side.x - 10
        Label {
            width: parent.width
            text: row.text
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
        Label {
            width: parent.width
            visible: text.length > 0
            small: true
            dim: true
            text: row.note
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
    }
    Row {
        id: side
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        spacing: 4
    }
}
