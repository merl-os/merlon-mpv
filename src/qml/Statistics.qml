pragma ComponentBehavior: Bound

import QtQuick

/** The figures of what is being seen, over the film and without touching the mouse, as in MPC-HC. */
Rectangle {
    id: figures

    readonly property var steps: visible ? Fidelity.path : []
    readonly property list<string> findings: visible ? (Fidelity.report.findings ?? [])
        .filter(finding => finding.level !== "note").map(finding => Fidelity.words(finding).title) : []

    height: lines.height + 24
    radius: Look.radius
    color: Qt.alpha("black", 0.72)
    border.width: 1
    border.color: Qt.alpha("white", 0.08)

    Column {
        id: lines
        x: 14
        y: 12
        width: parent.width - 28
        spacing: 5

        Row {
            spacing: 8
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 8
                height: 8
                radius: 4
                visible: Fidelity.verdict.length > 0
                color: Fidelity.color(Fidelity.verdict)
            }
            Label {
                width: Math.min(implicitWidth, lines.width - 16)
                color: "white"
                font.weight: Font.DemiBold
                text: Fidelity.verdict ? Fidelity.title() : i18nc("@info", "Measuring…")
            }
        }
        Label {
            width: parent.width
            visible: figures.findings.length > 0
            small: true
            color: Qt.alpha("white", 0.8)
            wrapMode: Text.Wrap
            elide: Text.ElideNone
            text: figures.findings.join(" · ")
        }
        Repeater {
            // By its number, for the lines to stay where they are when only a figure changes.
            model: figures.steps.length
            Item {
                id: step
                required property int index
                readonly property var about: figures.steps[index] ?? { name: "", lines: [] }
                width: lines.width
                height: said.height
                Label {
                    width: 96
                    small: true
                    color: Qt.alpha("white", 0.6)
                    text: step.about.name
                }
                Label {
                    id: said
                    x: 104
                    width: parent.width - x
                    small: true
                    color: "white"
                    font.features: { "tnum": 1 }
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    text: step.about.lines.join("\n")
                }
            }
        }
    }
}
