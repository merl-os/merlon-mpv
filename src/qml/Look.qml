pragma Singleton

import QtQuick

/**
 * Colours and measures. Those of the theme are filled in by Main.qml, because Kirigami.Theme only
 * works in items that are in a window.
 */
QtObject {
    /** Next to a film nothing should shine, whatever the theme is. */
    property bool overFilm: false
    property color themeInk: "black"
    property color themeAccent: "#0067c0"
    property color themeWindow: "#f3f3f3"
    property color themeView: "white"
    property color themeNegative: "#c42b1c"
    property font font
    property font smallFont

    readonly property color ink: overFilm ? "white" : themeInk
    readonly property color window: overFilm ? "#1c1c1c" : themeWindow
    readonly property color view: overFilm ? "#272727" : themeView
    readonly property color negative: dark ? "#ff99a4" : themeNegative
    // Over something dark, Windows uses a lighter one.
    readonly property color accent: dark && themeAccent.hslLightness < 0.6
        ? Qt.hsla(Math.max(0, themeAccent.hslHue), themeAccent.hslSaturation, 0.68, 1) : themeAccent
    readonly property color onAccent: accent.hslLightness > 0.55 ? "black" : "white"

    readonly property bool dark: ink.hslLightness > 0.5
    readonly property color dimInk: Qt.alpha(ink, dark ? 0.72 : 0.62)
    readonly property color line: Qt.alpha(ink, dark ? 0.09 : 0.09)
    readonly property color hover: Qt.alpha(ink, dark ? 0.08 : 0.05)
    readonly property color pressed: Qt.alpha(ink, dark ? 0.05 : 0.03)
    /** What menus and dialogs are made of. */
    readonly property color raised: overFilm ? "#2c2c2c" : dark ? Qt.lighter(view, 1.12) : "#fbfbfb"
    readonly property color raisedLine: dark ? Qt.alpha("black", 0.5) : Qt.alpha("black", 0.12)
    readonly property color good: dark ? "#6ccb5f" : "#0f7b0f"
    readonly property color caution: dark ? "#fce100" : "#9d5d00"
    readonly property real disabled: 0.38

    readonly property int titleBar: 40
    readonly property int radius: 8
}
