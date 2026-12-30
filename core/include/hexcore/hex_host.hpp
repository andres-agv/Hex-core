#pragma once

#include <QObject>

#include "hexcore/app_updater.hpp"
#include "hexcore/chat_session.hpp"
#include "hexcore/engine_manager.hpp"
#include "hexcore/memory/memory_service.hpp"
#include "hexcore/model_library.hpp"
#include "hexcore/notices.hpp"
#include "hexcore/remote/engine_link.hpp"
#include "hexcore/remote/engine_server.hpp"
#include "hexcore/remote/remote_server.hpp"
#include "hexcore/settings.hpp"
#include "hexcore/studio/studio.hpp"
#include "hexcore/watcher_waker.hpp"
#include "hexcore/watchers.hpp"
#include "hexcore/web_client.hpp"

namespace hexcore {

// Lo que hace de Hex una aplicación y no un montón de piezas: es dueño de los
// modelos, del motor instalado, de las actualizaciones, del Estudio y del motor
// entre equipos, y lleva las reglas que los atan a los ajustes y a la sesión (qué
// motor usar al instalar uno, el primer modelo bajado como modelo de chat, un
// modelo de imagen o de video nunca para conversar, reiniciar o soltar el motor cuando
// cambian los ajustes, lo que se ve y se cambia desde el móvil…).
//
// No sabe nada de ventanas: la de escritorio lo crea y solo enseña sus piezas
// a QML (`app/backend.cpp`), y un servidor sin pantalla lo crearía igual. Una
// regla nueva de la aplicación va aquí, no en la ventana.
//
// La sesión, los ajustes, la memoria y el acceso del móvil se crean fuera
// (dependen de la carpeta de datos) y viven más que él.
class HexHost : public QObject {
    Q_OBJECT
public:
    HexHost(ChatSession& chat, Settings& settings, memory::MemoryService* memory = nullptr,
            RemoteServer* remote = nullptr, QObject* parent = nullptr);
    ~HexHost() override;

    ModelLibrary* models() const { return m_models; }
    EngineManager* engines() const { return m_engines; }
    AppUpdater* updater() const { return m_updater; }
    // El motor de este equipo prestado a otro, y el de otro usado aquí.
    EngineServer* lender() const { return m_lender; }
    EngineLink* link() const { return m_link; }
    // Generar imágenes y videos fuera del chat.
    studio::Studio* studio() const { return m_studio; }
    // Lo que el agente dejó vigilando y los comandos que siguen en marcha.
    Watchers* watchers() const { return m_watchers; }
    // De lo que se avisa a la persona, y el agente que se pone solo cuando un
    // observador ve algo.
    Notices* notices() const { return m_notices; }
    WatcherWaker* waker() const { return m_waker; }

    // Lanza el motor con lo que digan los ajustes. Un modelo de imagen no se
    // carga para conversar: devuelve false sin lanzar nada, igual que sin
    // motor o sin modelo elegidos. Con `waitForUse` no carga nada aún: lo deja
    // en reposo y se carga al empezar a escribir (`ChatSession::prepare`).
    bool startChat(bool waitForUse = false);

    // Deja la web siguiendo a los ajustes: con qué buscador y con qué clave,
    // y las búsquedas de prueba que se piden desde los ajustes.
    static void followWeb(WebClient& web, Settings& settings);

private:
    void wireModels();
    void wireEngines();
    void wireUpdater();
    void wireWatchers();  // hex_host_watchers.cpp
    void wireChat();
    void wireRemote();
    void wireSharing();   // hex_host_sharing.cpp
    void wireStudio();    // hex_host_studio.cpp
    void wireNotices();   // hex_host_notices.cpp
    bool chatModelConverses() const;

    ChatSession& m_chat;
    Settings& m_settings;
    memory::MemoryService* m_memory;
    RemoteServer* m_remote;
    ModelLibrary* m_models = nullptr;
    EngineManager* m_engines = nullptr;
    AppUpdater* m_updater = nullptr;
    EngineServer* m_lender = nullptr;
    EngineLink* m_link = nullptr;
    studio::Studio* m_studio = nullptr;
    Watchers* m_watchers = nullptr;
    Notices* m_notices = nullptr;
    WatcherWaker* m_waker = nullptr;
};

// Los ajustes del día a día que se ven y se cambian desde el móvil: modelo de
// chat y de imagen (los de este equipo, o los del otro si el motor es de otro
// equipo), razonamiento, web, tema y acento. Lo que se cambia allí cambia aquí
// también: va a los mismos ajustes. Motor, contexto, carpetas, la cuenta y el
// acceso externo se quedan en el PC. (hex_host_phone.cpp)
void wirePhoneOptions(RemoteServer& remote, ChatSession& chat, Settings& settings, ModelLibrary* models,
                      EngineLink* link);

}
