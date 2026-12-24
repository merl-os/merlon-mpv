import QtQuick
import QtQuick.Window

/** The edges of a window without decoration. */
Item {
    id: handles

    required property var target
    readonly property int thickness: 5
    readonly property int corner: 12

    component Handle: MouseArea {
        required property int edges
        enabled: handles.enabled
        visible: enabled
        cursorShape: edges === (Qt.TopEdge | Qt.LeftEdge) || edges === (Qt.BottomEdge | Qt.RightEdge) ? Qt.SizeFDiagCursor
                   : edges === (Qt.TopEdge | Qt.RightEdge) || edges === (Qt.BottomEdge | Qt.LeftEdge) ? Qt.SizeBDiagCursor
                   : edges & (Qt.LeftEdge | Qt.RightEdge) ? Qt.SizeHorCursor : Qt.SizeVerCursor
        onPressed: handles.target.startSystemResize(edges)
    }

    Handle {
        edges: Qt.TopEdge
        x: handles.corner
        width: parent.width - 2 * handles.corner
        height: 4
    }
    Handle {
        edges: Qt.BottomEdge
        x: handles.corner
        y: parent.height - height
        width: parent.width - 2 * handles.corner
        height: handles.thickness
    }
    Handle {
        edges: Qt.LeftEdge
        y: handles.corner
        width: handles.thickness
        height: parent.height - 2 * handles.corner
    }
    Handle {
        edges: Qt.RightEdge
        x: parent.width - width
        y: handles.corner
        width: 4
        height: parent.height - 2 * handles.corner
    }
    Handle {
        edges: Qt.TopEdge | Qt.LeftEdge
        width: handles.corner
        height: handles.thickness
    }
    Handle {
        edges: Qt.TopEdge | Qt.RightEdge
        x: parent.width - width
        width: handles.thickness
        height: handles.thickness
    }
    Handle {
        edges: Qt.BottomEdge | Qt.LeftEdge
        y: parent.height - height
        width: handles.corner
        height: handles.corner
    }
    Handle {
        edges: Qt.BottomEdge | Qt.RightEdge
        x: parent.width - width
        y: parent.height - height
        width: handles.corner
        height: handles.corner
    }
}
