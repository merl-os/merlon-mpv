import QtQuick
import QtQuick.Templates as T

T.Menu {
    id: menu

    implicitWidth: Math.max(200, contentWidth + leftPadding + rightPadding)
    // The film may be in a window that is smaller than the menu.
    implicitHeight: Math.min(contentHeight + topPadding + bottomPadding, (parent?.Window.height ?? 9999) - 2 * margins)
    margins: 6
    padding: 3
    leftPadding: 4
    rightPadding: 4
    overlap: 4
    // As wide as its widest entry, which the template does not do by itself.
    contentWidth: {
        let widest = 0;
        for (let i = 0; i < count; ++i) {
            widest = Math.max(widest, itemAt(i)?.implicitWidth ?? 0);
        }
        return widest;
    }

    delegate: MenuItem {}
    contentItem: ListView {
        implicitHeight: contentHeight
        model: menu.contentModel
        interactive: contentHeight > height
        clip: interactive
        boundsBehavior: Flickable.StopAtBounds
        currentIndex: menu.currentIndex
    }
    background: Raised {}
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 90 }
    }
}
