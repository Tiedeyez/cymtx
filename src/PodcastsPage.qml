import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import CymtX

// Podcasts: your shows and their newest episodes, a search of Apple's
// podcast directory, and one show's episodes when it is opened.
FocusScope {
    id: root
    property string openShow: ""
    readonly property bool searching: search.text.length > 0 && !search.text.startsWith("http")
    readonly property var showInfo: openShow.length ? podcasts.show(openShow) : ({})

    function minutes(seconds) { return seconds > 0 ? qsTr("%n min", "", Math.max(1, Math.round(seconds / 60))) : "" }
    function day(date) { return date && !isNaN(date) ? date.toLocaleDateString(Qt.locale(translator.language), Locale.ShortFormat) : "" }

    readonly property var rows: {
        const out = []
        if (openShow.length) {
            const _ = podcasts.shows  // re-read when anything changes
            for (const e of podcasts.episodes(openShow)) out.push(Object.assign({ kind: "episode", section: qsTr("Episodes") }, e))
            return out
        }
        if (searching) {
            for (const r of podcasts.results) out.push(Object.assign({ kind: "result", section: qsTr("Found") }, r))
            return out
        }
        for (const s of podcasts.shows) out.push(Object.assign({ kind: "show", section: qsTr("Your shows") }, s))
        for (const e of podcasts.latest) out.push(Object.assign({ kind: "episode", section: qsTr("New episodes") }, e))
        return out
    }

    function activate(row) {
        if (row.kind === "show") { openShow = row.id; list.currentIndex = 0 }
        else if (row.kind === "result") podcasts.subscribe(row.feed)
        else podcasts.play(row.key)
    }

    Timer { id: typing; interval: 450; onTriggered: if (root.searching) podcasts.search(search.text) }
    Keys.onEscapePressed: if (openShow.length) openShow = ""

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.margins: 24
            Layout.bottomMargin: 4
            spacing: 10
            IconButton {
                visible: root.openShow.length > 0
                glyph: "back"
                tip: qsTr("Back to your shows (Esc)")
                onClicked: root.openShow = ""
            }
            ScrambleText {
                Layout.fillWidth: true
                target: root.openShow.length ? (root.showInfo.title || "") : qsTr("Podcasts")
                color: Style.text
                font.pixelSize: Style.fontTitle
                font.weight: Font.Bold
            }
            IconButton {
                visible: root.openShow.length > 0
                glyph: "history"
                tip: qsTr("Look for new episodes")
                onClicked: podcasts.refresh(true)
            }
            IconButton {
                visible: root.openShow.length > 0
                glyph: "delete"
                tip: qsTr("Unsubscribe")
                onClicked: { podcasts.unsubscribe(root.openShow); root.openShow = "" }
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.bottomMargin: 12
            text: root.openShow.length ? (root.showInfo.summary || "")
                                       : qsTr("Shows from Apple's podcast directory, or any feed address. An episode carries on where you left it.")
            color: Style.faint
            font.pixelSize: Style.fontSmall
            wrapMode: Text.Wrap
            maximumLineCount: 4
            elide: Text.ElideRight
        }
        TextField {
            id: search
            visible: root.openShow.length === 0
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.bottomMargin: 8
            placeholderText: qsTr("Search podcasts, or paste a feed address")
            selectByMouse: true
            selectionColor: Style.accentFill
            selectedTextColor: Style.accentInk
            Material.accent: Style.accent
            Material.roundedScale: Style.radius
            Accessible.name: qsTr("Search podcasts")
            onTextEdited: typing.restart()
            Keys.onReturnPressed: {
                typing.stop()
                if (text.startsWith("http")) { podcasts.subscribe(text); text = "" }
                else podcasts.search(text)
            }
            Keys.onEscapePressed: text = ""
            Keys.onDownPressed: list.forceActiveFocus()
        }
        Text {
            textFormat: Text.PlainText
            Layout.leftMargin: 24
            Layout.fillWidth: true
            visible: podcasts.error.length > 0
            text: podcasts.error
            color: Style.danger
            font.pixelSize: Style.fontSmall
            wrapMode: Text.Wrap
        }

        ListView {
            id: list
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

            delegate: SourceRow {
                required property int index
                required property var modelData
                width: ListView.view.width
                opacity: modelData.kind === "episode" && modelData.played ? 0.55 : 1
                title: modelData.title
                subtitle: modelData.kind === "show"
                          ? [modelData.author, qsTr("%n new", "", modelData.unplayed)].filter(t => t.length).join("  ·  ")
                          : modelData.kind === "result"
                            ? [modelData.author, modelData.genre, qsTr("%n episodes", "", modelData.count)].filter(t => t.length).join("  ·  ")
                            : [root.openShow.length ? "" : modelData.show, root.day(modelData.published)].filter(t => t.length).join("  ·  ")
                detail: modelData.kind === "episode"
                        ? (modelData.heard > 10 && !modelData.played
                           ? qsTr("%1 left").arg(root.minutes(modelData.duration - modelData.heard)) : root.minutes(modelData.duration))
                        : ""
                coverId: modelData.cover || ""
                progress: modelData.kind === "episode" && !modelData.played ? modelData.progress : -1
                starred: modelData.kind === "result" ? (podcasts.shows.length >= 0 && podcasts.subscribed(modelData.feed) ? 1 : 0) : -1
                playing: modelData.kind === "episode" && player.currentPath === modelData.key
                selected: ListView.isCurrentItem && list.activeFocus
                onPicked: { list.currentIndex = index; list.forceActiveFocus() }
                onActivated: root.activate(modelData)
                onStarToggled: podcasts.subscribe(modelData.feed)
                onMenuRequested: (x, y) => { if (modelData.kind === "episode") { menu.episode = modelData; menu.popup() } }
            }

            EmptyState {
                anchors.centerIn: parent
                visible: list.count === 0
                busy: podcasts.busy
                headline: podcasts.busy ? qsTr("Looking…") : root.searching ? qsTr("Nothing matched") : qsTr("No podcasts yet")
                body: podcasts.busy ? "" : root.searching ? qsTr("Try other words, or paste the show's feed address.")
                                                          : qsTr("Search above, then press the star to subscribe.")
            }
        }
    }

    Menu {
        id: menu
        property var episode: ({})
        MenuItem { text: qsTr("Play"); onTriggered: podcasts.play(menu.episode.key) }
        MenuItem { text: qsTr("Add to queue"); onTriggered: podcasts.enqueue(menu.episode.key) }
        MenuItem {
            text: menu.episode.played ? qsTr("Mark as not heard") : qsTr("Mark as heard")
            onTriggered: podcasts.markPlayed(menu.episode.key, !menu.episode.played)
        }
    }
}
