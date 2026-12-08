QT += core gui qml quick quickcontrols2 multimedia dbus concurrent network testlib
CONFIG += c++17 testcase link_pkgconfig
PKGCONFIG += taglib
LIBS += -pthread
TARGET = cymtx_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += ../src/ring.h ../src/dsp.h ../src/stream.h ../src/engine.h ../src/analysis.h ../src/library.h \
           ../src/player.h ../src/visual.h ../src/visualizers.h ../src/remote.h ../src/theme.h ../src/translator.h ../src/lyrics.h ../src/kaleidopilot.h ../src/sandplate.h ../src/headphones.h ../src/doctor.h ../src/playlists.h ../src/net.h ../src/relay.h ../src/sources.h ../src/radio.h ../src/podcasts.h ../src/servers.h ../src/follow.h ../src/capture.h ../src/websocket.h ../src/spotify.h ../src/phoneremote.h ../src/phoneaudio.h ../src/audiooutput.h ../src/listens.h ../src/recap.h
SOURCES += cymtx_tests.cpp ../src/stream.cpp ../src/engine.cpp ../src/analysis.cpp ../src/library.cpp \
           ../src/player.cpp ../src/visual.cpp ../src/visualizers.cpp ../src/remote.cpp ../src/theme.cpp ../src/translator.cpp ../src/lyrics.cpp ../src/kaleidopilot.cpp ../src/sandplate.cpp ../src/headphones.cpp ../src/doctor.cpp ../src/playlists.cpp ../src/net.cpp ../src/relay.cpp ../src/sources.cpp ../src/radio.cpp ../src/podcasts.cpp ../src/servers.cpp ../src/follow.cpp ../src/capture.cpp ../src/websocket.cpp ../src/spotify.cpp ../src/phoneremote.cpp ../src/phoneaudio.cpp ../src/audiooutput.cpp ../src/listens.cpp ../src/recap.cpp
RESOURCES += ../src/phone/phone.qrc
