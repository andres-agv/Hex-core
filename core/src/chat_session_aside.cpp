// ChatSession: apartarse para que el Estudio use la tarjeta. Mientras está
// aparte, ni el chat ni el agente cargan un modelo ni aceptan mensajes; las
// conversaciones se siguen pudiendo leer. Quién va antes lo decide HexHost.
#include "hexcore/chat_session.hpp"

#include <QTimer>

#include <utility>

#include "conversation_card.hpp"

namespace hexcore {

bool ChatSession::setAside(bool on) {
    if (on == m_aside)
        return true;
    // A media respuesta, cargando o con un mensaje guardado para cuando
    // cargue: la tarjeta es suya.
    if (on && (busy() || m_state == State::Loading || m_heldSend))
        return false;
    m_aside = on;
    m_cardFree = false;
    if (on) {
        m_background.drop(true);
        m_cardTurn->drop(true);
        m_images.close();
        m_engine.unload();
        // En la vuelta siguiente, también si no había nada cargado.
        QTimer::singleShot(0, this, &ChatSession::checkCard);
    }
    emit asideChanged();
    // Volvió antes de que se cerraran sus motores: lo elegido entre tanto, ya.
    if (!on && m_nextEngine) {
        const NextEngine next = *std::exchange(m_nextEngine, std::nullopt);
        restart(next.runtime, next.model, next.arguments);
    }
    return true;
}

// Los dos motores del chat están cerrados: la tarjeta es de quien la pidió.
void ChatSession::checkCard() {
    if (!m_aside || m_cardFree || m_engine.running() || m_images.runtime().running())
        return;
    m_cardFree = true;
    parkNext();
    emit cardFreed();
}

// Un motor o un modelo elegido mientras estaba aparte: queda puesto sin
// cargarlo, y se carga al escribir.
void ChatSession::parkNext() {
    if (!m_nextEngine)
        return;
    const NextEngine next = *std::exchange(m_nextEngine, std::nullopt);
    m_engine.park(next.runtime, next.model, next.arguments);
    setState(State::Ready);
}

}
