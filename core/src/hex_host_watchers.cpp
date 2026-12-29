#include "hexcore/hex_host.hpp"

#include <QDebug>

#include "hexcore/command_runner.hpp"
#include "watcher_tool.hpp"

namespace hexcore {

// Los observadores son de Hex y no de una conversación: aquí se abren (los de
// siempre arrancan ya), se le da al agente su herramienta y se le cuenta cómo
// van con cada mensaje. Lo que un comando deja en marcha se apunta con ellos.
void HexHost::wireWatchers() {
    m_watchers = new Watchers(this);
    QString error;
    if (!m_watchers->open(m_settings.dataFolder(), &error))
        qWarning().noquote() << "observadores: no se pudo abrir watchers.db; esta vez no se guardan:" << error;
    m_chat.addAgentTool(new detail::WatcherTool(m_watchers, this));
    m_chat.setAgentNote([this](qint64 conversation) {
        return m_chat.agentTools().contains(QLatin1String("watchers")) ? m_watchers->note(conversation) : QString();
    });
    if (auto* runner = qobject_cast<CommandRunner*>(m_chat.agentTool(QStringLiteral("run_command"))))
        connect(runner, &CommandRunner::leftRunning, this,
                [this](qint64 pid, const QString& command, const QString& why, const QString& folder,
                       const QString& log) {
            Watcher w;
            w.name = (why.isEmpty() ? command.simplified() : why.simplified()).left(60);
            w.command = command;
            w.folder = folder;
            w.conversation = m_chat.currentConversation();
            w.pid = pid;
            w.log = log;
            m_watchers->adopt(w);
        });
    if (m_remote)
        m_remote->setWatchers(m_watchers);
}

}
