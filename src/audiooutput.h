#pragma once

#include <QAudioFormat>
#include <QJsonObject>
#include <QVariantList>
#include <QMediaDevices>
#include <QObject>
#include <memory>
#include <vector>

class Engine;
class PhoneAudio;
class QAudioSink;

// Feeds the engine to the default audio output. Qt calls back on its own
// realtime audio thread with a buffer to fill, and the engine renders straight
// into it: nothing on the GUI thread can delay a block. Follows the default
// output when it changes (headphones in or out) and reports a missing or
// failed device instead of going quiet.
class AudioOutput : public QObject {
    Q_OBJECT
    // Every output: {id, name, default}. "" in `chosen` follows the system's
    // default; a chosen output that is unplugged falls back to the default
    // and comes back when it does.
    Q_PROPERTY(QVariantList outputs READ outputs NOTIFY outputsChanged)
    Q_PROPERTY(QString chosen READ chosen NOTIFY outputsChanged)
    Q_PROPERTY(QString current READ current NOTIFY outputsChanged)
    // Playing on the phone remote instead of this computer.
    Q_PROPERTY(bool onPhone READ onPhone NOTIFY outputsChanged)

public:
    explicit AudioOutput(Engine *engine, const QString &stateDirectory = {}, QObject *parent = nullptr);
    ~AudioOutput() override;

    QString problem() const { return m_problem; }
    void start();
    QVariantList outputs() const;
    QString chosen() const { return m_chosen; }
    QString current() const { return m_current; }
    // An output's id, or "" for the system default. Remembered.
    Q_INVOKABLE void choose(const QString &id);
    // The phone remote's id among the outputs. Listed while the phone
    // remote is on; never remembered, so CymtX always starts on the computer.
    static constexpr const char *Phone = "cymtx:phone";
    bool onPhone() const { return m_chosen == QLatin1String(Phone) && m_phoneAvailable; }
    // The phone remote is on (or off: playing there falls back to here).
    void setPhoneAvailable(bool on);
    // Back to this computer, on the output it played on before.
    Q_INVOKABLE void chooseComputer() { choose(m_computer); }
    // `cymtx output [number|name|default|phone]`.
    QJsonObject command(const QStringList &args);

    // The frames per callback PipeWire is asked for, about 21 ms: a player
    // needs no drum-pad latency, and longer periods save battery.
    static constexpr int PeriodFrames = 1024;

signals:
    void problemChanged();
    void outputsChanged();
    // The output now playing, by its name ("WH-1000XM4", "Built-in Audio
    // Analog Stereo"); for the headphone check.
    void deviceChanged(const QString &name);
    // A piece of the phone stream (MP3), while playing on the phone.
    void phoneChunk(const QByteArray &mp3);

private:
    void setProblem(const QString &problem);
    void stopAll();

    Engine *m_engine;
    QMediaDevices m_devices;
    std::unique_ptr<QAudioSink> m_sink;
    PhoneAudio *m_phone = nullptr;
    bool m_phoneAvailable = false;
    // The computer output chosen before switching to the phone.
    QString m_computer;
    // Scratch for 16-bit devices, sized once so the callback never allocates.
    std::vector<float> m_scratch;
    QString m_problem;
    QString m_chosen, m_current, m_file;
};
