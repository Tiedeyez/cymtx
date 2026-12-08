#pragma once

#include <QAudioFormat>
#include <QJsonObject>
#include <QVariantList>
#include <QMediaDevices>
#include <QObject>
#include <memory>
#include <vector>

class Engine;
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
    // `cymtx output [number|name|default]`.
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

private:
    void setProblem(const QString &problem);

    Engine *m_engine;
    QMediaDevices m_devices;
    std::unique_ptr<QAudioSink> m_sink;
    // Scratch for 16-bit devices, sized once so the callback never allocates.
    std::vector<float> m_scratch;
    QString m_problem;
    QString m_chosen, m_current, m_file;
};
