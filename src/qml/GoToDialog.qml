import QtQuick
import QtQuick.Layouts

Dialog {
    id: dialog

    readonly property real target: Format.parse(field.text)

    title: i18nc("@title:window", "Go to")
    acceptText: i18nc("@action:button", "Go")
    canAccept: target >= 0 && target <= film.duration
    onAboutToShow: {
        field.text = Format.time(film.timePos ?? 0, true);
        field.selectAll();
        field.forceActiveFocus();
    }
    onAccepted: film.ask({ do: "seek", to: target })

    TextField {
        id: field
        Layout.fillWidth: true
        onAccepted: dialog.accept()
    }
    Label {
        Layout.fillWidth: true
        small: true
        dim: true
        wrapMode: Text.Wrap
        elide: Text.ElideNone
        text: i18nc("@info", "A time, such as 1:02:03.5, or a frame, such as #1234. The video lasts %1.", Format.time(film.duration ?? 0, true))
    }
}
