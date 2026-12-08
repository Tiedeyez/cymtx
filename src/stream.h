#pragma once

#include <QString>
#include <atomic>
#include <mutex>
#include <thread>

#include "ring.h"

// Where a track's audio comes from: a file, or (for radio, servers and
// podcasts) a loopback relay URL that ffmpeg reads over http on 127.0.0.1.
struct StreamSpec {
    QString input;
    bool network = false;  // input is a relay URL (src/relay.h)
    bool live = false;     // no end and no seeking (internet radio)
    double tempo = 1.0;    // playback speed; pitch is kept (ffmpeg atempo)
};

// One track being decoded. An ffmpeg process turns the file into 48 kHz
// stereo floats on a pipe, and a thread of its own copies them into a ring
// only while the ring has room. The pipe fills and ffmpeg waits, so a
// one-hour mixtape is never decoded into memory ahead of time.
class Stream {
public:
    static constexpr int SampleRate = 48000;
    static constexpr int Channels = 2;

    Stream(const QString &path, double startSeconds, const QString &ffmpeg = {});
    // `path` names the track for the player (a file, or a queue item such as
    // radio:...); `spec` says what ffmpeg reads.
    Stream(const QString &path, const StreamSpec &spec, double startSeconds, const QString &ffmpeg = {});
    ~Stream();

    Stream(const Stream &) = delete;
    Stream &operator=(const Stream &) = delete;

    void start();

    const QString &path() const { return m_path; }
    bool live() const { return m_spec.live; }
    double startSeconds() const { return m_start; }

    // Audio thread: copies up to `frames` stereo frames, returns how many.
    int read(float *out, int frames);
    // Seconds into the track of the next frame the audio thread will read.
    // At a changed speed, each frame played covers `tempo` frames of the song.
    double position() const {
        return m_start + double(m_consumed.load(std::memory_order_relaxed)) * m_spec.tempo / SampleRate;
    }

    // Enough is decoded to start without a gap (or the track is that short).
    bool ready() const;
    // ffmpeg is done and every frame has been read.
    bool drained() const { return m_eof.load() && m_ring.readable() < Channels; }
    bool failed() const { return m_failed.load(); }
    // ffmpeg has delivered the whole file (it may not all be read yet).
    bool decoded() const { return m_eof.load(); }
    QString error() const;
    // A stream that can't start (its source isn't reachable): failed at once.
    void failNow(const QString &message) { fail(message); }

private:
    void run();
    void fail(const QString &message);

    QString m_path;
    StreamSpec m_spec;
    double m_start;
    QString m_ffmpeg;
    Ring m_ring;
    std::thread m_thread;
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_eof{false};
    std::atomic<bool> m_failed{false};
    std::atomic<long long> m_consumed{0};
    std::atomic<int> m_pid{0};
    mutable std::mutex m_errorLock;
    QString m_error;
};
