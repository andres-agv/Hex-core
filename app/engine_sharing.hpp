#pragma once

#include <QQmlApplicationEngine>

#include "hexcore/chat_session.hpp"
#include "hexcore/model_library.hpp"
#include "hexcore/remote/engine_link.hpp"
#include "hexcore/remote/engine_server.hpp"
#include "hexcore/settings.hpp"

namespace hexui {

// El motor entre equipos: el de este prestado a otro (`EngineServer`, con su
// interruptor en Acceso externo) y el de otro usado aquí (`EngineLink`, en
// Motor y modelo). Los dos viven lo que el motor de QML y siguen a los ajustes.
struct EngineSharing {
    hexcore::EngineServer* lender = nullptr;
    hexcore::EngineLink* link = nullptr;
};
EngineSharing wireEngineSharing(QQmlApplicationEngine& engine, hexcore::ChatSession& chat,
                                hexcore::Settings& settings, hexcore::ModelLibrary* models,
                                hexcore::RemoteAccount* account = nullptr);

}
