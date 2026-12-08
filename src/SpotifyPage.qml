import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import CymtX

// Spotify through Soloist, Spotify's own player for Linux (Premium).
FocusScope {
    id: root
    property bool settingUp: !spotify.ready && !spotify.keyPending

    readonly property var rows: {
        const out = []
        if (spotify.tracks.length) {
            spotify.tracks.forEach((t, i) => out.push(Object.assign({ index: i, section: spotify.tracksTitle }, t)))
            return out
        }
        out.push({ kind: "liked", title: qsTr("Liked Songs"), section: qsTr("Your music") })
        for (const p of spotify.playlists) out.push(Object.assign({ kind: "playlist", section: qsTr("Playlists") }, p))
        for (const a of spotify.albums) out.push(Object.assign({ kind: "album", section: qsTr("Saved albums") }, a))
        return out
    }

    function activate(row) {
        if (row.kind === "liked") spotify.likedSongs()
        else if (row.kind === "playlist") spotify.openPlaylist(row.id, row.title)
        else if (row.kind === "album") spotify.openAlbum(row.id, row.title)
        else spotify.play(spotify.tracks, row.index)
    }

    Connections {
        target: spotify
        function onOpenLink(url) { Qt.openUrlExternally(url) }
    }
    onVisibleChanged: if (visible && spotify.signedIn && spotify.playlists.length === 0) spotify.loadLibrary()

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.margins: 24
            Layout.bottomMargin: 4
            spacing: 10
            IconButton {
                visible: spotify.tracks.length > 0 && !root.settingUp
                glyph: "back"
                tip: qsTr("Back")
                onClicked: spotify.closeList()
            }
            ScrambleText {
                Layout.fillWidth: true
                target: qsTr("Spotify")
                color: Style.text
                font.pixelSize: Style.fontTitle
                font.weight: Font.Bold
            }
            IconButton {
                visible: spotify.ready
                glyph: "more"
                tip: qsTr("More")
                onClicked: moreMenu.popup()
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.bottomMargin: 12
            text: qsTr("Spotify Premium, played by Soloist, Spotify's own player for Linux. Spotify's rules don't allow its music to be mixed or altered, so Blend, Drift, the equalizer and loudness levelling don't apply to it; CymtX only listens to draw the visuals.")
            color: Style.faint
            font.pixelSize: Style.fontSmall
            wrapMode: Text.Wrap
        }

        // ---- one-time setup ----
        ColumnLayout {
            visible: root.settingUp
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.maximumWidth: 620
            spacing: 10
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Spotify gives each person their own keys. Two minutes, once:\n1. Make a Soloist key on your Spotify for Developers dashboard.\n2. Make an app there for the Web API with the redirect URI %1, and copy its client ID.").arg("http://127.0.0.1:47853/callback")
                color: Style.muted
                font.pixelSize: Style.fontSmall
                wrapMode: Text.Wrap
            }
            RowLayout {
                spacing: 8
                Button { flat: true; text: qsTr("Open the Soloist dashboard"); onClicked: Qt.openUrlExternally("https://developer.spotify.com/dashboard/soloist") }
                Button { flat: true; text: qsTr("Open the app dashboard"); onClicked: Qt.openUrlExternally("https://developer.spotify.com/dashboard") }
            }
            TextField {
                id: clientField
                Layout.fillWidth: true
                placeholderText: qsTr("Client ID")
                text: spotify.clientId
                selectByMouse: true
                Material.accent: Style.accent
                Material.roundedScale: Style.radius
                Accessible.name: qsTr("Client ID")
            }
            TextField {
                id: keyField
                Layout.fillWidth: true
                placeholderText: qsTr("Soloist API key")
                echoMode: TextInput.Password
                Material.accent: Style.accent
                Material.roundedScale: Style.radius
                Accessible.name: qsTr("Soloist API key")
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Your keys stay on this computer and are only ever sent to Spotify. CymtX hands the Soloist key to Soloist once, privately, and doesn't keep it; it is never on a command line where other programs could see it.")
                color: Style.faint
                font.pixelSize: Style.fontSmall
                wrapMode: Text.Wrap
            }
            RowLayout {
                spacing: 10
                AccentButton {
                    text: qsTr("Save")
                    enabled: clientField.text.trim().length > 0 && keyField.text.trim().length > 0
                    onClicked: { spotify.setup(clientField.text, keyField.text); if (spotify.ready) { keyField.text = ""; root.settingUp = false } }
                }
                Button { flat: true; visible: spotify.ready; text: qsTr("Cancel"); onClicked: root.settingUp = false }
            }
        }

        // ---- the steps after the keys ----
        RowLayout {
            visible: !root.settingUp && (!spotify.installed || !spotify.signedIn || !spotify.connected)
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.bottomMargin: 6
            spacing: 8
            AccentButton { visible: !spotify.installed; text: qsTr("Download Soloist from Spotify"); enabled: !spotify.busy; onClicked: spotify.install() }
            Button { visible: spotify.installed && !spotify.connected; flat: true; text: qsTr("Pair with Spotify"); enabled: !spotify.busy; onClicked: spotify.pair() }
            Button { visible: !spotify.signedIn; flat: true; text: qsTr("Sign in to browse"); enabled: !spotify.busy; onClicked: spotify.signIn() }
            Button { visible: spotify.installed && !spotify.connected; flat: true; text: qsTr("Start the player"); onClicked: spotify.connectPlayer() }
            PixelLoader { visible: spotify.busy; count: 9; fraction: -1 }
        }
        Text {
            textFormat: Text.PlainText
            visible: !root.settingUp && (spotify.note.length > 0 || spotify.error.length > 0)
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.bottomMargin: 6
            text: spotify.error.length ? spotify.error : spotify.note
            color: spotify.error.length ? Style.danger : Style.muted
            font.pixelSize: Style.fontSmall
            wrapMode: Text.Wrap
        }

        // ---- browse ----
        TextField {
            id: search
            visible: !root.settingUp && spotify.signedIn
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.bottomMargin: 4
            placeholderText: qsTr("Search Spotify")
            selectByMouse: true
            selectionColor: Style.accentFill
            selectedTextColor: Style.accentInk
            Material.accent: Style.accent
            Material.roundedScale: Style.radius
            Accessible.name: qsTr("Search Spotify")
            Keys.onReturnPressed: spotify.search(text)
            Keys.onDownPressed: list.forceActiveFocus()
        }
        ListView {
            id: list
            visible: !root.settingUp && spotify.signedIn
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
            Keys.onUpPressed: currentIndex > 0 ? decrementCurrentIndex() : search.forceActiveFocus()
            delegate: SourceRow {
                required property int index
                required property var modelData
                width: ListView.view.width
                glyph: modelData.kind === "liked" ? "star" : ""
                title: modelData.title
                subtitle: modelData.kind === "track" ? [modelData.artist, modelData.album].filter(t => t.length).join("  ·  ")
                          : modelData.kind === "playlist" ? (modelData.count > 0 ? qsTr("%n songs", "", modelData.count) : "")
                          : modelData.artist || ""
                detail: modelData.kind === "track" && modelData.duration > 0 ? Style.clock(modelData.duration) : ""
                coverId: modelData.cover || ""
                playing: modelData.kind === "track" && player.currentPath === modelData.uri
                selected: ListView.isCurrentItem && list.activeFocus
                onPicked: { list.currentIndex = index; list.forceActiveFocus() }
                onActivated: root.activate(modelData)
            }
            EmptyState {
                anchors.centerIn: parent
                visible: list.count <= 1 && spotify.busy
                busy: true
                headline: qsTr("Asking Spotify…")
            }
        }
        Item { visible: root.settingUp || !spotify.signedIn; Layout.fillHeight: true }
    }

    Menu {
        id: moreMenu
        MenuItem { text: qsTr("Change the keys"); onTriggered: root.settingUp = true }
        MenuItem { text: qsTr("Download Soloist again"); onTriggered: spotify.install() }
        MenuItem { text: qsTr("Forget my Spotify keys"); onTriggered: spotify.forget() }
    }
}
