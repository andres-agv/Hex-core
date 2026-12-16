#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace hexcore {

// Un programa instalado, como sale en el menú del sistema.
struct InstalledApp {
    // «Calculadora», «Steam»: el nombre que ve la persona, en su idioma.
    QString name;
    // Con qué se abre. En Windows, su nombre dentro de `shell:AppsFolder` (el
    // id de una app de la tienda o la ruta de un programa); en Linux, la ruta
    // de su fichero .desktop.
    QString id;
    bool operator==(const InstalledApp&) const = default;
};

// Los programas que la persona ve en el menú del sistema. En Windows, los de
// «Todas las aplicaciones» del menú Inicio (la carpeta `shell:AppsFolder`, que
// junta los de escritorio y los de la tienda); en Linux, los .desktop de las
// carpetas `applications` de XDG que no van ocultos ni en una terminal. En los
// demás sistemas, ninguno. Tarda unas décimas: se llama fuera de la ventana.
QList<InstalledApp> installedApps();

// Lo abre como si la persona lo pulsara en el menú, sin argumentos. false y
// el porqué si no se pudo.
bool launchApp(const InstalledApp& app, QString* why);

// De un fichero .desktop, el programa que ofrece (`app`, con la ruta como id)
// y su orden (`Exec`, sin los códigos de campo). false si no es un programa
// que se enseñe: otro `Type`, `NoDisplay`, `Hidden`, para una terminal o sin
// orden. `locale`, como «es_ES»: el nombre en ese idioma si lo trae.
bool desktopEntry(const QString& path, const QString& locale, InstalledApp* app, QStringList* command);

}
