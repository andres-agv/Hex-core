#include "hexcore/notices.hpp"

#include <QRegularExpression>

#include <algorithm>
#include <utility>

#include "hexcore/chat_session.hpp"
#include "hexcore/studio/studio.hpp"
#include "hexcore/watchers.hpp"

namespace hexcore {

namespace {

// Un aviso es para echarle un vistazo: lo demás se lee en Hex.
QString brief(const QString& text, int most = 180) {
    // Sin las marcas de Markdown, que ahí se verían.
    static const QRegularExpression marks(QStringLiteral("(^|\\n)\\s*(#{1,6}|>)\\s+|\\*\\*|`+|(?<=\\])\\([^)\\s]*\\)"));
    QString plain = QString(text).replace(marks, QStringLiteral(" ")).simplified();
    return plain.size() <= most ? plain : plain.left(most - 1).trimmed() + QChar(0x2026);
}

}

Notices::Notices(ChatSession* chat, Watchers* watchers, studio::Studio* studio, QObject* parent)
    : QObject(parent), m_chat(chat), m_watchers(watchers) {
    m_heldTimer.setSingleShot(true);
    connect(&m_heldTimer, &QTimer::timeout, this, &Notices::tellHeld);
    connect(chat, &ChatSession::chatEvent, this, &Notices::follow);
    connect(chat, &ChatSession::permissionChanged, this, &Notices::askedPermission);
    connect(watchers, &Watchers::happened, this, &Notices::watcherSaid);
    if (!studio)
        return;
    connect(studio, &studio::Studio::finished, this, [this](qint64, const QString& error) {
        ++(error.isEmpty() ? m_made : m_failed);
    });
    connect(studio, &studio::Studio::workingChanged, this, [this, studio] {
        if (studio->working())
            return;
        const int made = std::exchange(m_made, 0), failed = std::exchange(m_failed, 0);
        // Parado por la persona, o sin nada hecho: no hay de qué avisar.
        if (made + failed == 0 || studio->paused())
            return;
        tell({QStringLiteral("studio"), made > 0 ? tr("The Studio has finished") : tr("The Studio could not do it"),
              made > 0 ? tr("%n result(s) ready.", nullptr, made) +
                             (failed > 0 ? QLatin1Char(' ') + tr("%n could not be made.", nullptr, failed) : QString())
                       : tr("Open it to see why."),
              0});
    });
}

void Notices::tell(const Notice& notice) {
    if (m_enabled)
        emit noticed(notice);
}

void Notices::follow(const ChatEvent& event) {
    switch (event.type) {
    case ChatEvent::Type::TurnStarted:
        m_answering.start();
        m_awaited = !event.note.isEmpty();
        m_answer.clear();
        m_permission.clear();
        break;
    case ChatEvent::Type::Text:
        m_answer = event.text;
        break;
    case ChatEvent::Type::TurnFinished: {
        const bool worth = m_answering.isValid() && (m_awaited || m_answering.elapsed() >= m_slowMs);
        m_answering.invalidate();
        // La paró la persona: ya lo sabe.
        if (!worth || event.note == QLatin1String("cancelled"))
            break;
        const bool whole = event.note.isEmpty() || event.note == QLatin1String("max_tokens") ||
                           event.note == QLatin1String("context_full");
        tell({QStringLiteral("answer"), whole ? tr("Answer ready") : tr("The answer could not be finished"),
              brief(m_answer.isEmpty() || !whole ? (whole ? tr("It is in the conversation.") : event.note) : m_answer),
              m_chat->currentConversation()});
        break;
    }
    default:
        break;
    }
}

void Notices::askedPermission() {
    const QString title = m_chat->permission().value(QStringLiteral("title")).toString();
    // Sale también al contestarlo, y con cada cambio de lo mismo.
    if (title == m_permission)
        return;
    m_permission = title;
    if (!title.isEmpty())
        tell({QStringLiteral("permission"), tr("The agent is waiting for your permission"), brief(title),
              m_chat->currentConversation()});
}

void Notices::watcherSaid(qint64 id, const QString& what, const QString& text) {
    const std::optional<Watcher> w = m_watchers->find(id);
    if (!w)
        return;
    const QString said = what == QLatin1String("event") ? brief(text) : Watchers::ending(*w);
    const QDateTime now = QDateTime::currentDateTime();
    const auto told = m_told.constFind(id);
    // Cómo acabó se dice siempre; lo que va diciendo, con freno.
    if (what == QLatin1String("event") && told != m_told.cend() && told->msecsTo(now) < m_gapMs) {
        Held& held = m_held[id];
        held = {w->name, said, w->conversation, held.count + 1};
        if (!m_heldTimer.isActive())
            m_heldTimer.start(int(m_gapMs - told->msecsTo(now)));
        return;
    }
    m_held.remove(id);
    m_told.insert(id, now);
    tell({QStringLiteral("watcher"), w->name, said, w->conversation});
}

void Notices::tellHeld() {
    const QDateTime now = QDateTime::currentDateTime();
    qint64 next = -1;
    for (const qint64 id : m_held.keys()) {
        const qint64 left = m_gapMs - m_told.value(id).msecsTo(now);
        if (left > 0) {
            next = next < 0 ? left : std::min(next, left);
            continue;
        }
        const Held held = m_held.take(id);
        m_told.insert(id, now);
        tell({QStringLiteral("watcher"), held.title,
              held.count > 1 ? tr("%1 (and %n more)", nullptr, held.count - 1).arg(held.last) : held.last,
              held.conversation});
    }
    if (next >= 0)
        m_heldTimer.start(int(next));
}

}
