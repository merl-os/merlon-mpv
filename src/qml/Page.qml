import QtQuick

/** A page of the window, that goes up and down if it does not fit. */
Item {
    id: page

    property int maximumWidth: 1000
    default property alias content: column.data

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: column.height + 40
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        Column {
            id: column
            x: Math.max(24, Math.round((page.width - width) / 2))
            width: Math.min(page.maximumWidth, page.width - 48)
            topPadding: 12
        }
    }
    ThinScrollBar {
        anchors { top: parent.top; bottom: parent.bottom; right: parent.right; rightMargin: 1; bottomMargin: 8 }
        position: flick.visibleArea.yPosition
        size: flick.visibleArea.heightRatio
        onMoved: position => flick.contentY = position * flick.contentHeight
    }
}
