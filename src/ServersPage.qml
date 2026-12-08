import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import CymtX

// Your own music on your own server: Navidrome or another Subsonic server,
// Jellyfin, or Plex. Add one, then browse its albums, search, and play.
FocusScope {
    id: root
    property bool adding: servers.list.length === 0
    property string sort: "newest"
    readonly property var kinds: [
        { kind: "subsonic", label: qsTr("Navidrome or Subsonic"), hint: "http://192.168.1.10:4533" },
        { kind: "jellyfin", label: qsTr("Jellyfin"), hint: "http://192.168.1.10:8096" },
        { kind: "plex", label: qsTr("Plex"), hint: "http://192.168.1.10:32400" }
    ]
    readonly property var kind: kinds[kindBox.currentIndex] || kinds[0]
    readonly property bool inAlbum: servers.album.id !== undefined

    readonly property var rows: {
        const out = []
        if (inAlbum) {
            servers.songs.forEach((s, i) => out.push(Object.assign({ kind: "song", index: i, section: qsTr("Songs") }, s)))
            return out
        }
        for (const a of servers.albums) out.push(Object.assign({ kind: "album", section: qsTr("Albums") }, a))
        servers.songs.forEach((s, i) => out.push(Object.assign({ kind: "song", index: i, section: qsTr("Songs") }, s)))
        return out
    }

    function activate(row) {
        if (row.kind === "album") servers.openAlbum(row.id)
        else servers.playSongs(servers.songs, row.index)
    }

    Connections {
        target: servers
        function onAdded() { root.adding = false; password.text = "" }
        function onPlexLinkChanged() { if (servers.plexLink.length) Qt.openUrlExternally(servers.plexLink) }
    }
    Timer { id: typing; interval: 400; onTriggered: servers.search(search.text) }
    // The server chosen at start has nothing loaded until it is shown.
    onVisibleChanged: if (visible && servers.current.length && servers.albums.length === 0 && !servers.busy) servers.loadAlbums(root.sort)
    Keys.onEscapePressed: if (root.inAlbum) servers.loadAlbums(root.sort)

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.margins: 24
            Layout.bottomMargin: 4
            spacing: 10
            IconButton {
                visible: root.inAlbum && !root.adding
                glyph: "back"
                tip: qsTr("Back to the albums (Esc)")
                onClicked: servers.loadAlbums(root.sort)
            }
            ScrambleText {
                Layout.fillWidth: true
                target: root.inAlbum && !root.adding ? (servers.album.title || "") : qsTr("Servers")
                color: Style.text
                font.pixelSize: Style.fontTitle
                font.weight: Font.Bold
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.bottomMargin: 12
            text: root.inAlbum && !root.adding
                  ? [servers.album.artist, servers.album.year > 0 ? String(servers.album.year) : ""].filter(t => t.length).join("  ·  ")
                  : qsTr("Your own music on Navidrome (or another Subsonic server), Jellyfin or Plex, played as the original files.")
            color: Style.faint
            font.pixelSize: Style.fontSmall
            wrapMode: Text.Wrap
        }

        // ---- add a server ----
        ColumnLayout {
            visible: root.adding
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.maximumWidth: 560
            spacing: 10
            ComboBox {
                id: kindBox
                Layout.fillWidth: true
                model: root.kinds
                textRole: "label"
                focusPolicy: Qt.NoFocus
                Material.roundedScale: Style.radius
                Accessible.name: qsTr("Kind of server")
            }
            TextField {
                id: address
                Layout.fillWidth: true
                placeholderText: qsTr("Address, like %1").arg(root.kind.hint)
                selectByMouse: true
                Material.accent: Style.accent
                Material.roundedScale: Style.radius
                Accessible.name: qsTr("Server address")
            }
            TextField {
                id: user
                visible: root.kind.kind !== "plex"
                Layout.fillWidth: true
                placeholderText: root.kind.kind === "subsonic" ? qsTr("User (empty for an OpenSubsonic API key)") : qsTr("User")
                selectByMouse: true
                Material.accent: Style.accent
                Material.roundedScale: Style.radius
                Accessible.name: qsTr("User")
            }
            TextField {
                id: password
                visible: root.kind.kind !== "plex"
                Layout.fillWidth: true
                placeholderText: user.text.length === 0 && root.kind.kind === "subsonic" ? qsTr("API key") : qsTr("Password")
                echoMode: TextInput.Password
                Material.accent: Style.accent
                Material.roundedScale: Style.radius
                Accessible.name: qsTr("Password")
                Keys.onReturnPressed: connectButton.clicked()
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.kind.kind === "plex"
                      ? qsTr("Plex signs you in on plex.tv in your browser; CymtX only ever sees the token it gives back.")
                      : root.kind.kind === "jellyfin"
                        ? qsTr("The password is sent once to get a token, then forgotten.")
                        : qsTr("Kept only on this computer, readable only by you. Subsonic needs it to sign each request; it is never sent as is.")
                color: Style.faint
                font.pixelSize: Style.fontSmall
                wrapMode: Text.Wrap
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: address.text.trim().startsWith("http://")
                text: qsTr("Over http, what you send isn't encrypted on the way. Use https if the server offers it.")
                color: Style.muted
                font.pixelSize: Style.fontSmall
                wrapMode: Text.Wrap
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: servers.error.length > 0
                text: servers.error
                color: Style.danger
                font.pixelSize: Style.fontSmall
                wrapMode: Text.Wrap
            }
            RowLayout {
                spacing: 10
                AccentButton {
                    id: connectButton
                    text: servers.plexLink.length ? qsTr("Waiting for plex.tv…")
                          : root.kind.kind === "plex" ? qsTr("Sign in with Plex") : qsTr("Connect")
                    enabled: !servers.busy && address.text.trim().length > 0 && servers.plexLink.length === 0
                    onClicked: root.kind.kind === "plex" ? servers.addPlex(address.text)
                                                         : servers.add(root.kind.kind, address.text, user.text, password.text)
                }
                Button {
                    flat: true
                    visible: servers.plexLink.length > 0 || servers.list.length > 0
                    text: qsTr("Cancel")
                    onClicked: { servers.cancelPlex(); root.adding = servers.list.length === 0 }
                }
                PixelLoader { visible: servers.busy; count: 9; fraction: -1 }
            }
        }

        // ---- browse ----
        RowLayout {
            visible: !root.adding
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            spacing: 6
            Repeater {
                model: servers.list
                delegate: AbstractButton {
                    id: chip
                    required property var modelData
                    readonly property bool on: servers.current === modelData.id
                    implicitWidth: chipText.implicitWidth + 24
                    implicitHeight: 30
                    focusPolicy: Qt.NoFocus
                    onClicked: servers.current = modelData.id
                    Accessible.name: modelData.name
                    background: Rectangle {
                        radius: Style.small
                        color: chip.on ? Style.accentFill : chip.hovered ? Style.hover : Style.raised
                    }
                    contentItem: Text {
                        id: chipText
                        textFormat: Text.PlainText
                        text: chip.modelData.name
                        color: chip.on ? Style.accentInk : Style.muted
                        font.pixelSize: Style.fontSmall
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: { serverMenu.serverId = chip.modelData.id; serverMenu.popup() }
                    }
                }
            }
            IconButton {
                glyph: "add"
                tip: qsTr("Add a server")
                onClicked: root.adding = true
            }
            Item { Layout.fillWidth: true }
        }
        RowLayout {
            visible: !root.adding && !root.inAlbum
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.topMargin: 8
            spacing: 12
            TextField {
                id: search
                Layout.fillWidth: true
                placeholderText: qsTr("Search this server")
                selectByMouse: true
                selectionColor: Style.accentFill
                selectedTextColor: Style.accentInk
                Material.accent: Style.accent
                Material.roundedScale: Style.radius
                Accessible.name: qsTr("Search this server")
                onTextEdited: typing.restart()
                Keys.onEscapePressed: { text = ""; servers.loadAlbums(root.sort) }
                Keys.onDownPressed: list.forceActiveFocus()
            }
            ComboBox {
                Layout.preferredWidth: 180
                model: [qsTr("Newest"), qsTr("A to Z")]
                onActivated: i => { root.sort = i === 0 ? "newest" : "name"; servers.loadAlbums(root.sort) }
                focusPolicy: Qt.NoFocus
                Material.roundedScale: Style.radius
                Accessible.name: qsTr("Sort albums")
            }
        }
        RowLayout {
            visible: root.inAlbum && !root.adding
            Layout.leftMargin: 24
            spacing: 10
            AccentButton { text: qsTr("Play"); onClicked: { player.shuffle = false; servers.playSongs(servers.songs, 0) } }
            Button { flat: true; text: qsTr("Shuffle"); onClicked: servers.playAlbum(servers.album.id, true) }
            Button { flat: true; text: qsTr("Add to queue"); onClicked: servers.enqueueSongs(servers.songs) }
        }
        Text {
            textFormat: Text.PlainText
            visible: !root.adding && servers.error.length > 0
            Layout.leftMargin: 24
            Layout.fillWidth: true
            text: servers.error
            color: Style.danger
            font.pixelSize: Style.fontSmall
            wrapMode: Text.Wrap
        }

        ListView {
            id: list
            visible: !root.adding
            SmoothWheel { flickable: list }
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            focus: true
            model: root.rows
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: PixelScrollBar {}
            highlightMoveDuration: 0
            section.property: "section"
            section.delegate: Text {
                required property string section
                textFormat: Text.PlainText
                text: section
                leftPadding: 28
                topPadding: 14
                bottomPadding: 6
                color: Style.faint
                font.pixelSize: Style.fontSmall
                font.family: Style.mono
            }
            Keys.onReturnPressed: if (currentIndex >= 0) root.activate(root.rows[currentIndex])
            Keys.onEnterPressed: if (currentIndex >= 0) root.activate(root.rows[currentIndex])
            Keys.onUpPressed: currentIndex > 0 ? decrementCurrentIndex() : search.forceActiveFocus()
            // The next page of albums when the end comes into view.
            onAtYEndChanged: if (atYEnd && !root.inAlbum && search.text.length === 0 && !servers.busy
                                 && servers.albums.length > 0 && servers.albums.length % 60 === 0)
                                 servers.loadAlbums(root.sort, servers.albums.length)

            delegate: SourceRow {
                required property int index
                required property var modelData
                width: ListView.view.width
                title: modelData.title
                subtitle: modelData.kind === "album"
                          ? [modelData.artist, modelData.year > 0 ? String(modelData.year) : "",
                             modelData.count > 0 ? qsTr("%n songs", "", modelData.count) : ""]
                                .filter(t => t.length).join("  ·  ")
                          : [modelData.artist, root.inAlbum ? "" : modelData.album].filter(t => t.length).join("  ·  ")
                detail: modelData.kind === "song" && modelData.duration > 0 ? Style.clock(modelData.duration) : ""
                coverId: modelData.cover || ""
                playing: modelData.kind === "song" && player.currentPath === modelData.uri
                selected: ListView.isCurrentItem && list.activeFocus
                onPicked: { list.currentIndex = index; list.forceActiveFocus() }
                onActivated: root.activate(modelData)
                onMenuRequested: (x, y) => { itemMenu.row = modelData; itemMenu.popup() }
            }

            EmptyState {
                anchors.centerIn: parent
                visible: list.count === 0
                busy: servers.busy
                headline: servers.busy ? qsTr("Asking the server…") : qsTr("Nothing here")
                body: servers.busy ? "" : qsTr("Try another search.")
            }
        }
        Item { visible: root.adding; Layout.fillHeight: true }
    }

    Menu {
        id: itemMenu
        property var row: ({})
        MenuItem {
            text: qsTr("Play")
            onTriggered: itemMenu.row.kind === "album" ? servers.playAlbum(itemMenu.row.id, false) : root.activate(itemMenu.row)
        }
        MenuItem {
            text: qsTr("Add to queue")
            visible: itemMenu.row.kind === "song"
            height: visible ? implicitHeight : 0
            onTriggered: servers.enqueueSongs([itemMenu.row])
        }
    }
    Menu {
        id: serverMenu
        property string serverId: ""
        MenuItem { text: qsTr("Remove this server"); onTriggered: servers.remove(serverMenu.serverId) }
    }
}
