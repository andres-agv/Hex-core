#pragma once

#include <QString>

namespace hexui {

// El registro de la aplicación, para saber qué pasó si se cuelga o se cierra:
// los avisos de Qt, lo que dice el motor por stderr, los cambios de estado de
// la conversación y si la interfaz deja de responder. Va a `path` (la
// ejecución anterior se queda en `path` + ".1"); no guarda el texto de los
// mensajes. Llamarla una vez, desde el hilo principal, con la aplicación ya creada.
void startLog(const QString& path);

// Vigila el hilo de la interfaz: si pasa más de unos segundos sin atender sus
// eventos lo apunta en el registro, y cuando vuelve a responder, cuánto tardó.
void watchInterface();

}
