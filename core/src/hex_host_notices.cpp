#include "hexcore/hex_host.hpp"

namespace hexcore {

// Los avisos y el agente que se pone solo cuando un observador ve algo. Quien los
// enseña es la ventana (`Background`); el móvil los recibe por sus eventos.
void HexHost::wireNotices() {
    m_notices = new Notices(&m_chat, m_watchers, m_studio, this);
    const auto follow = [this] { m_notices->setEnabled(m_settings.notifications()); };
    follow();
    connect(&m_settings, &Settings::notificationsChanged, this, follow);

    m_waker = new WatcherWaker(&m_chat, m_watchers, this);
    m_waker->setTaken([this] { return !m_settings.remoteEngine() && !m_lender->lentTo().isEmpty(); });
    connect(m_waker, &WatcherWaker::tired, this, [this](qint64 id) {
        if (const auto w = m_watchers->find(id))
            m_notices->tell({QStringLiteral("watcher"), w->name,
                             tr("It keeps warning. The agent will not act on it again until you write in its conversation."),
                             w->conversation});
    });
    if (!m_remote)
        return;
    connect(m_notices, &Notices::noticed, m_remote, &RemoteServer::notify);
    connect(m_remote, &RemoteServer::used, m_waker, &WatcherWaker::personHere);
}

}
