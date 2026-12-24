pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T

/** All that can be done and the key that does it. Write a little and press Enter. */
T.Popup {
    id: commands

    readonly property var found: {
        const plain = text => text.normalize("NFD").replace(/[\u0300-\u036f]/g, "").toLowerCase();
        const words = plain(field.text).split(/\s+/).filter(word => word);
        return film.actions.filter(action => film.loaded || action.always).filter(action => {
            const text = plain(`${Actions.groups[action.group]} ${Actions.texts[action.id]} ${film.shortcuts[action.id].join(" ")}`);
            return words.every(word => text.includes(word));
        });
    }
    function choose() {
        const action = found[list.currentIndex];
        close();
        if (action) {
            Actions.perform(action.id);
        }
    }

    parent: T.Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round(Math.min(72, parent.height * 0.08))
    width: Math.min(560, parent.width - 32)
    height: Math.min(parent.height - y - 24, 60 + list.contentHeight + 8)
    padding: 0
    modal: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    onAboutToShow: {
        field.text = "";
        list.currentIndex = 0;
        list.positionViewAtBeginning();
        field.forceActiveFocus();
    }

    T.Overlay.modal: Item {}
    background: Raised {}
    contentItem: Item {
        TextField {
            id: field
            x: 12
            y: 12
            width: parent.width - 24
            glyph: "search"
            placeholderText: i18nc("@info:placeholder", "What do you want to do?")
            onTextChanged: list.currentIndex = 0
            onAccepted: commands.choose()
            Keys.onDownPressed: list.incrementCurrentIndex()
            Keys.onUpPressed: list.decrementCurrentIndex()
        }
        ListView {
            id: list
            anchors { fill: parent; topMargin: 56; bottomMargin: 6; leftMargin: 6; rightMargin: 6 }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: commands.found
            delegate: T.AbstractButton {
                id: row
                required property var modelData
                required property int index
                width: ListView.view.width
                implicitHeight: 34
                hoverEnabled: true
                onHoveredChanged: if (hovered) list.currentIndex = index
                onClicked: commands.choose()
                background: Rectangle {
                    radius: 4
                    color: row.ListView.isCurrentItem ? Look.hover : "transparent"
                }
                contentItem: Item {
                    Label {
                        x: 12
                        width: keys.x - x - 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: Actions.texts[row.modelData.id]
                    }
                    Row {
                        id: keys
                        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        spacing: 6
                        Repeater {
                            model: film.shortcuts[row.modelData.id].filter(key => !key.startsWith("Media") && !key.startsWith("Volume") && !key.startsWith("Toggle"))
                            Rectangle {
                                required property string modelData
                                width: key.implicitWidth + 14
                                height: 22
                                radius: 4
                                color: Look.hover
                                border.width: 1
                                border.color: Look.line
                                Label {
                                    id: key
                                    anchors.centerIn: parent
                                    small: true
                                    text: host.keyName(parent.modelData)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
