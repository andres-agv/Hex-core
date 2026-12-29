// Watchers: cómo se paran. Se pide y se vuelve al momento; cada poco se mira si
// ya no queda nada de cada uno, y solo entonces se da por parado. Así ni se
// congela la ventana ni se puede reactivar uno que sigue vivo. El resto, en
// watchers.cpp.
#include "hexcore/watchers.hpp"

#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>

#include <algorithm>

#include "background_command.hpp"
#include "process_stopper.hpp"
#include "watcher_store.hpp"

namespace hexcore {

namespace {
// Al cerrar Hex, lo más que se espera por los que no mueren.
constexpr int kCloseMs = 10000;
}

struct Watchers::Ending {
    qint64 id;
    detail::ProcessStopper process;
    QString state;
    QString reason;
    bool forget;
};

Watchers::Watchers(QObject* parent) : QObject(parent), m_store(std::make_unique<detail::WatcherStore>()) {
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &Watchers::refresh);
    m_endTimer.setInterval(50);
    connect(&m_endTimer, &QTimer::timeout, this, [this] {
        if (checkEndings())
            announce();
    });
}

Watchers::~Watchers() {
    for (Watcher& w : m_all) {
        if (!w.active() || w.stopping)
            continue;
        if (stillRunning(w))
            beginStop(w, QStringLiteral("stopped"), QStringLiteral("closed"));
        else
            finish(w, QStringLiteral("stopped"), QStringLiteral("closed"));
    }
    QElapsedTimer clock;
    clock.start();
    for (checkEndings(); !m_endings.empty() && clock.elapsed() < kCloseMs; checkEndings())
        QThread::msleep(20);
    for (const auto& ending : m_endings) {
        qWarning("observadores: el %lld no se ha podido parar del todo", (long long)ending->id);
        complete(*ending);
    }
}

bool Watchers::stillRunning(const Watcher& w) const {
    // Con su código escrito acabó él solo: lo que dejara abierto es cosa suya.
    return detail::sameProcess(w.pid, w.pidStarted) ||
           (!QFile::exists(w.log + QStringLiteral(".exit")) && detail::leftBehind(w.pid));
}

void Watchers::beginStop(Watcher& w, const QString& state, const QString& reason, bool forget) {
    w.stopping = true;
    m_endings.push_back(
        std::unique_ptr<Ending>(new Ending{w.id, detail::ProcessStopper(w.pid), state, reason, forget}));
    m_endTimer.start();
}

bool Watchers::checkEndings() {
    bool any = false;
    for (auto it = m_endings.begin(); it != m_endings.end();) {
        if (!(*it)->process.over()) {
            ++it;
            continue;
        }
        complete(**it);
        it = m_endings.erase(it);
        any = true;
    }
    if (m_endings.empty())
        m_endTimer.stop();
    return any;
}

void Watchers::complete(const Ending& ending) {
    Watcher* w = at(ending.id);
    if (!w)
        return;
    if (!ending.forget) {
        finish(*w, ending.state, ending.reason);
        return;
    }
    forget(*w);
    m_all.removeIf([&](const Watcher& other) { return other.id == ending.id; });
}

bool Watchers::stop(qint64 id, const QString& reason) {
    Watcher* w = at(id);
    if (!w || !w->active())
        return false;
    if (w->stopping)
        return true;
    // Solo si sigue siendo él: ese número puede ser ya de otro programa.
    if (stillRunning(*w))
        beginStop(*w, QStringLiteral("stopped"), reason);
    else
        settle(*w, QStringLiteral("outside"));
    announce();
    return true;
}

bool Watchers::remove(qint64 id) {
    Watcher* w = at(id);
    if (!w)
        return false;
    if (w->stopping) {
        for (const auto& ending : m_endings)
            if (ending->id == id)
                ending->forget = true;
        return true;
    }
    if (w->active() && stillRunning(*w)) {
        beginStop(*w, QStringLiteral("stopped"), {}, true);
    } else {
        forget(*w);
        m_all.removeIf([id](const Watcher& other) { return other.id == id; });
    }
    announce();
    return true;
}

}
