#include "capture.h"

#include <QFile>
#include <QRegularExpression>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
#include "ring.h"
#include "safety.h"

extern char **environ;

Capture::Capture(Ring *tap, QString target, bool monitor) : m_tap(tap), m_target(std::move(target)), m_monitor(monitor) {}

Capture::~Capture() {
    m_stop = true;
    if (const int pid = m_pid.load())
        ::kill(pid, SIGTERM);
    if (m_thread.joinable())
        m_thread.join();
}

bool Capture::validTarget(const QString &target) {
    static const QRegularExpression shape(QStringLiteral("^[A-Za-z0-9_.:-]{1,200}$"));
    return shape.match(target).hasMatch();
}

void Capture::start() {
    if (!validTarget(m_target) || Safety::systemTool("pw-record").isEmpty()) {
        m_ended = true;
        return;
    }
    m_thread = std::thread([this] { run(); });
}

void Capture::run() {
    int out[2];
    if (::pipe2(out, O_CLOEXEC) != 0) {
        m_ended = true;
        return;
    }
    const QByteArray program = QFile::encodeName(Safety::systemTool("pw-record"));
    const QByteArray target = m_target.toUtf8();
    // Never fall back to another node (the microphone), never follow the
    // default elsewhere; a monitor captures what the output plays.
    const QByteArray props = m_monitor
                                 ? "{ stream.capture.sink = true node.dont-fallback = true node.dont-reconnect = true "
                                   "media.name = \"CymtX visuals\" node.passive = true }"
                                 : "{ node.dont-fallback = true node.dont-reconnect = true media.name = \"CymtX visuals\" "
                                   "node.passive = true }";
    std::vector<const char *> argv{program.constData(), "-a", "--target", target.constData(), "-P", props.constData(),
                                   "--format", "f32", "--rate", "48000", "--channels", "2", "-", nullptr};
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, out[1], STDOUT_FILENO);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    pid_t pid = 0;
    const int spawned = posix_spawn(&pid, program.constData(), &actions, nullptr,
                                    const_cast<char *const *>(argv.data()), environ);
    posix_spawn_file_actions_destroy(&actions);
    ::close(out[1]);
    if (spawned != 0) {
        ::close(out[0]);
        m_ended = true;
        return;
    }
    m_pid = pid;
    if (m_stop)
        ::kill(pid, SIGTERM);

    std::vector<char> bytes(32 * 1024);
    std::vector<float> mono;
    size_t pending = 0;
    float peak = 0;
    while (!m_stop) {
        pollfd fd{out[0], POLLIN, 0};
        if (::poll(&fd, 1, 200) <= 0)
            continue;
        const ssize_t n = ::read(out[0], bytes.data() + pending, bytes.size() - pending);
        if (n <= 0)
            break;
        const size_t total = pending + size_t(n);
        const size_t frames = total / (2 * sizeof(float));
        mono.resize(frames);
        for (size_t i = 0; i < frames; ++i) {
            float l, r;
            std::memcpy(&l, bytes.data() + i * 8, 4);
            std::memcpy(&r, bytes.data() + i * 8 + 4, 4);
            float m = (l + r) * 0.5f;
            if (!std::isfinite(m))
                m = 0;
            mono[i] = m;
            peak = std::max(peak * 0.99995f, std::abs(m));
        }
        pending = total - frames * 8;
        if (pending)
            std::memmove(bytes.data(), bytes.data() + frames * 8, pending);
        if (m_tap && frames)
            m_tap->write(mono.data(), frames);
        m_frames.fetch_add(static_cast<long long>(frames));
        m_level.store(std::min(1.0f, peak));
    }
    ::close(out[0]);
    if (m_stop)
        ::kill(pid, SIGTERM);
    int status = 0;
    ::waitpid(pid, &status, 0);
    m_pid = 0;
    m_ended = true;
}
