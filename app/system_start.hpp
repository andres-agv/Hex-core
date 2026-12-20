#pragma once

#include <QObject>
#include <QString>

#include "hexcore/settings.hpp"

namespace hexui {

// Abrir Hex al iniciar sesión, en segundo plano (`--background`). En Windows,
// un valor «Hex» en la clave Run del usuario; en Linux, una entrada en
// `~/.config/autostart`. Solo en un Hex instalado: apuntar una compilación
// suelta haría arrancar con el sistema una copia de pruebas.
class SystemStart : public QObject {
    Q_OBJECT
    // Si este Hex se puede apuntar (está instalado). Si no, Ajustes lo dice.
    Q_PROPERTY(bool available READ available CONSTANT)

public:
    // `program`: el Hex que se abre (vacío: ninguno, no se puede). `place`:
    // dónde se apunta: la clave del registro en Windows («HKEY_CURRENT_USER\…»),
    // la carpeta de configuración (`~/.config`) en Linux.
    SystemStart(const QString& program, const QString& place, QObject* parent = nullptr);
    // Los de este Hex: en Windows, el .exe si lo puso el instalador (tiene su
    // desinstalador al lado); en Linux, el AppImage (`APPIMAGE`).
    static QString installedProgram();
    static QString defaultPlace();

    bool available() const { return !m_program.isEmpty(); }
    // Si está apuntado tal cual (con este programa).
    bool isRegistered() const;
    // Lo apunta o lo quita. Sin programa no toca nada: el de otro Hex
    // instalado no es suyo. Devuelve si quedó como se pidió.
    bool apply(bool on) const;
    // Lo deja como digan los ajustes, ahora y cada vez que cambien.
    void follow(hexcore::Settings& settings);

private:
    QString m_program;
    QString m_place;
};

}
