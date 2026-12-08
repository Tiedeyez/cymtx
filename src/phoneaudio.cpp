#include "phoneaudio.h"

#include <QElapsedTimer>
#include <QProcess>
#include <QTimer>
#include <algorithm>
#include <vector>

#include "engine.h"
#include "safety.h"
#include "stream.h"

PhoneAudio::PhoneAudio(Engine *engine, QObject *parent) : QThread(parent), m_engine(engine) {}

PhoneAudio::~PhoneAudio() { end(); }

void PhoneAudio::begin() {
    if (!isRunning())
        start(QThread::TimeCriticalPriority);
}

void PhoneAudio::end() {
    if (!isRunning())
        return;
    // quit() is lost if the thread hasn't reached its event loop yet (a
    // switch straight back), so keep asking until it has stopped.
    do
        quit();
    while (!wait(20));
}

void PhoneAudio::run() {
    const QString ffmpeg = Safety::systemTool("ffmpeg");
    if (ffmpeg.isEmpty()) {
        emit failed(tr("ffmpeg is missing, so CymtX can't play on the phone."));
        return;
    }
    QProcess encoder;
    // Raw floats in, MP3 out: no files, no network, no metadata.
    encoder.start(ffmpeg, {"-hide_banner", "-loglevel", "error", "-nostdin", "-f", "f32le", "-ar",
                           QString::number(Stream::SampleRate), "-ac", "2", "-i", "pipe:0", "-map_metadata", "-1",
                           "-c:a", "libmp3lame", "-b:a", QString::number(Bitrate) + "k", "-write_xing", "0",
                           "-id3v2_version", "0", "-flush_packets", "1", "-f", "mp3", "pipe:1"});
    if (!encoder.waitForStarted(5000)) {
        emit failed(tr("ffmpeg didn't start, so CymtX can't play on the phone."));
        return;
    }
    connect(&encoder, &QProcess::readyReadStandardOutput, &encoder, [this, &encoder] {
        const QByteArray out = encoder.readAllStandardOutput();
        if (!out.isEmpty())
            emit chunk(out);
    });
    connect(&encoder, &QProcess::finished, &encoder, [this] {
        emit failed(tr("The phone stream's encoder stopped."));
        quit();
    });

    // The sound card's clock is gone, so this thread keeps time: every few
    // milliseconds it renders exactly the frames the wall clock says are due.
    constexpr int Block = 1024;
    std::vector<float> buffer(size_t(Block) * 2);
    QElapsedTimer clock;
    clock.start();
    qint64 rendered = 0;
    QTimer tick;
    tick.setTimerType(Qt::PreciseTimer);
    connect(&tick, &QTimer::timeout, &encoder, [&] {
        const qint64 due = clock.nsecsElapsed() / 1000 * Stream::SampleRate / 1000000;
        // Starved for half a second (a suspended laptop, a stalled system):
        // carry on from now instead of rushing to catch up.
        if (due - rendered > Stream::SampleRate / 2)
            rendered = due - Block;
        // ffmpeg not keeping up: drop, never pile up memory.
        const bool backed = encoder.bytesToWrite() > (1 << 20);
        while (due - rendered >= 256) {
            const int frames = int(std::min<qint64>(Block, due - rendered));
            m_engine->render(buffer.data(), frames);
            if (!backed)
                encoder.write(reinterpret_cast<const char *>(buffer.data()), qint64(frames) * 2 * sizeof(float));
            rendered += frames;
        }
    });
    tick.start(5);

    exec();
    tick.stop();
    encoder.disconnect();
    encoder.closeWriteChannel();
    if (!encoder.waitForFinished(500)) {
        encoder.kill();
        encoder.waitForFinished(1000);
    }
}
