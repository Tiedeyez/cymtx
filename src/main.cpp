// CymtX: a music player for Omarchy. Your library, mixed like a DJ would.

#include <QCoreApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <qpa/qwindowsysteminterface.h>
#include <QJsonArray>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickItemGrabResult>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QQmlComponent>
#include <QUrl>
#include <cstdio>

#include "agent.h"
#include "doctor.h"
#include "headphones.h"
#include "kaleidopilot.h"
#include "pointer.h"
#include "analysis.h"
#include "audiooutput.h"
#include "cli.h"
#include "library.h"
#include "lyrics.h"
#include "player.h"
#include "sources.h"
#include "radio.h"
#include "podcasts.h"
#include "servers.h"
#include "follow.h"
#include "spotify.h"
#include "phoneremote.h"
#include "listens.h"
#include "recap.h"
#include "playlists.h"
#include "remote.h"
#include "sandplate.h"
#include "safety.h"
#include "stream.h"
#include "theme.h"
#include "translator.h"
#include "visual.h"
#include "visualizers.h"

static constexpr const char *Version = "1.3.0";

int main(int argc, char *argv[]) {
    // CymtX was Halo: the first start takes over what Halo kept, then clears
    // away what still carries the old name (its folders and its agent skill).
    Safety::adoptOldFolders(Safety::ownRoots());
    Safety::retireOldFolders(Safety::ownRoots());
    if (Safety::retireOldSkill(QDir::homePath()))
        Cli::installSkill();
    // Before anything is written: CymtX's files are private to you.
    Safety::makePrivate(Safety::ownFolders());
    QStringList arguments;
    for (int i = 0; i < argc; ++i)
        arguments << QString::fromLocal8Bit(argv[i]);

    // Commands need no display, so an agent can run them over SSH.
    if (Cli::isCommand(arguments)) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        QCoreApplication app(argc, argv);
        app.setApplicationName("cymtx");
        app.setApplicationVersion(Version);
        return Cli::run(arguments);
    }

    // "cymtx open a.flac", "cymtx a.flac" (the launcher's %F), or nothing.
    QStringList files = arguments.mid(1);
    if (!files.isEmpty() && files.first() == "open")
        files.removeFirst();
    for (QString &f : files) {
        if (f.startsWith("file://"))
            f = QUrl(f).toLocalFile();
        f = QFileInfo(f).absoluteFilePath();
    }

    // A player needs no low latency; ask PipeWire for ~21 ms periods unless
    // the environment says otherwise.
    if (qEnvironmentVariableIsEmpty("PIPEWIRE_LATENCY"))
        qputenv("PIPEWIRE_LATENCY", QByteArray::number(AudioOutput::PeriodFrames) + "/" +
                                        QByteArray::number(Stream::SampleRate));

    QGuiApplication app(argc, argv);
    app.setApplicationName("cymtx");
    app.setApplicationVersion(Version);
    app.setDesktopFileName("cymtx");
    app.setWindowIcon(QIcon::fromTheme("cymtx"));
    QQuickStyle::setStyle("Material");

    // One CymtX at a time: a second launch (a song double-clicked in the file
    // manager while CymtX plays) hands its files to the first and exits,
    // before it reads the library or the saved queue, so it is quick and
    // never writes over the running CymtX's state.
    auto handOver = [&files] {
        QJsonArray list;
        for (const QString &f : files)
            list.append(f);
        // Generous: the request is queued even if that CymtX is busy.
        Remote::send({{"cmd", "open"}, {"args", list}}, nullptr, 8000);
    };
    if (Remote::running()) {
        handOver();
        return 0;
    }

    Translator translator;
    app.installTranslator(&translator);
    // CYMTX_THEME_DIR points CymtX at one theme's folder (one with a
    // colors.toml), to check how it looks without switching Omarchy to it.
    Theme theme(qEnvironmentVariable("CYMTX_THEME_DIR"));
    // Before the library and player: they describe radio, server songs
    // and podcasts through it, and the player listens for live titles.
    Sources sources;
    Library library;
    Analyzer analyzer;
    Player player(&library, &analyzer);
    Remote remote(&player);
    Playlists playlists(&library, &analyzer);
    remote.setPlaylists(&playlists);
    QObject::connect(&playlists, &Playlists::message, &player, &Player::message);
    // Lyrics follow the song: a new song looks them up, every position
    // update moves the line being sung.
    Radio radio(&sources, &player);
    Podcasts podcasts(&sources, &player);
    Servers servers(&sources, &player);
    Follow follow(&player);
    Spotify spotify(&player);
    // The listening history (on this computer only) and the recaps made from it.
    ListenLog listens;
    listens.follow(&player, [&radio](Listen &l) {
        if (l.kind == "radio")
            l.country = radio.known(l.path.mid(6)).value("country").toString();
    });
    Recap recap(&listens);
    QObject::connect(&recap, &Recap::ready, &player, &Player::message);
    PhoneRemote phone(&player);
    phone.setSources(&playlists, &radio, &podcasts, &theme);
    phone.setRecap(&recap);
    QObject::connect(&servers, &Servers::message, &player, &Player::message);
    QObject::connect(&podcasts, &Podcasts::message, &player, &Player::message);
    LyricsService lyrics;
    remote.setLyrics(&lyrics);
    remote.addCommand("radio", [&radio](const QStringList &args) { return radio.command(args); });
    remote.addCommand("podcast", [&podcasts](const QStringList &args) { return podcasts.command(args); });
    remote.addCommand("follow", [&follow](const QStringList &args) { return follow.command(args); });
    remote.addCommand("phone", [&phone](const QStringList &args) { return phone.command(args); });
    remote.addCommand("recap", [&recap](const QStringList &args) { return recap.command(args); });
    remote.addCommand("spotify", [&spotify](QStringList args) {
        if (args.size() >= 2 && args[args.size() - 2] == "--secret") {
            const QString key = args.takeLast();
            args.removeLast();
            args.append(key);  // setup <client id> <key>
        }
        return spotify.command(args);
    });
    remote.addCommand("server", [&servers](QStringList args) {
        // A password or token arrives as the last two arguments, from the
        // CLI's standard input, never from its command line.
        QString secret;
        if (args.size() >= 2 && args[args.size() - 2] == "--secret") {
            secret = args.takeLast();
            args.removeLast();
        }
        return servers.command(args, secret);
    });
    auto loadLyrics = [&] {
        lyrics.load(player.shownPath(), player.shownTitle(), player.shownArtist(), player.shownAlbum(), player.shownDuration());
    };
    QObject::connect(&player, &Player::currentChanged, &lyrics, loadLyrics);
    // A station's clock starts when you tune in, not when the song did, so
    // its lyrics are shown without following along.
    QObject::connect(&player, &Player::positionChanged, &lyrics, [&] {
        if (!player.live())
            lyrics.follow(player.shownPosition());
    });
    QObject::connect(&player, &Player::seeked, &lyrics, [&](double seconds) { lyrics.follow(seconds); });

    // Two launched at the same moment: the one that lost the race hands over
    // too, and leaves the saved state alone.
    if (!remote.listen()) {
        player.forgetState();
        handOver();
        return 0;
    }

    library.loadCache();
    library.rescan();
    // The background sweep starts once the scan has settled.
    QObject::connect(&library, &Library::scanningChanged, &analyzer, [&] {
        if (library.scanning())
            return;
        QStringList paths;
        for (const Track &t : library.tracks())
            paths << t.path;
        analyzer.enqueue(paths);
    });

    AudioOutput audio(&player.engine());
    Headphones headphones(&player.engine());
    QObject::connect(&audio, &AudioOutput::deviceChanged, &headphones, &Headphones::outputChanged);
    QObject::connect(&audio, &AudioOutput::problemChanged, &player, [&] { player.setAudioProblem(audio.problem()); });
    phone.setAudio(&audio);
    audio.start();
    player.setAudioProblem(audio.problem().isEmpty() ? remote.error() : audio.problem());
    remote.addCommand("output", [&audio](const QStringList &args) { return audio.command(args); });
    remote.addCommand("mono", [&player](const QStringList &args) {
        if (args.value(0) != "on" && args.value(0) != "off")
            return QJsonObject{{"ok", false}, {"error", "mono takes on or off"}};
        player.setMono(args[0] == "on");
        return QJsonObject{{"ok", true}, {"lines", QJsonArray{player.mono() ? "Mono." : "Stereo."}}};
    });
    remote.addCommand("speed", [&player](const QStringList &args) {
        bool number = false;
        const double speed = args.value(0).toDouble(&number);
        if (!number || speed < 0.5 || speed > 2.0)
            return QJsonObject{{"ok", false}, {"error", "speed takes 0.5 to 2 (1 is normal)"}};
        player.setSpeed(speed);
        return QJsonObject{{"ok", true}, {"lines", QJsonArray{QString("Speed %1x.").arg(player.speed())}}};
    });

    if (Safety::systemTool("ffmpeg").isEmpty())
        player.setAudioProblem(QCoreApplication::translate("main", "ffmpeg isn't installed. Install it with: omarchy-pkg-add ffmpeg"));

    Spectrum spectrum(&player.engine());
    phone.setSpectrum(&spectrum);
    qmlRegisterType<HaloView>("CymtX", 1, 0, "HaloView");
    qmlRegisterType<KaleidoPilot>("CymtX", 1, 0, "KaleidoPilot");
    qmlRegisterType<SandPlate>("CymtX", 1, 0, "SandPlate");
    qmlRegisterType<PixelVisual>("CymtX", 1, 0, "PixelVisual");
    qmlRegisterSingletonType(QUrl("qrc:/Style.qml"), "CymtX", 1, 0, "Style");
    qmlRegisterSingletonType(QUrl("qrc:/Secrets.qml"), "CymtX", 1, 0, "Secrets");
    qmlRegisterSingletonType(QUrl("qrc:/PlaylistUi.qml"), "CymtX", 1, 0, "PlaylistUi");
    qmlRegisterUncreatableType<QueueModel>("CymtX", 1, 0, "QueueModel", "from player");
    qmlRegisterUncreatableType<MomentModel>("CymtX", 1, 0, "MomentModel", "from player");

    AlbumModel albums(&library);
    TrackModel tracks(&library);
    TrackModel albumTracks(&library);
    albumTracks.setMode(TrackModel::AlbumTracks);

    QQmlApplicationEngine engine;
    engine.addImageProvider("cover", new CoverProvider);
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    auto *context = engine.rootContext();
    context->setContextProperty("translator", &translator);
    context->setContextProperty("theme", &theme);
    context->setContextProperty("library", &library);
    context->setContextProperty("player", &player);
    // CYMTX_PERF=1: the library maps log their build and frame times (QA).
    context->setContextProperty("perfLog", qEnvironmentVariableIsSet("CYMTX_PERF"));
    context->setContextProperty("radio", &radio);
    context->setContextProperty("podcasts", &podcasts);
    context->setContextProperty("servers", &servers);
    context->setContextProperty("follow", &follow);
    context->setContextProperty("spotify", &spotify);
    context->setContextProperty("phone", &phone);
    context->setContextProperty("listens", &listens);
    context->setContextProperty("recap", &recap);
    context->setContextProperty("audio", &audio);
    context->setContextProperty("lyrics", &lyrics);
    context->setContextProperty("headphones", &headphones);
    LibraryDoctor doctor(&library);
    context->setContextProperty("doctor", &doctor);
    AgentLauncher agent;
    context->setContextProperty("agent", &agent);
    qmlRegisterUncreatableType<LyricsService>("CymtX", 1, 0, "Lyrics", "from main");
    context->setContextProperty("spectrumSource", &spectrum);
    context->setContextProperty("albums", &albums);
    context->setContextProperty("tracks", &tracks);
    context->setContextProperty("albumTracks", &albumTracks);
    PlaylistTrackModel playlistTracks(&playlists, &library);
    context->setContextProperty("playlists", &playlists);
    context->setContextProperty("playlistTracks", &playlistTracks);
    PointerWatch pointer;
    context->setContextProperty("pointer", &pointer);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty()) {
        QQmlComponent check(&engine, QUrl("qrc:/Main.qml"));
        fprintf(stderr, "cymtx: the interface didn't load:\n%s\n", qPrintable(check.errorString()));
        return 1;
    }
    engine.rootObjects().first()->installEventFilter(&pointer);

    // MPRIS Raise and a second launch bring the window forward. Wayland
    // doesn't let an app raise itself, so ask Hyprland when it's there.
    QObject::connect(&remote, &Remote::raiseRequested, &app, [&] {
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first())) {
            window->show();
            window->raise();
            window->requestActivate();
        }
        if (!qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE"))
            QProcess::startDetached(Safety::systemTool("hyprctl"), {"dispatch", "hl.dsp.focus({ window = \"class:cymtx\" })"});
    });

    QObject::connect(&remote, &Remote::grabRequested, &app, [&](const QString &path) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window)
            return;
        // A window that isn't on screen (a QA copy on a hidden workspace)
        // grabs only part of itself; rendering the content item offscreen
        // gets the whole frame at the window's size.
        if (window->isExposed()) {
            window->grabWindow().save(path);
            return;
        }
        QSharedPointer<QQuickItemGrabResult> grab = window->contentItem()->grabToImage(window->size());
        if (grab)
            QObject::connect(grab.data(), &QQuickItemGrabResult::ready, &app, [grab, path] { grab->image().save(path); });
    });
    QObject::connect(&remote, &Remote::uiRequested, &app, [&](const QString &name, const QString &value) {
        static const QStringList allowed{"view", "nowPlaying", "helpVisible", "width", "height", "siege", "dialog"};
        // For QA harnesses only, and only when CymtX was started with
        // CYMTX_QA set: drive the pointer ("move x y", "press x y",
        // "release x y", "wheel x y delta") to test the maps' handling.
        if (name == "pointer" && qEnvironmentVariableIsSet("CYMTX_QA")) {
            auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            const QStringList p = value.split(' ', Qt::SkipEmptyParts);
            if (!window || p.size() < 3)
                return;
            // Through the window system, as a real mouse would come, so
            // the press and drag history Qt Quick's handlers use is kept.
            static Qt::MouseButtons held = Qt::NoButton;
            const QPointF at(p[1].toDouble(), p[2].toDouble());
            const QPointF global = window->mapToGlobal(at);
            if (p[0] == "wheel") {
                QWindowSystemInterface::handleWheelEvent(
                    window, at, global, QPoint(), QPoint(0, p.value(3).toInt()));
                return;
            }
            QEvent::Type type = QEvent::MouseMove;
            Qt::MouseButton button = Qt::NoButton;
            if (p[0] == "press") {
                type = QEvent::MouseButtonPress;
                button = Qt::LeftButton;
                held = Qt::LeftButton;
            } else if (p[0] == "release") {
                type = QEvent::MouseButtonRelease;
                button = Qt::LeftButton;
                held = Qt::NoButton;
            }
            QWindowSystemInterface::handleMouseEvent<QWindowSystemInterface::SynchronousDelivery>(
                window, at, global, held, button, type);
            return;
        }
        if (!allowed.contains(name))
            return;
        if (name == "siege") {
            if (QObject *secrets = engine.singletonInstance<QObject *>("CymtX", "Secrets"))
                secrets->setProperty("siege", value == "true");
            return;
        }
        QObject *root = engine.rootObjects().first();
        // For QA harnesses: open a playlist dialog (smart, new, rename).
        if (name == "dialog") {
            QMetaObject::invokeMethod(root, "openDialog", Q_ARG(QVariant, value));
            return;
        }
        if (name == "view")
            QMetaObject::invokeMethod(root, "show", Q_ARG(QVariant, value.toInt()));
        else if (name == "nowPlaying" || name == "helpVisible")
            root->setProperty(name.toLatin1().constData(), value == "true");
        else
            root->setProperty(name.toLatin1().constData(), value.toInt());
    });

    if (!files.isEmpty()) {
        QJsonArray list;
        for (const QString &f : files)
            list.append(f);
        remote.handle({{"cmd", "open"}, {"args", list}});
    }

    const int code = app.exec();
    player.flush();
    library.flush();
    analyzer.flush();
    return code;
}
