#pragma once

#include <QString>

namespace hexui {

// El nombre con que Hex se presenta al escritorio de Linux: el de su `.desktop`,
// su icono y su ventana (`QGuiApplication::setDesktopFileName`). Si no casan, la
// barra de tareas y el lanzador ponen un icono genérico.
inline constexpr char kDesktopId[] = "hex-core";

// Registra un AppImage en el escritorio del usuario, como hace un instalador:
// `<dataHome>/applications/hex-core.desktop` (que abre `appImage`) y el icono en
// `<dataHome>/icons/hicolor/256x256/apps/hex-core.png`. `dataHome` es
// `~/.local/share`. Solo escribe lo que cambia (si el AppImage se movió, la
// entrada apunta al sitio nuevo). Si no puede, dice por qué en `error`.
bool installDesktopEntry(const QString& appImage, const QString& dataHome, QString* error = nullptr);

// Que el escritorio abra Hex al iniciar sesión, en segundo plano
// (`--background`): `<configHome>/autostart/hex-core.desktop`, que abre
// `program`. `configHome` es `~/.config`. Solo escribe si cambia.
bool installAutostartEntry(const QString& program, const QString& configHome, QString* error = nullptr);
// Quita esa entrada, si está. Devuelve si ya no queda.
bool removeAutostartEntry(const QString& configHome);
// Si está puesta (para `program`, si se da).
bool hasAutostartEntry(const QString& configHome, const QString& program = {});

}
