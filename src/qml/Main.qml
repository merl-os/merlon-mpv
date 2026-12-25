import QtQuick
import QtQuick.Dialogs
import QtQuick.Window
import org.kde.kirigami as Kirigami

/**
 * All that is seen over the film, in a window of its own: when there is nothing to show it is not there,
 * and nobody touches the film.
 */
Item {
    id: main

    /** The mouse has just moved. */
    property bool awake: true
    property string panel
    property string lastPanel: "picture"
    property bool settingsOpen: false
    property bool statistics: false
    readonly property bool home: !film.loaded
    readonly property bool asking: (goTo.item?.visible ?? false) || (address.item?.visible ?? false) || (commands.item?.visible ?? false) || (menu.item?.visible ?? false)
    readonly property bool showControls: film.loaded && !settingsOpen && (awake || asking)
    /** Whether there has to be a window for this. */
    readonly property bool needed: home || settingsOpen || controls.opacity > 0 || (side.item?.visible ?? false) || (figures.item?.visible ?? false) || osd.shown || notice.visible || asking
    readonly property bool pointerHidden: film.loaded && !settingsOpen && !awake && !asking && !(side.item?.hovered ?? false)

    function wake() {
        awake = true;
        idle.restart();
    }
    function openLazy(loader) {
        loader.active = true;
        loader.item?.open();
    }
    function popupMenu(a, b, c) {
        menu.active = true;
        if (c !== undefined) {
            menu.item?.popup(a, b, c);
        } else {
            menu.item?.popup(a, b);
        }
    }
    function openPanel(page: string) {
        panel = page === panel ? "" : page;
        if (panel) {
            side.active = true;
            lastPanel = panel;
        }
        wake();
    }
    function act(id: string) {
        if (id.startsWith("panel-")) {
            if (film.loaded) {
                settingsOpen = false;
                openPanel(id.slice(6));
            }
            return;
        }
        switch (id) {
        case "open": openLazy(films); break;
        case "open-address": openLazy(address); break;
        case "load-subtitle": openLazy(subtitles); break;
        case "go-to": openLazy(goTo); break;
        case "palette":
            if (commands.item?.visible) {
                commands.item.close();
            } else {
                openLazy(commands);
            }
            break;
        case "settings": settingsOpen = !settingsOpen; break;
        case "statistics": statistics = !statistics; break;
        case "leave":
            if (settingsOpen) {
                settingsOpen = false;
            } else if (panel) {
                panel = "";
            } else if (host.visibility === Window.FullScreen) {
                host.toggleFullScreen();
            }
            break;
        case "full-screen": host.toggleFullScreen(); break;
        case "size-50": host.fit(0.5); break;
        case "size-100": host.fit(1); break;
        case "size-200": host.fit(2); break;
        case "quit": host.close(); break;
        }
    }

    // The subtitles go up for the controls not to cover them.
    readonly property real covered: showControls && height > 0 ? 112 / height : 0
    onCoveredChanged: film.ask({ do: "cover", part: covered })

    // The settings cover the film: it waits for whoever is reading them.
    property bool waiting: false
    onSettingsOpenChanged: {
        if (settingsOpen && film.loaded && !film.pause) {
            waiting = true;
            film.set("pause", true);
        } else if (!settingsOpen && waiting) {
            waiting = false;
            film.set("pause", false);
        }
    }

    focus: true
    // And its keys do nothing there.
    Keys.onPressed: event => event.accepted = settingsOpen && event.key !== Qt.Key_Escape && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))

    Connections {
        target: film
        function onHappened(event) {
            switch (event.event) {
            case "act": main.act(event.action); break;
            case "osd":
                // The controls already say these.
                if (event.id !== "pause" || !main.awake) {
                    osd.show(event.id, event.value);
                }
                break;
            case "edit": Qt.openUrlExternally(host.url(event.path)); break;
            case "error": notice.show(main.explain(event)); break;
            }
        }
    }
    function explain(error: var): string {
        const name = String(error.path ?? "").split("/").pop();
        switch (error.kind) {
        case "film": return i18nc("@info", "“%1” could not be played: %2.", name, Format.reason(error.text));
        case "empty": return i18nc("@info", "There are no videos in “%1”.", name);
        case "subtitle": return i18nc("@info", "Those subtitles could not be loaded: %1.", error.text);
        case "picture": return i18nc("@info", "The picture could not be saved: %1.", error.text);
        case "on-top": return i18nc("@info", "Plasma does not let this window be always on top.");
        case "settings": return i18nc("@info", "The settings could not be saved: %1.", error.text);
        }
        return error.text;
    }
    Connections {
        target: host
        function onActiveChanged() {
            if (host.active) {
                film.ask({ do: "reload-settings" });
            }
        }
        function onTouched() {
            main.wake();
        }
        function onDropped(paths) {
            film.ask({ do: "open", paths: paths });
        }
    }
    Timer {
        id: idle
        interval: (film.settings.hideAfter ?? 2.5) * 1000
        running: true
        onTriggered: {
            if (controls.busy || title.hovered || main.asking) {
                restart();
            } else {
                main.awake = false;
            }
        }
    }

    Binding { target: Look; property: "overFilm"; value: film.loaded }
    Binding { target: Look; property: "themeInk"; value: theme.Kirigami.Theme.textColor }
    Binding { target: Look; property: "themeAccent"; value: theme.Kirigami.Theme.focusColor }
    Binding { target: Look; property: "themeWindow"; value: theme.Kirigami.Theme.backgroundColor }
    Binding { target: Look; property: "themeNegative"; value: theme.Kirigami.Theme.negativeTextColor }
    Binding { target: Look; property: "font"; value: theme.Kirigami.Theme.defaultFont }
    Binding { target: Look; property: "smallFont"; value: theme.Kirigami.Theme.smallFont }
    Binding { target: Look; property: "themeView"; value: view.Kirigami.Theme.backgroundColor }
    Item {
        id: theme
        Kirigami.Theme.inherit: false
        Kirigami.Theme.colorSet: Kirigami.Theme.Window
        Item {
            id: view
            Kirigami.Theme.inherit: false
            Kirigami.Theme.colorSet: Kirigami.Theme.View
        }
    }

    // The film: whatever is not over it.
    MouseArea {
        id: stage
        property point from
        property bool moved: false
        property bool paused: false
        anchors.fill: parent
        enabled: film.loaded && !main.settingsOpen
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton | Qt.BackButton | Qt.ForwardButton
        cursorShape: main.pointerHidden ? Qt.BlankCursor : Qt.ArrowCursor
        onPressed: mouse => {
            from = Qt.point(mouse.x, mouse.y);
            moved = false;
        }
        onPositionChanged: mouse => {
            if (pressedButtons === Qt.LeftButton && !moved && Math.hypot(mouse.x - from.x, mouse.y - from.y) > 8) {
                moved = true;
                if (host.visibility !== Window.FullScreen) {
                    host.startSystemMove();
                }
            }
        }
        onClicked: mouse => {
            switch (mouse.button) {
            case Qt.RightButton: main.popupMenu(mouse.x, mouse.y); break;
            case Qt.MiddleButton: host.toggleFullScreen(); break;
            case Qt.BackButton: Actions.perform("back"); break;
            case Qt.ForwardButton: Actions.perform("forward"); break;
            default:
                if (!moved) {
                    single.restart();
                }
            }
        }
        onDoubleClicked: mouse => {
            if (mouse.button === Qt.LeftButton) {
                // It may have been a slow one.
                if (!single.running && paused) {
                    Actions.perform("play-pause");
                }
                single.stop();
                paused = false;
                host.toggleFullScreen();
            }
        }
        onWheel: wheel => Actions.perform(wheel.angleDelta.y > 0 ? "volume-up" : "volume-down")
        // To know that there is not another click behind.
        Timer {
            id: single
            interval: 220
            onTriggered: {
                Actions.perform("play-pause");
                stage.paused = true;
                forget.restart();
            }
        }
        Timer {
            id: forget
            interval: 400
            onTriggered: stage.paused = false
        }
    }

    // Without a film, a window like any other.
    Rectangle {
        anchors.fill: parent
        visible: main.home || main.settingsOpen
        radius: host.square ? 0 : Look.radius
        color: Look.window

        Loader {
            anchors { fill: parent; topMargin: Look.titleBar }
            active: main.home && !main.settingsOpen
            source: "HomePage.qml"
        }
        Loader {
            anchors { fill: parent; topMargin: Look.titleBar }
            active: main.settingsOpen
            source: "SettingsPage.qml"
        }
    }

    Rectangle {
        anchors { left: parent.left; right: parent.right }
        height: 96
        visible: opacity > 0
        opacity: film.loaded && !main.settingsOpen ? title.opacity : 0
        topLeftRadius: host.square ? 0 : Look.radius
        topRightRadius: topLeftRadius
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.alpha("black", 0.6) }
            GradientStop { position: 1; color: "transparent" }
        }
    }
    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 190
        visible: controls.visible
        opacity: controls.opacity
        bottomLeftRadius: host.square ? 0 : Look.radius
        bottomRightRadius: bottomLeftRadius
        gradient: Gradient {
            GradientStop { position: 0; color: "transparent" }
            GradientStop { position: 0.5; color: Qt.alpha("black", 0.5) }
            GradientStop { position: 1; color: Qt.alpha("black", 0.8) }
        }
    }
    TitleBar {
        id: title
        width: parent.width
        visible: opacity > 0
        opacity: main.home || main.settingsOpen || main.showControls ? 1 : 0
        title: main.settingsOpen || main.home ? i18nc("@title:window", "Media Player") : film.title
        canGoBack: main.settingsOpen || film.loaded
        onBack: main.settingsOpen ? main.settingsOpen = false : Actions.perform("close-film")
        Behavior on opacity {
            NumberAnimation { duration: 140 }
        }
    }
    Controls {
        id: controls
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        visible: opacity > 0
        opacity: main.showControls ? 1 : 0
        panel: main.panel
        onPanelRequested: panel => main.openPanel(panel)
        onMenuRequested: button => {
            menu.active = true;
            menu.item?.popup(button, 0, -(menu.item?.implicitHeight ?? 0) - 8);
        }
        Behavior on opacity {
            NumberAnimation { duration: 140 }
        }
    }
    Loader {
        id: side
        active: false
        anchors { right: parent.right; rightMargin: 12; top: parent.top; topMargin: Look.titleBar + 8; bottom: parent.bottom; bottomMargin: 116 }
        width: Math.min(380, parent.width - 24)
        sourceComponent: SidePanel {
            page: film.loaded && !main.settingsOpen ? main.panel : ""
            onOpened: page => main.panel = page
        }
    }
    Loader {
        id: figures
        active: main.statistics && film.loaded && !main.settingsOpen
        x: 20
        y: Look.titleBar + 12
        width: Math.min(460, parent.width - 40)
        source: "Statistics.qml"
    }
    Osd {
        id: osd
        x: figures.item && figures.item.visible && figures.x + figures.width + width + 32 < parent.width ? figures.x + figures.width + 12 : 20
        y: Look.titleBar + 12
    }
    Notice {
        id: notice
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: film.loaded ? 124 : 24 }
    }

    // Around everything, like the line that the decoration draws.
    Rectangle {
        anchors.fill: parent
        radius: Look.radius
        visible: !host.square && (main.home || main.settingsOpen)
        color: "transparent"
        border.width: 1
        border.color: Look.dark ? Qt.alpha("white", host.active ? 0.20 : 0.13) : Qt.alpha("black", host.active ? 0.20 : 0.13)
    }
    ResizeHandles {
        anchors.fill: parent
        target: host
        enabled: !host.square
    }

    Loader {
        id: menu
        active: false
        source: "ContextMenu.qml"
    }
    Loader {
        id: goTo
        active: false
        source: "GoToDialog.qml"
    }
    Loader {
        id: address
        active: false
        source: "AddressDialog.qml"
    }
    Loader {
        id: commands
        active: false
        source: "CommandPalette.qml"
    }
    Loader {
        id: films
        active: false
        sourceComponent: FileDialog {
            parentWindow: host
            title: i18nc("@title:window", "Open")
            fileMode: FileDialog.OpenFiles
            nameFilters: [
                i18nc("@item:inlistbox", "Videos") + " (*.mkv *.mp4 *.m4v *.mov *.avi *.webm *.ts *.m2ts *.mts *.mpg *.mpeg *.vob *.wmv *.flv *.ogv *.3gp *.m3u *.m3u8)",
                i18nc("@item:inlistbox", "All files") + " (*)",
            ]
            onAccepted: film.ask({ do: "open", paths: selectedFiles.map(url => host.path(url)) })
        }
    }
    Loader {
        id: subtitles
        active: false
        sourceComponent: FileDialog {
            parentWindow: host
            title: i18nc("@title:window", "Load subtitles")
            fileMode: FileDialog.OpenFiles
            currentFolder: host.folder(film.path)
            nameFilters: [
                i18nc("@item:inlistbox", "Subtitles") + " (*.srt *.ass *.ssa *.sup *.sub *.idx *.vtt *.ttml *.smi *.mks)",
                i18nc("@item:inlistbox", "All files") + " (*)",
            ]
            onAccepted: film.ask({ do: "open", paths: selectedFiles.map(url => host.path(url)) })
        }
    }
}
