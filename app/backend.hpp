#pragma once

#include <QLocale>
#include <QQmlApplicationEngine>

#include "hexcore/chat_session.hpp"

namespace hexui {

// Instala la traducción de la interfaz para ese idioma. Los textos del código
// están en inglés, así que sin traducción se ven en inglés. Devuelve si la hay.
bool installTranslation(const QLocale& locale);

// Carga la ventana principal sobre esa sesión de chat. `configured` dice si se
// indicó motor y modelo al lanzar; `storageError`, por qué no se pudo abrir el
// fichero de conversaciones, si falló.
void loadMainWindow(QQmlApplicationEngine& engine, hexcore::ChatSession& chat, bool configured,
                    const QString& storageError = {});

}
