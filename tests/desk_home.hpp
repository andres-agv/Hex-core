#pragma once

// Lo que se crea en el chat va a la mesa, y con ella vacía, a Documentos/Hex. En las
// pruebas, a una carpeta temporal que se borra al acabar: se incluye en las que tienen un
// `ChatSession`.

#include <QTemporaryDir>

inline const QTemporaryDir kDeskHome;
inline const bool kDeskHomeSet = qputenv("HEXCORE_DESK_HOME", kDeskHome.path().toUtf8());
