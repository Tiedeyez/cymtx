#include "audiooutput.h"

#include <QAudioDevice>
#include <QStandardPaths>
#include <QSaveFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QAudioSink>
#include <QSpan>
#include <algorithm>
#include <cmath>

#include "engine.h"
#include "phoneaudio.h"
#include "stream.h"

AudioOutput::AudioOutput(Engine *engine, const QString &stateDirectory, QObject *parent)
    : QObject(parent), m_engine(engine) {
    m_scratch.resize(8192 * 2);
    const QString state = stateDirectory.isEmpty()
                              ? QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/cymtx"
                              : stateDirectory;
    m_file = state + "/output.json";
    QFile in(m_file);
    if (in.open(QIODevice::ReadOnly) && in.size() < 65536)
        m_chosen = QJsonDocument::fromJson(in.readAll()).object().value("output").toString().left(512);
    if (m_chosen == QLatin1String(Phone))
        m_chosen.clear();
    m_computer = m_chosen;
    m_phone = new PhoneAudio(engine, this);
    connect(m_phone, &PhoneAudio::chunk, this, &AudioOutput::phoneChunk);
    connect(m_phone, &PhoneAudio::failed, this, [this](const QString &why) {
        setProblem(why);
        if (onPhone())
            chooseComputer();
    });
    connect(&m_devices, &QMediaDevices::audioOutputsChanged, this, [this] {
        start();
        emit outputsChanged();
    });
}

QVariantList AudioOutput::outputs() const {
    QVariantList out;
    const QByteArray fallback = QMediaDevices::defaultAudioOutput().id();
    for (const QAudioDevice &d : QMediaDevices::audioOutputs())
        out << QVariantMap{{"id", QString::fromUtf8(d.id())}, {"name", d.description()}, {"default", d.id() == fallback}};
    if (m_phoneAvailable)
        out << QVariantMap{{"id", QString::fromLatin1(Phone)}, {"name", tr("Phone (the phone remote)")}, {"default", false}};
    return out;
}

void AudioOutput::choose(const QString &id) {
    if (id == m_chosen)
        return;
    m_chosen = id;
    if (id == QLatin1String(Phone)) {
        start();
        emit outputsChanged();
        return;
    }
    m_computer = id;
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile f(m_file);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject{{"output", id}}).toJson(QJsonDocument::Compact));
        f.commit();
    }
    start();
    emit outputsChanged();
}

QJsonObject AudioOutput::command(const QStringList &args) {
    const QVariantList all = outputs();
    if (!args.isEmpty()) {
        const QString want = args.join(' ');
        QString id;
        bool found = false;
        bool number = false;
        const int n = want.toInt(&number);
        if (want == "default") {
            found = true;
        } else if (want == "phone") {
            if (!m_phoneAvailable)
                return {{"ok", false}, {"error", "turn the phone remote on first: cymtx phone on"}};
            id = QString::fromLatin1(Phone);
            found = true;
        } else if (number && n >= 1 && n <= all.size()) {
            id = all[n - 1].toMap().value("id").toString();
            found = true;
        } else {
            for (const QVariant &v : all)
                if (v.toMap().value("name").toString().contains(want, Qt::CaseInsensitive)) {
                    id = v.toMap().value("id").toString();
                    found = true;
                    break;
                }
        }
        if (!found)
            return {{"ok", false}, {"error", "no output matches; list them with: cymtx output"}};
        choose(id);
    }
    QJsonArray lines, json;
    int i = 0;
    for (const QVariant &v : all) {
        const QVariantMap o = v.toMap();
        const bool playing = onPhone() ? o.value("id").toString() == QLatin1String(Phone)
                                       : o.value("name").toString() == m_current;
        lines.append(QString("%1 %2. %3%4").arg(playing ? ">" : " ").arg(++i).arg(o.value("name").toString(),
                                                                                      o.value("default").toBool() ? "  (system default)" : ""));
        json.append(QJsonObject::fromVariantMap(o));
    }
    if (onPhone())
        lines.append("Playing on the phone; `cymtx output default` brings it back here.");
    else
        lines.append(m_chosen.isEmpty() ? "Following the system default." : "Chosen in CymtX; `cymtx output default` follows the system again.");
    return {{"ok", true}, {"outputs", json}, {"lines", lines}};
}

AudioOutput::~AudioOutput() { stopAll(); }

void AudioOutput::stopAll() {
    // Never two renderers: the engine is single-threaded on its audio side.
    if (m_sink) {
        m_sink->stop();
        m_sink.reset();
    }
    if (m_phone)
        m_phone->end();
}

void AudioOutput::setPhoneAvailable(bool on) {
    if (on == m_phoneAvailable)
        return;
    const bool wasOnPhone = onPhone();
    m_phoneAvailable = on;
    if (wasOnPhone && !on)
        chooseComputer();
    emit outputsChanged();
}

void AudioOutput::setProblem(const QString &problem) {
    if (problem == m_problem)
        return;
    m_problem = problem;
    emit problemChanged();
}

void AudioOutput::start() {
    if (onPhone() && m_phone->isRunning())
        return;  // a speaker plugged in here changes nothing on the phone
    stopAll();
    if (onPhone()) {
        m_current = tr("Phone");
        emit deviceChanged(m_current);
        setProblem({});
        m_phone->begin();
        return;
    }

    QAudioDevice device = QMediaDevices::defaultAudioOutput();
    if (!m_chosen.isEmpty())
        for (const QAudioDevice &d : QMediaDevices::audioOutputs())
            if (QString::fromUtf8(d.id()) == m_chosen)
                device = d;
    m_current = device.isNull() ? QString() : device.description();
    if (device.isNull()) {
        setProblem(tr("No audio output found. Connect speakers or headphones."));
        return;
    }

    // The engine renders 48 kHz stereo floats; take 16-bit when that is all
    // the device offers, and convert.
    QAudioFormat format;
    format.setSampleRate(Stream::SampleRate);
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Float);
    if (!device.isFormatSupported(format))
        format.setSampleFormat(QAudioFormat::Int16);
    if (!device.isFormatSupported(format)) {
        setProblem(tr("%1 can't play 48 kHz stereo.").arg(device.description()));
        return;
    }

    emit deviceChanged(device.description());
    m_sink = std::make_unique<QAudioSink>(device, format);
    m_sink->setBufferFrameCount(PeriodFrames * 2);
    connect(m_sink.get(), &QAudioSink::stateChanged, this, [this](QAudio::State) {
        if (m_sink && m_sink->error() == QtAudio::OpenError)
            setProblem(tr("The audio output couldn't be opened."));
        else if (m_sink && m_sink->error() == QtAudio::FatalError)
            setProblem(tr("The audio output stopped working."));
    });

    Engine *engine = m_engine;
    if (format.sampleFormat() == QAudioFormat::Float) {
        m_sink->start([engine](QSpan<float> buffer) {
            engine->render(buffer.data(), int(buffer.size() / 2));
        });
    } else {
        float *scratch = m_scratch.data();
        const qsizetype capacity = qsizetype(m_scratch.size() / 2);
        // TPDF dither (two uniform values, one least significant bit each)
        // before rounding to 16 bits, so quiet passages fade into steady
        // hiss instead of the distortion plain rounding leaves.
        m_sink->start([engine, scratch, capacity, seed = quint32(0x9e3779b9)](QSpan<qint16> buffer) mutable {
            auto uniform = [&seed] {
                seed ^= seed << 13;
                seed ^= seed >> 17;
                seed ^= seed << 5;
                return float(seed) * (1.0f / 4294967296.0f);
            };
            qsizetype done = 0;
            const qsizetype frames = buffer.size() / 2;
            while (done < frames) {
                const qsizetype block = std::min(capacity, frames - done);
                engine->render(scratch, int(block));
                for (qsizetype i = 0; i < block * 2; ++i) {
                    const float dither = uniform() - uniform();
                    const float v = std::clamp(scratch[i] * 32767.0f + dither, -32768.0f, 32767.0f);
                    buffer[done * 2 + i] = qint16(std::lround(v));
                }
                done += block;
            }
        });
    }
    if (m_sink->error() != QtAudio::NoError)
        setProblem(tr("The audio output couldn't be opened."));
    else
        setProblem({});
}
