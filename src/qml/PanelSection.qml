import QtQuick

/** Some options of a panel under their title. */
Column {
    property alias title: label.text

    width: parent?.width ?? 0
    bottomPadding: 10

    Label {
        id: label
        visible: text.length > 0
        width: parent.width
        topPadding: 6
        bottomPadding: 6
        font.weight: Font.DemiBold
    }
}
