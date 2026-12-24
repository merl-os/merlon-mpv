import QtQuick
import QtQuick.Layouts

/** Waits for a key for one of the actions. */
Dialog {
    id: dialog

    property string action
    property string key
    readonly property string owner: film.actions.find(other => other.id !== action && film.shortcuts[other.id].includes(key))?.id ?? ""

    function ask(id: string) {
        action = id;
        key = "";
        open();
    }

    title: Actions.texts[action] ?? ""
    acceptText: i18nc("@action:button", "Use it")
    canAccept: key.length > 0
    onAboutToShow: catcher.forceActiveFocus()
    onAccepted: film.ask({ do: "bind", action: action, keys: film.shortcuts[action].filter(other => other !== key).concat(key) })

    FocusScope {
        id: catcher
        Layout.fillWidth: true
        implicitHeight: 64
        focus: true
        Keys.onShortcutOverride: event => event.accepted = event.key !== Qt.Key_Escape
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Escape) {
                return;
            }
            event.accepted = true;
            // Enter is a key like any other, but the second time it is for finishing.
            if (dialog.key === "Return" && event.key === Qt.Key_Return) {
                dialog.accept();
                return;
            }
            dialog.key = host.keyOf(event.key, event.modifiers) || dialog.key;
        }
        Rectangle {
            anchors.fill: parent
            radius: 4
            color: Look.hover
            border.width: 1
            border.color: Look.accent
        }
        Label {
            anchors.centerIn: parent
            dim: !dialog.key
            text: dialog.key ? host.keyName(dialog.key) : i18nc("@info", "Press the key, with Ctrl, Alt or Shift if you want")
        }
    }
    Label {
        Layout.fillWidth: true
        small: true
        dim: true
        wrapMode: Text.Wrap
        elide: Text.ElideNone
        text: dialog.owner ? i18nc("@info", "Now it is for “%1”, which will be left without it.", Actions.texts[dialog.owner]) : " "
    }
}
