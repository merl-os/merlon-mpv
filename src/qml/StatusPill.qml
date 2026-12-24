import QtQuick
import QtQuick.Templates as T

/** What is being seen, in one line. The rest is in the panel of fidelity. */
T.AbstractButton {
    id: pill

    property real room: 0
    readonly property var video: film.videoParams ?? {}
    readonly property list<string> parts: {
        const height = Math.round(video.h ?? 0);
        const width = Math.round(video.w ?? 0);
        const size = width >= 7600 ? "8K" : width >= 3800 ? "4K" : width >= 2500 ? "1440p" : width >= 1900 ? "1080p"
                   : width >= 1200 ? "720p" : height ? `${height}p` : "";
        const range = video.gamma === "pq" ? "HDR10" : video.gamma === "hlg" ? "HLG" : "SDR";
        const hdr = range !== "SDR";
        const parts = [size, hdr && film.output && !film.output.hdr ? `${range} → SDR` : range];
        if (film.containerFps > 0) {
            parts.push(i18nc("@info frames per second", "%1 fps", Format.brief(film.containerFps, 3)));
        }
        parts.push(film.hwdecCurrent && film.hwdecCurrent !== "no" ? "GPU" : "CPU");
        return parts.filter(part => part);
    }

    visible: room > 110 && (video.w ?? 0) > 0
    implicitWidth: Math.min(room, label.implicitWidth)
    implicitHeight: 28
    hoverEnabled: true
    focusPolicy: Qt.TabFocus

    background: Rectangle {
        radius: 14
        color: Qt.alpha("white", pill.down ? 0.08 : pill.hovered ? 0.18 : 0.12)
        border.width: pill.visualFocus ? 2 : 0
        border.color: "white"
    }
    Rectangle {
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        width: 8
        height: 8
        radius: 4
        visible: Fidelity.verdict.length > 0
        color: Fidelity.color(Fidelity.verdict)
    }
    contentItem: Label {
        id: label
        leftPadding: Fidelity.verdict ? 28 : 12
        rightPadding: 12
        verticalAlignment: Text.AlignVCenter
        small: true
        text: pill.parts.slice(0, pill.room > 260 ? 4 : 2).join("  ·  ")
    }
    Tip {
        text: [Actions.tip("panel-fidelity"), ...(Fidelity.verdict ? [Fidelity.title(), ...(film.fidelity.findings ?? [])
            .filter(finding => finding.level !== "note").map(finding => `• ${Fidelity.words(finding).title}`)] : [])].join("\n")
        visible: pill.hovered && !pill.down
    }
}
