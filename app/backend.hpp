#pragma once

#include <QDir>
#include <QLocale>
#include <QLockFile>
#include <QQmlApplicationEngine>

#include <memory>

#include "hexcore/chat_session.hpp"
#include "hexcore/memory/memory_service.hpp"
#include "hexcore/remote/remote_server.hpp"
#include "hexcore/settings.hpp"
#include "hexcore/web_client.hpp"

namespace hexui {

// Instala la traducción de la interfaz para ese idioma. Los textos del código
// están en inglés, así que sin traducción se ven en inglés. Devuelve si la hay.
bool installTranslation(const QLocale& locale);

// La carpeta de datos es de un solo Hex a la vez: dos se pisarían los ajustes,
// bajarían al mismo `.part` y harían dos veces los trabajos de la memoria.
// Devuelve el cerrojo, que dura lo que el objeto; sin él, `*heldByAnother`
// dice si es porque otro Hex la tiene (si no, no se pudo escribir en ella y
// eso ya lo cuenta quien abre los ficheros).
std::unique_ptr<QLockFile> lockDataFolder(const QDir& data, bool* heldByAnother = nullptr);
// La ventana que lo dice, en vez de la principal.
void loadAlreadyOpen(QQmlApplicationEngine& engine, const QString& folder);

// Carga la ventana principal sobre esa sesión de chat y esos ajustes, y deja
// conectado lo que un cambio de ajustes provoca: recargar el modelo, cambiar la
// temperatura o el idioma. `storageError`: por qué no se pudo abrir el fichero
// de conversaciones, si falló.
// Deja la web siguiendo a los ajustes: con qué buscador y con qué clave, y las
// búsquedas de prueba que se piden desde la pantalla de ajustes.
void connectWebSettings(hexcore::WebClient& web, hexcore::Settings& settings);

// `memory`: la memoria entre conversaciones, si la hay; sigue a los ajustes
// (encendida o no) y sale en Configuración › Memoria. La personalidad de los
// ajustes pasa a la sesión aquí también. `remote`: el acceso desde el móvil,
// si lo hay; sigue a los ajustes (sus interruptores, la web, el idioma) y sale
// en Configuración › Acceso externo. `hidden`: la ventana se crea sin
// enseñarla (Hex abierto en segundo plano al iniciar sesión).
void loadMainWindow(QQmlApplicationEngine& engine, hexcore::ChatSession& chat, hexcore::Settings& settings,
                    const QString& storageError = {}, hexcore::memory::MemoryService* memory = nullptr,
                    hexcore::RemoteServer* remote = nullptr, bool hidden = false);

// Une los avisos de Hex (`HexHost::notices`) con quien los enseña, y le cuenta al
// que despierta al agente cuándo se está usando la ventana.
class Background;
void connectNotices(QQmlApplicationEngine& engine, Background& background);

// Tras `loadMainWindow`: lanza el motor con lo que digan los ajustes (o lo que
// se dio al abrir, `--model`). Un modelo de imagen no se carga para conversar:
// devuelve false sin lanzar nada, igual que sin motor o sin modelo elegidos.
// Con `waitForUse`, el modelo no se carga hasta que se empieza a escribir.
bool startChat(QQmlApplicationEngine& engine, hexcore::ChatSession& chat, hexcore::Settings& settings,
               bool waitForUse = false);

}
