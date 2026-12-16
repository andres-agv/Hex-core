#pragma once

#include <QString>
#include <QStringList>

namespace hexcore {

// Lo que es de Hex: su carpeta de datos (ajustes, conversaciones), los modelos,
// el motor y donde está instalado. Las herramientas del agente no lo mandan a
// la papelera, no lo borran ni lo mueven, y al medir carpetas lo señalan para
// que el modelo no proponga quitarlo. Los modelos se quitan desde Ajustes.

// Las pone quien arranca Hex (siguiendo a los ajustes); la carpeta del
// programa va siempre. También valen ficheros sueltos (el modelo puesto). Se
// puede llamar desde cualquier hilo.
void setOwnFolders(const QStringList& folders);
QStringList ownFolders();

// La ruta es de Hex (está en una de esas carpetas) o tiene dentro algo de Hex.
bool touchesHex(const QString& path);
// La ruta está dentro de una carpeta de Hex (o es una).
bool insideHex(const QString& path);

}
