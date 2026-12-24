pragma ComponentBehavior: Bound

import QtQuick

/** The verdict, why, and all the steps from the file to the screen. */
Column {
    id: panel

    readonly property var findings: Fidelity.report.findings ?? []

    spacing: 8

    Label {
        width: parent.width
        visible: !Fidelity.verdict
        dim: true
        wrapMode: Text.Wrap
        text: film.loaded ? i18nc("@info", "This has no video to look at.") : i18nc("@info", "Open a video to know how it is being seen.")
    }
    Rectangle {
        width: parent.width
        height: verdict.height + 24
        visible: Fidelity.verdict.length > 0
        radius: Look.radius
        color: Qt.alpha(Fidelity.color(Fidelity.verdict), 0.14)
        border.color: Qt.alpha(Fidelity.color(Fidelity.verdict), 0.35)

        Glyph {
            id: shield
            x: 14
            y: 14
            width: 26
            height: 26
            name: Fidelity.glyph(Fidelity.verdict)
            color: Fidelity.color(Fidelity.verdict)
        }
        Column {
            id: verdict
            anchors { left: shield.right; leftMargin: 14; right: parent.right; rightMargin: 14 }
            y: 12
            spacing: 2
            Label {
                width: parent.width
                font.pointSize: Look.font.pointSize * 1.2
                font.weight: Font.DemiBold
                text: Fidelity.title()
            }
            Label {
                width: parent.width
                wrapMode: Text.Wrap
                elide: Text.ElideNone
                text: Fidelity.meaning()
            }
        }
    }
    Repeater {
        // By its number, for the cards to stay where they are when only a figure changes.
        model: panel.findings.length
        Rectangle {
            id: card
            required property int index
            readonly property var finding: panel.findings[index] ?? { id: "", level: "note" }
            readonly property var said: Fidelity.words(finding)
            width: panel.width
            height: texts.height + 20
            radius: Look.radius
            color: Qt.alpha(Look.ink, 0.045)

            Glyph {
                id: mark
                x: 14
                y: 12
                width: 18
                height: 18
                name: Fidelity.glyph(card.finding.level)
                color: Fidelity.color(card.finding.level)
            }
            Column {
                id: texts
                anchors { left: mark.right; leftMargin: 12; right: parent.right; rightMargin: 12 }
                y: 10
                spacing: 3
                Label {
                    width: parent.width
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    text: card.said.title
                }
                Label {
                    width: parent.width
                    dim: true
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    text: card.said.text
                }
                Item {
                    width: parent.width
                    height: 38
                    visible: button.text.length > 0
                    PushButton {
                        id: button
                        y: 6
                        text: card.said.mend ?? ""
                        onClicked: card.said.action()
                    }
                }
            }
        }
    }

    PanelSection {
        visible: Fidelity.path.length > 0
        title: i18nc("@title:group", "From the file to the screen")

        Repeater {
            model: Fidelity.path.length
            Item {
                id: step
                required property int index
                readonly property var about: Fidelity.path[index] ?? { name: "", lines: [], level: "faithful" }
                width: panel.width
                height: lines.height + 14

                // The way, with a stop at each step.
                Rectangle {
                    x: 6
                    y: step.index > 0 ? 0 : 12
                    width: 2
                    height: step.index < Fidelity.path.length - 1 ? parent.height - y : 12 - y
                    color: Look.line
                }
                Rectangle {
                    x: 2
                    y: 7
                    width: 10
                    height: 10
                    radius: 5
                    color: Fidelity.color(step.about.level === "note" ? "faithful" : step.about.level)
                }
                Column {
                    id: lines
                    anchors { left: parent.left; leftMargin: 24; right: parent.right }
                    y: 3
                    Label {
                        text: step.about.name
                        font.weight: Font.DemiBold
                    }
                    Repeater {
                        model: step.about.lines.length
                        Label {
                            required property int index
                            width: lines.width
                            small: true
                            dim: true
                            font.features: { "tnum": 1 }
                            wrapMode: Text.Wrap
                            elide: Text.ElideNone
                            text: step.about.lines[index] ?? ""
                        }
                    }
                }
            }
        }
    }
    Label {
        width: parent.width
        visible: Fidelity.verdict.length > 0
        small: true
        dim: true
        wrapMode: Text.Wrap
        elide: Text.ElideNone
        text: i18nc("@info", "The player answers for what it gives, not for what the panel of the screen does with it: that takes a colorimeter.")
    }
    PushButton {
        width: parent.width
        visible: Fidelity.verdict.length > 0
        text: copied.running ? i18nc("@action:button", "Copied") : i18nc("@action:button", "Copy all this")
        onClicked: {
            host.copy(Fidelity.text());
            copied.restart();
        }
        Timer {
            id: copied
            interval: 1500
        }
    }
}
