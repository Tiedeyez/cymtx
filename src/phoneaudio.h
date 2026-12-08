#pragma once

#include <QByteArray>
#include <QString>
#include <QThread>
#include <atomic>

class Engine;

// CymtX playing on the phone: the engine's finished mix (crossfades, EQ,
// headphone correction, the volume knob and the limiter, the same sound the
// speakers would get) rendered in real time on its own thread instead of by
// the sound card, encoded to MP3 by ffmpeg and handed to the phone remote,
// which streams it to the phone page. Only one of this and the sound card
// ever renders the engine: AudioOutput stops one before starting the other.
class PhoneAudio : public QThread {
    Q_OBJECT
public:
    explicit PhoneAudio(Engine *engine, QObject *parent = nullptr);
    ~PhoneAudio() override;

    // 256 kbit/s stereo MP3 at 48 kHz: plays everywhere, Safari included,
    // and is about 2 MB a minute over the tailnet.
    static constexpr int Bitrate = 256;

    // GUI thread. end() returns once the engine is no longer rendered here.
    void begin();
    void end();

signals:
    // A piece of the MP3 stream (queued to the GUI thread).
    void chunk(const QByteArray &mp3);
    void failed(const QString &why);

protected:
    void run() override;

private:
    Engine *m_engine;
};
