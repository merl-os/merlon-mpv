// SPDX-License-Identifier: GPL-3.0-or-later
// Only what it takes to try the video; the real ones come with phase 1.
import QtQuick

Rectangle {
    id: controls

    required property var film
    required property var window
    readonly property real position: Number(film.state["time-pos"] ?? 0)
    readonly property real duration: Number(film.state["duration"] ?? 0)

    color: "#b0202020"

    component Button: Text {
        signal clicked

        color: "white"
        font.pixelSize: 15
        anchors.verticalCenter: parent.verticalCenter

        TapHandler {
            onTapped: parent.clicked()
        }
    }

    Rectangle {
        id: track

        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 20 }
        height: 4
        radius: 2
        color: "#60ffffff"

        Rectangle {
            width: controls.duration > 0 ? parent.width * controls.position / controls.duration : 0
            height: parent.height
            radius: 2
            color: "#4cc2ff"
        }
        TapHandler {
            margin: 12
            onTapped: point => controls.film.command(["seek", String(100 * point.position.x / track.width), "absolute-percent"])
        }
    }
    Row {
        anchors { left: parent.left; bottom: parent.bottom; margins: 20 }
        height: 24
        spacing: 24

        Button {
            text: controls.film.state["pause"] === "yes" ? "Reproducir" : "Pausa"
            onClicked: controls.film.command(["cycle", "pause"])
        }
        Button {
            text: "Pantalla completa"
            onClicked: controls.window.toggleFullScreen()
        }
        Button {
            text: `${controls.film.state["output"] ?? ""}  ${controls.film.state["hwdec-current"] ?? ""}  ${Number(controls.film.state["refreshRate"] ?? 0).toFixed(3)} Hz`
        }
    }
}
