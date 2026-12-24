import QtQuick
import QtQuick.Layouts

Dialog {
    id: dialog

    title: i18nc("@title:window", "Open an address")
    acceptText: i18nc("@action:button", "Open")
    canAccept: /^[a-z]+:\/\/\S+$/i.test(field.text.trim())
    onAboutToShow: {
        field.text = "";
        field.forceActiveFocus();
    }
    onAccepted: film.ask({ do: "open", paths: [field.text.trim()] })

    TextField {
        id: field
        Layout.fillWidth: true
        placeholderText: "https://"
        inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
        onAccepted: dialog.accept()
    }
}
