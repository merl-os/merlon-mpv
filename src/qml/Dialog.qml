import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

/** A question over the window, with its buttons in a strip at the bottom. */
T.Popup {
    id: dialog

    property string title
    property string acceptText
    property bool canAccept: true
    default property alias content: body.data
    signal accepted()

    function accept() {
        if (canAccept) {
            close();
            accepted();
        }
    }

    parent: T.Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round((parent.height - height) / 2)
    width: Math.min(440, parent.width - 48)
    height: contentHeight
    contentHeight: column.implicitHeight
    padding: 0
    modal: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape

    T.Overlay.modal: Rectangle {
        color: Qt.alpha("black", 0.3)
        radius: host.square ? 0 : Look.radius
    }
    background: Raised {}
    contentItem: ColumnLayout {
        id: column
        spacing: 0

        ColumnLayout {
            id: body
            Layout.margins: 24
            Layout.topMargin: 20
            spacing: 14

            Label {
                Layout.fillWidth: true
                text: dialog.title
                font.pointSize: Look.font.pointSize * 1.42
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                elide: Text.ElideNone
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 72
            bottomLeftRadius: 8
            bottomRightRadius: 8
            color: Qt.alpha(Look.window, 0.9)

            RowLayout {
                anchors.fill: parent
                anchors.margins: 20
                spacing: 8

                PushButton {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 10
                    highlighted: true
                    enabled: dialog.canAccept
                    text: dialog.acceptText
                    onClicked: dialog.accept()
                }
                PushButton {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 10
                    text: i18nc("@action:button", "Cancel")
                    onClicked: dialog.close()
                }
            }
        }
    }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 120 }
        NumberAnimation { property: "scale"; from: 1.04; to: 1; duration: 160; easing.type: Easing.OutCubic }
    }
}
