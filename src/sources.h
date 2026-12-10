#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <functional>
#include "library.h"
#include "net.h"
#include "relay.h"
#include "stream.h"

// Music that isn't a file under the music folders: internet radio, songs on
// a media server, podcast episodes. Each lives in the queue as a URI whose
// scheme says where it comes from:
//
//   radio:<station uuid>          internet radio (src/radio.h)
//   sub:<server>:<song id>        Navidrome or another OpenSubsonic server
//   jf:<server>:<item id>         Jellyfin
//   plex:<server>:<rating key>    Plex
//   pod:<feed>:<episode>          a podcast episode (src/podcasts.h)
//
// Sources keeps what is known about each one (title, artist, cover, length)
// so a queue restored after a restart still reads right, and asks the
// provider that owns a scheme how to play it. Playback goes through the
// relay (src/relay.h); nothing here hands a server address to ffmpeg.
class Sources : public QObject {
    Q_OBJECT
public:
    explicit Sources(const QString &stateDirectory = {}, QObject *parent = nullptr);
    ~Sources() override;

    // The one CymtX uses (null in a process that made none, like most tests).
    static Sources *instance();

    static const QStringList &schemes();
    static bool isRemote(const QString &path);
    static QString scheme(const QString &uri);

    struct Provider {
        // Where the audio is, with any headers it needs. `live` for radio.
        std::function<bool(const QString &uri, RelayTarget &target, bool &live, QString &error)> resolve;
        // Headers a cover request needs (a token), if any.
        std::function<Net::Headers(const QString &uri)> coverHeaders;
        // A cover address with its credentials added, for servers that only
        // take them in the query (Subsonic). Only the unsigned address is
        // ever saved; the signed one lives in memory for the fetch.
        std::function<QUrl(const QUrl &cover)> signCover;
        // Its addresses come from a public listing or feed (radio, podcasts),
        // not a server the user typed in: audio and covers must be on a
        // Net::publicHost().
        bool publicOnly = false;
    };
    void setProvider(const QString &scheme, Provider provider);

    // What a provider found out about an item, kept for describe().
    void remember(const QString &uri, Track track, const QString &coverUrl = {}, bool live = false);
    bool known(const QString &uri) const { return m_items.contains(uri); }
    bool describe(const QString &uri, Track &out) const;
    bool live(const QString &uri) const;

    // Ready-to-play input for ffmpeg, or false with `error` filled.
    bool open(const QString &uri, StreamSpec &out, QString &error);

    // The cover id (an "albumId" for CoverArt and image://cover) of a cover
    // URL, registered with Covers so it can be fetched and cached.
    QString coverFor(const QString &uri, const QString &coverUrl);

    // A radio station's current song, as its stream says it (ICY).
    QString liveTitle(const QString &uri) const { return m_liveTitles.value(uri); }

    static constexpr int MaxItems = 5000;

signals:
    void liveTitleChanged(const QString &uri);

private:
    struct Item {
        Track track;
        QString coverUrl;
        bool live = false;
        qint64 seen = 0;
    };
    void scheduleSave();
    void save();
    void load();

    QString m_file;
    QHash<QString, Item> m_items;
    QHash<QString, Provider> m_providers;
    QHash<QString, QString> m_liveTitles;
    QTimer m_saveTimer;
};
