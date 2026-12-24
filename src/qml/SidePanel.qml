pragma ComponentBehavior: Bound

import QtQuick

/** What Windows does not have: everything that can be adjusted, next to the film and without covering it. */
Item {
    id: panel

    property string page
    readonly property bool hovered: hover.hovered
    readonly property var pages: [
        { id: "fidelity", glyph: "shield_checkmark" },
        { id: "picture", glyph: "color" },
        { id: "subtitles", glyph: "closed_caption" },
        { id: "audio", glyph: "music_note_2" },
        { id: "playlist", glyph: "apps_list" },
    ]
    signal opened(string page)

    visible: page.length > 0 || opacity > 0
    opacity: page.length > 0 ? 1 : 0
    Behavior on opacity {
        NumberAnimation { duration: 120 }
    }

    Raised {
        anchors.fill: parent
    }
    HoverHandler {
        id: hover
    }
    // Nothing of what is done here is for the film.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }

    Row {
        id: tabs
        x: 8
        y: 8
        spacing: 2
        Repeater {
            model: panel.pages
            IconButton {
                id: tab
                required property var modelData
                implicitWidth: 44
                implicitHeight: 38
                glyph: modelData.glyph
                text: Actions.tip(`panel-${modelData.id}`)
                Accessible.role: Accessible.PageTab
                onClicked: panel.opened(modelData.id)
                Rectangle {
                    anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 2 }
                    width: 16
                    height: 3
                    radius: 1.5
                    visible: panel.page === tab.modelData.id
                    color: Look.accent
                }
            }
        }
    }
    IconButton {
        anchors { right: parent.right; rightMargin: 8 }
        y: 11
        implicitWidth: 32
        glyphSize: 14
        glyph: "dismiss"
        text: i18nc("@action:button", "Close")
        onClicked: panel.opened("")
    }
    Label {
        id: heading
        x: 16
        y: 56
        width: parent.width - 32
        font.pointSize: Look.font.pointSize * 1.42
        font.weight: Font.DemiBold
        text: Actions.texts[`panel-${panel.page}`] ?? ""
    }
    Flickable {
        id: flick
        anchors { fill: parent; topMargin: 92; leftMargin: 16; rightMargin: 4; bottomMargin: 8 }
        contentHeight: content.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        interactive: contentHeight > height
        Loader {
            id: content
            width: flick.width - 12
            // By its name: it stays while the panel fades.
            source: panel.page ? `${panel.page.charAt(0).toUpperCase()}${panel.page.slice(1)}Panel.qml` : source
            onSourceChanged: flick.contentY = 0
        }
    }
    ThinScrollBar {
        anchors { top: flick.top; bottom: flick.bottom; right: parent.right; rightMargin: 1 }
        position: flick.visibleArea.yPosition
        size: flick.visibleArea.heightRatio
        onMoved: position => flick.contentY = position * flick.contentHeight
    }
}
