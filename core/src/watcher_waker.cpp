#include "hexcore/watcher_waker.hpp"

#include <algorithm>

#include "hexcore/chat_session.hpp"
#include "hexcore/watchers.hpp"

namespace hexcore {

namespace {
// Lo que se junta de un mismo observador mientras espera.
constexpr int kMaxSaid = 5;
}

WatcherWaker::WatcherWaker(ChatSession* chat, Watchers* watchers, QObject* parent)
    : QObject(parent), m_chat(chat), m_watchers(watchers), m_used(QDateTime::currentDateTime()) {
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &WatcherWaker::look);
    connect(watchers, &Watchers::happened, this, &WatcherWaker::note);
    // El modelo lo acaba de leer por su cuenta: ya sabe lo que hay.
    connect(watchers, &Watchers::seen, this, [this](qint64 id) {
        m_pending.removeIf([id](const Pending& p) { return p.watcher == id; });
    });
    for (const auto signal : {&ChatSession::stateChanged, &ChatSession::waitingChanged, &ChatSession::asideChanged,
                              &ChatSession::imageWorkingChanged})
        connect(chat, signal, this, &WatcherWaker::tryAgain);
    connect(chat, &ChatSession::conversationChanged, this, [this] {
        if (!m_moving)
            personHere();
        tryAgain();
    });
    connect(chat, &ChatSession::chatEvent, this, [this](const ChatEvent& event) {
        if (event.type != ChatEvent::Type::TurnStarted || !event.note.isEmpty())
            return;
        personHere();
        // Ha vuelto a escribir ahí: se empieza a contar otra vez.
        const qint64 here = m_chat->currentConversation();
        for (const Watcher& w : m_watchers->all())
            if (w.conversation == here)
                m_alone.remove(w.id);
    });
}

void WatcherWaker::personHere() {
    m_used = QDateTime::currentDateTime();
}

void WatcherWaker::note(qint64 id, const QString& what, const QString& text) {
    const std::optional<Watcher> w = m_watchers->find(id);
    // Sin una conversación guardada no hay dónde ponerse a ello.
    if (!w || w->wake.isEmpty() || w->conversation <= 0)
        return;
    auto at = std::find_if(m_pending.begin(), m_pending.end(), [id](const Pending& p) { return p.watcher == id; });
    if (at == m_pending.end())
        at = m_pending.insert(m_pending.end(), Pending{id, {}, 0});
    const QString said = what == QLatin1String("event") ? text : Watchers::ending(*w);
    if (at->said.isEmpty() || at->said.last() != said)
        at->said.append(said);
    if (at->said.size() > kMaxSaid) {
        at->said.removeFirst();
        ++at->more;
    }
    tryAgain();
}

// En la vuelta siguiente: quien avisa de un cambio aún está haciéndolo.
void WatcherWaker::tryAgain() {
    if (!m_pending.isEmpty())
        m_timer.start(0);
}

bool WatcherWaker::free() const {
    return m_chat->state() == ChatSession::State::Ready && !m_chat->busy() && !m_chat->aside() &&
           !(m_taken && m_taken());
}

void WatcherWaker::look() {
    if (m_pending.isEmpty())
        return;
    if (!free()) {
        // Cuando quede libre, `stateChanged` y los suyos vuelven a mirar; que
        // devuelvan la tarjeta no lo dice nadie.
        if (m_taken && m_taken())
            m_timer.start(30000);
        return;
    }
    const QDateTime now = QDateTime::currentDateTime();
    qint64 next = -1;
    const auto later = [&next](qint64 ms) { next = next < 0 ? ms : std::min(next, ms); };
    const bool on = m_chat->agentTools().contains(QLatin1String("watchers"));
    for (qsizetype i = 0; i < m_pending.size();) {
        const Pending pending = m_pending.at(i);
        const std::optional<Watcher> w = m_watchers->find(pending.watcher);
        const bool stopped = w && !w->active() && (w->reason == QLatin1String("person") || w->reason == QLatin1String("model"));
        if (!on || !w || stopped) {
            m_pending.removeAt(i);
            continue;
        }
        if (m_alone.value(w->id) >= kMaxAlone) {
            m_pending.removeAt(i);
            // Una vez: el contador pasa del tope y ya no se repite.
            if (m_alone.value(w->id) == kMaxAlone) {
                m_alone.insert(w->id, kMaxAlone + 1);
                emit tired(w->id);
            }
            continue;
        }
        if (const auto last = m_last.constFind(w->id); last != m_last.cend() && last->msecsTo(now) < m_gapMs) {
            later(m_gapMs - last->msecsTo(now));
            ++i;
            continue;
        }
        const bool here = m_chat->agent() && m_chat->currentConversation() == w->conversation;
        if (!here) {
            if (m_drafting && m_drafting()) {
                later(30000);
                ++i;
                continue;
            }
            if (const qint64 idle = m_used.msecsTo(now); idle < m_idleMs) {
                later(m_idleMs - idle);
                ++i;
                continue;
            }
            m_moving = true;
            m_chat->openConversation(w->conversation);
            m_moving = false;
            // Se borró: sin ella no hay a quién decírselo.
            if (m_chat->currentConversation() != w->conversation || !m_chat->agent()) {
                m_pending.removeAt(i);
                continue;
            }
        }
        const QString said = (pending.more > 0 ? QStringLiteral("(+%1) ").arg(pending.more) : QString()) +
                             pending.said.join(QStringLiteral(" · "));
        m_pending.removeAt(i);
        m_last.insert(w->id, now);
        ++m_alone[w->id];
        m_chat->sendNotice(tr("“%1”: %2").arg(w->name, said),
                           QStringLiteral("Watcher #%1 has just said that. It only looks: nothing has been done about it "
                                          "yet. When it was created, the person asked for this to be done then: %2\nYou "
                                          "do it now, by calling your tools, on your own: they may not be in front, so do "
                                          "not ask what to do. Look first at how things are; if a look shows that "
                                          "nothing needs doing, say so in one sentence. At the end, tell them briefly "
                                          "what happened and what you did, only what your tools have shown you.").arg(w->id).arg(w->wake));
        return;   // de uno en uno: el siguiente, al acabar este
    }
    if (next >= 0 && !m_pending.isEmpty())
        m_timer.start(int(std::max<qint64>(next, 1)));
}

}
