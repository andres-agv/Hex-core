#pragma once

#include "hexcore/chat_session.hpp"
#include "hexcore/model_library.hpp"
#include "hexcore/remote/engine_link.hpp"
#include "hexcore/remote/remote_server.hpp"
#include "hexcore/settings.hpp"

namespace hexui {

// Los ajustes del día a día que se ven y se cambian desde el móvil: modelo de
// chat y de imagen (los de este equipo, o los del otro si el motor es de otro
// equipo), razonamiento, web, tema y acento. Lo que se cambia allí cambia aquí
// también: va a los mismos ajustes. Motor, contexto, carpetas, la cuenta y el
// acceso externo se quedan en el PC.
void wirePhoneOptions(hexcore::RemoteServer& remote, hexcore::ChatSession& chat, hexcore::Settings& settings,
                      hexcore::ModelLibrary* models, hexcore::EngineLink* link);

}
