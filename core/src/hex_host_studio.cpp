#include "hexcore/hex_host.hpp"

namespace hexcore {

// La tarjeta es de uno solo: mientras el Estudio genera, el chat y el agente se
// apartan (también desde el móvil) y no se presta el motor; mientras uno de ellos
// responde, o el motor está prestado, lo que se pide al Estudio espera en su cola.
void HexHost::wireStudio() {
    m_studio = new studio::Studio(this);
    studio::Studio* const studio = m_studio;
    studio->open(m_settings.dataFolder());
    const auto followRuntime = [this, studio] { studio->setRuntime(m_settings.activeRuntime()); };
    followRuntime();
    QObject::connect(&m_settings, &Settings::engineChanged, studio, followRuntime);

    studio->setTakeCard([this] {
        // Prestado a otro equipo; con el motor de otro, esta tarjeta da igual.
        if (!m_settings.remoteEngine() && !m_lender->lentTo().isEmpty())
            return false;
        return m_chat.setAside(true);
    });
    // Mirar qué admite un modelo ocupa poco y un momento, pero no a la vez que otro
    // carga o responde.
    studio->setMayLook([this] {
        return m_chat.state() != ChatSession::State::Loading && m_chat.state() != ChatSession::State::Generating
            && !m_chat.waiting() && !m_chat.imageWorking() && m_lender->lentTo().isEmpty();
    });
    QObject::connect(&m_chat, &ChatSession::cardFreed, studio, &studio::Studio::cardGranted);
    QObject::connect(studio, &studio::Studio::cardReleased, &m_chat, [this] { m_chat.setAside(false); });
    // En la vuelta siguiente: el chat aún está cerrando el turno cuando lo dice.
    QObject::connect(&m_chat, &ChatSession::stateChanged, studio, &studio::Studio::tryAgain, Qt::QueuedConnection);
    QObject::connect(&m_chat, &ChatSession::waitingChanged, studio, &studio::Studio::tryAgain, Qt::QueuedConnection);
    QObject::connect(&m_chat, &ChatSession::imageWorkingChanged, studio, &studio::Studio::tryAgain, Qt::QueuedConnection);
    QObject::connect(m_lender, &EngineServer::lendingChanged, studio, &studio::Studio::tryAgain, Qt::QueuedConnection);
    m_lender->setInUse([this] { return m_studio->working() && !m_settings.remoteEngine(); });
}

}
