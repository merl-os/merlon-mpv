import QtQuick
import QtQuick.Layouts
import QtQuick.Window

/** What Windows has at the bottom, and what it does not. */
Item {
    id: controls

    property string panel
    readonly property bool busy: hover.hovered || seek.busy || volume.pressed
    /** The numbers that somebody who looks frame by frame wants. */
    readonly property bool precise: film.pause && width > 520
    signal panelRequested(string panel)
    signal menuRequested(Item button)

    implicitHeight: 104

    HoverHandler {
        id: hover
    }
    // The clicks between the buttons are not for the film.
    MouseArea {
        anchors.fill: parent
        onWheel: wheel => Actions.perform(wheel.angleDelta.y > 0 ? "volume-up" : "volume-down")
    }

    RowLayout {
        id: times
        anchors { left: parent.left; right: parent.right; leftMargin: 18; rightMargin: 18 }
        y: 4
        spacing: 8

        Label {
            id: elapsed
            Layout.preferredWidth: Math.max(implicitWidth, metrics.width)
            font.features: { "tnum": 1 }
            text: Format.time(seek.position, controls.precise)
            TextMetrics {
                id: metrics
                font: elapsed.font
                text: Format.time(film.duration ?? 0, controls.precise)
            }
            TapHandler {
                onTapped: Actions.perform("go-to")
            }
            HoverHandler {
                id: timeHover
                cursorShape: Qt.PointingHandCursor
            }
            Tip {
                text: Actions.tip("go-to")
                visible: timeHover.hovered
            }
        }
        SeekBar {
            id: seek
            Layout.fillWidth: true
        }
        Label {
            property bool remaining: true
            font.features: { "tnum": 1 }
            text: remaining ? Format.time(seek.position - (film.duration ?? 0)) : Format.time(film.duration ?? 0)
            TapHandler {
                onTapped: parent.remaining = !parent.remaining
            }
            HoverHandler {
                cursorShape: Qt.PointingHandCursor
            }
        }
    }

    StatusPill {
        id: pill
        x: 18
        anchors.verticalCenter: middle.verticalCenter
        room: middle.x - x - 12
        onClicked: controls.panelRequested("fidelity")
    }

    Row {
        id: middle
        x: {
            // In the middle of the window, unless what there is on the right does not let it.
            const centered = (parent.width - width) / 2;
            return Math.round(Math.max(12, Math.min(centered, right.x - width - 8)));
        }
        y: 42
        spacing: 4

        ActionButton {
            anchors.verticalCenter: parent.verticalCenter
            visible: controls.width > 820
            perform: "frame-back"
            glyph: "previous_frame"
        }
        ActionButton {
            anchors.verticalCenter: parent.verticalCenter
            visible: controls.width > 480
            perform: "previous"
            glyph: "previous"
        }
        ActionButton {
            anchors.verticalCenter: parent.verticalCenter
            perform: "back-button"
            glyph: "skip_back_10"
        }
        PlayButton {}
        ActionButton {
            anchors.verticalCenter: parent.verticalCenter
            perform: "forward-button"
            glyph: "skip_forward_30"
        }
        ActionButton {
            anchors.verticalCenter: parent.verticalCenter
            visible: controls.width > 480
            perform: "next"
            glyph: "next"
        }
        ActionButton {
            anchors.verticalCenter: parent.verticalCenter
            visible: controls.width > 820
            perform: "frame-forward"
            glyph: "next_frame"
        }
    }

    Row {
        id: right
        anchors { right: parent.right; rightMargin: 12; verticalCenter: middle.verticalCenter }
        spacing: 2

        SpeedButton {
            anchors.verticalCenter: parent.verticalCenter
        }
        ActionButton {
            perform: "panel-subtitles"
            glyph: "closed_caption"
            checked: controls.panel === "subtitles"
            opacity: film.subVisibility && film.trackList.some(track => track.type === "sub" && track.selected) ? 1 : 0.6
        }
        ActionButton {
            perform: "mute"
            glyph: film.mute ? "speaker_mute" : film.volume === 0 ? "speaker_0" : film.volume < 50 ? "speaker_1" : "speaker_2"
        }
        Slider {
            id: volume
            anchors.verticalCenter: parent.verticalCenter
            visible: controls.width > 700
            width: 104
            step: 1
            text: i18nc("@info:whatsthis", "Volume")
            value: film.mute ? 0 : film.volume
            onMoved: value => {
                film.set("mute", false);
                film.set("volume", value);
            }
        }
        ActionButton {
            visible: controls.width > 480
            perform: controls.panel ? `panel-${controls.panel}` : "panel-picture"
            glyph: "options"
            checked: controls.panel.length > 0
            text: i18nc("@info:tooltip", "Panels: picture, subtitles, audio, playlist and fidelity")
        }
        ActionButton {
            perform: "full-screen"
            glyph: host.visibility === Window.FullScreen ? "full_screen_minimize" : "full_screen_maximize"
        }
        IconButton {
            id: more
            implicitWidth: 40
            implicitHeight: 40
            glyph: "more"
            text: i18nc("@action:button", "More")
            onClicked: controls.menuRequested(more)
        }
    }
}
