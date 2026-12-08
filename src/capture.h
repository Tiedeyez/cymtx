#pragma once

#include <QString>
#include <atomic>
#include <thread>

class Ring;

// Listens to one app's sound (or to everything an output plays) through
// PipeWire, only to draw it: pw-record writes 48 kHz float stereo to a pipe,
// and a thread folds it to mono into the visual tap. Nothing is kept,
// played again or sent anywhere.
//
// The target is always named (a stream's serial, or an output for its
// monitor) and PipeWire is told never to fall back to another node, so a
// target that goes away ends the capture instead of opening the microphone.
class Capture {
public:
    // `target`: a node's object.serial (digits) or node.name. `monitor`:
    // capture what that output plays rather than a stream.
    Capture(Ring *tap, QString target, bool monitor);
    ~Capture();
    Capture(const Capture &) = delete;
    Capture &operator=(const Capture &) = delete;

    void start();
    // pw-record exited (the stream ended, or the target was never there).
    bool ended() const { return m_ended.load(); }
    // Frames heard so far, and the loudest recent sample (0..1).
    long long frames() const { return m_frames.load(); }
    float level() const { return m_level.load(); }
    const QString &target() const { return m_target; }

    static bool validTarget(const QString &target);

private:
    void run();
    Ring *m_tap;
    QString m_target;
    bool m_monitor;
    std::thread m_thread;
    std::atomic<bool> m_stop{false}, m_ended{false};
    std::atomic<int> m_pid{0};
    std::atomic<long long> m_frames{0};
    std::atomic<float> m_level{0};
};
