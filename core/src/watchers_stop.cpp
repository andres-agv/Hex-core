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
    bool reopening;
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
    m_closing = true;
    for (Watcher& w : m_all) {
        if (!w.active() || w.stopping())
            continue;
        if (stillRunning(w))
            beginStop(w, QStringLiteral("stopped"), QStringLiteral("closed"));
        else
            settle(w, QStringLiteral("closed"));
    }
    QElapsedTimer clock;
    clock.start();
    for (checkEndings(); !m_endings.empty() && clock.elapsed() < kCloseMs; checkEndings())
        QThread::msleep(20);
    // No se da por parado: queda apuntado así y se termina al volver a abrir Hex.
    for (const auto& ending : m_endings)
        qWarning("observadores: el %lld no se ha podido parar del todo", (long long)ending->id);
}

namespace {
bool endedAlone(const Watcher& w) {
    return QFile::exists(w.log + QStringLiteral(".exit"));
}

// Lo suyo que hay que parar. El grupo solo se sabe si lo lanzó este Hex; si no,
// se saca de los que llevan su marca.
detail::BackgroundTask taskOf(const Watcher& w) {
    const detail::BackgroundTask known = detail::backgroundTask(w.pid);
    if (known.pid && known.begun == w.pidStarted && known.mark == w.mark)
        return known;
    return {w.pid, w.command, w.log, w.started, w.pidStarted, 0, w.mark};
}
}

bool Watchers::stillRunning(const Watcher& w) const {
    // Con su código escrito acabó él solo: lo que dejara abierto es cosa suya.
    return detail::sameProcess(w.pid, w.pidStarted) || (!endedAlone(w) && !detail::aliveOf(taskOf(w)).isEmpty());
}

void Watchers::beginStop(Watcher& w, const QString& state, const QString& reason, bool forget) {
    w.endState = state;
    w.endReason = reason;
    w.endForget = forget;
    save(w);
    endProcess(w, false);
}

void Watchers::endProcess(const Watcher& w, bool reopening) {
    m_endings.push_back(std::unique_ptr<Ending>(new Ending{w.id, detail::ProcessStopper(taskOf(w)), reopening}));
    m_endTimer.start();
}

bool Watchers::checkEndings() {
    bool any = false;
    // Al acabar uno puede arrancar otro, pero nunca empieza a pararse otro.
    for (auto it = m_endings.begin(); it != m_endings.end();) {
        if (!(*it)->process.over()) {
            ++it;
            continue;
        }
        const std::unique_ptr<Ending> ending = std::move(*it);
        it = m_endings.erase(it);
        complete(*ending);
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
    if (w->endForget) {
        forget(*w);
        m_all.removeIf([&](const Watcher& other) { return other.id == ending.id; });
        return;
    }
    finish(*w, QString(w->endState), QString(w->endReason));
    if (ending.reopening && !m_closing)
        comeBack(*w);
}

// Al abrir Hex, primero lo que quedó vivo si se cayó. El que sigue en marcha
// vuelve a ser suyo. El que se estaba parando se termina de parar, y también lo
// que quede de uno al que cortaron: hasta entonces no se da por parado ni se lanza
// otra vez, o habría dos. El que acabó solo, con lo que dejara, se respeta.
void Watchers::restore() {
    QList<qint64> gone;
    for (Watcher& w : m_all) {
        if (!w.active()) {
            comeBack(w);
            continue;
        }
        const bool left = stillRunning(w);
        if (left && detail::sameProcess(w.pid, w.pidStarted))
            detail::trackBackground({w.pid, w.command, w.log, w.started, w.pidStarted, 0, w.mark});
        if (left && w.stopping()) {
            endProcess(w, true);
        } else if (left && !detail::sameProcess(w.pid, w.pidStarted)) {
            beginStop(w, QStringLiteral("stopped"), QStringLiteral("lost"));
            m_endings.back()->reopening = true;
        } else if (!left && w.endForget) {
            gone.append(w.id);
        } else if (!left) {
            if (w.stopping())
                finish(w, QString(w.endState), QString(w.endReason));
            else
                settle(w, QStringLiteral("lost"));
            comeBack(w);
        }
    }
    for (const qint64 id : std::as_const(gone)) {
        forget(*at(id));
        m_all.removeIf([id](const Watcher& other) { return other.id == id; });
    }
}

// Los de siempre arrancan, salvo los que alguien paró; los que aún tienen tiempo
// siguen; y los que iban a acabar solos se quedan parados y a la vista.
void Watchers::comeBack(Watcher& w) {
    const bool cut = w.state == QLatin1String("stopped") &&
                     (w.reason == QLatin1String("closed") || w.reason == QLatin1String("lost"));
    const bool over = w.state == QLatin1String("done") ||
                      (w.state == QLatin1String("failed") && w.reason != QLatin1String("output"));
    if (w.mode == QLatin1String("always") && (cut || over)) {
        launch(w, nullptr);
    } else if (w.mode == QLatin1String("for") && cut) {
        if (w.expires > QDateTime::currentDateTime())
            launch(w, nullptr);
        else
            finish(w, QStringLiteral("expired"), {});
    }
}

bool Watchers::stop(qint64 id, const QString& reason) {
    Watcher* w = at(id);
    if (!w || !w->active())
        return false;
    if (w->stopping()) {
        // Lo estaba parando Hex por su cuenta y ahora lo piden: que no vuelva solo.
        if (w->endState == QLatin1String("stopped") &&
            (w->endReason == QLatin1String("closed") || w->endReason == QLatin1String("lost") ||
             w->endReason == QLatin1String("outside"))) {
            w->endReason = reason;
            save(*w);
        }
        return true;
    }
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
    if (w->stopping()) {
        w->endForget = true;
        save(*w);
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
