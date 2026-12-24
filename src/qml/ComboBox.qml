pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T

/** One of a few, in a list that opens over the button. */
T.ComboBox {
    id: box

    /** The value of the one that is chosen. The model is a list of maps with value and text. */
    property string chosen
    signal picked(string value)

    textRole: "text"
    valueRole: "value"
    currentIndex: model.findIndex(entry => entry.value === chosen)
    onActivated: index => {
        picked(model[index].value);
        // Choosing breaks it.
        currentIndex = Qt.binding(() => model.findIndex(entry => entry.value === chosen));
    }

    implicitWidth: 134
    implicitHeight: 32
    leftPadding: 12
    rightPadding: 34
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    wheelEnabled: false // the page is what moves
    opacity: enabled ? 1 : Look.disabled

    background: Rectangle {
        radius: 4
        color: Look.dark ? Qt.alpha("white", box.down ? 0.03 : box.hovered ? 0.085 : 0.06)
                         : Qt.alpha("white", box.down ? 0.3 : box.hovered ? 0.5 : 0.7)
        border.width: box.visualFocus ? 2 : 1
        border.color: box.visualFocus ? Look.ink : Look.line
    }
    contentItem: Label {
        verticalAlignment: Text.AlignVCenter
        text: box.displayText
    }
    indicator: Glyph {
        x: box.width - width - 11
        y: Math.round((box.height - height) / 2)
        implicitWidth: 14
        implicitHeight: 14
        name: "chevron_down"
        color: Look.dimInk
    }
    delegate: T.ItemDelegate {
        id: entry
        required property var modelData
        required property int index
        width: ListView.view?.width ?? 0
        implicitHeight: 34
        highlighted: box.highlightedIndex === index
        hoverEnabled: true
        background: Rectangle {
            anchors.fill: parent
            anchors.topMargin: 1
            anchors.bottomMargin: 1
            radius: 4
            color: entry.highlighted || entry.hovered || box.currentIndex === entry.index ? Look.hover : "transparent"
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 3
                height: 16
                radius: 1.5
                visible: box.currentIndex === entry.index
                color: Look.accent
            }
        }
        contentItem: Label {
            leftPadding: 11
            verticalAlignment: Text.AlignVCenter
            text: entry.modelData.text
        }
    }
    popup: T.Popup {
        // As in Windows, the chosen one stays where it was.
        y: -Math.max(0, box.currentIndex) * 34 - 4
        width: box.width
        height: contentItem.implicitHeight + 2 * padding
        margins: 6
        padding: 4
        contentItem: ListView {
            implicitHeight: contentHeight
            clip: true
            model: box.delegateModel
            currentIndex: box.highlightedIndex
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
        }
        background: Rectangle {
            radius: 8
            color: Look.raised
            border.width: 1
            border.color: Look.raisedLine
        }
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 90 }
        }
    }
}
