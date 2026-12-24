import QtQuick
import QtQuick.Templates as T

T.ToolTip {
    id: tip

    y: parent ? parent.height + 6 : 0
    x: parent ? Math.round((parent.width - implicitWidth) / 2) : 0
    margins: 6
    padding: 8
    topPadding: 5
    bottomPadding: 6
    delay: 600
    implicitWidth: Math.min(320, label.implicitWidth + leftPadding + rightPadding)
    implicitHeight: contentHeight + topPadding + bottomPadding
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent

    contentItem: Label {
        id: label
        small: true
        text: tip.text
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }
    background: Rectangle {
        radius: 4
        color: Look.raised
        border.width: 1
        border.color: Look.raisedLine
    }
}
