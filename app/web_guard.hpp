#pragma once

#include <QObject>
#include <QSet>
#include <QUrl>

namespace hexui {

// Lo que puede pedir lo que corre en WebEngine dentro del panel lateral. Hay
// dos clases de página, cada una con su perfil y sus reglas, y no se mezclan:
//
// - Un HTML del equipo (`PanelHtml`), que ha escrito el modelo o ha salido de
//   cualquier sitio. Ve ficheros; a Internet solo va a por piezas (imágenes,
//   una biblioteca) y solo si la web está permitida; no cambia de página.
// - Una página de Internet (`PanelWeb`). Va por Internet; nunca ve ficheros.
//
// Ninguna llega a este equipo ni a la red de casa (`hexcore::isHomeAddress`),
// salvo el sitio que la persona escriba ella misma en la barra.
class WebGuard : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    // El perfil (`WebEngineProfile`) de un HTML del equipo, ya con sus reglas:
    // uno para cada uno, que vive lo que `owner`. `setNetwork` las cambia.
    Q_INVOKABLE static QObject* fileProfile(QObject* owner, bool network);
    Q_INVOKABLE static void setNetwork(QObject* profile, bool network);
    // El de las páginas de Internet: uno para todas las de la ventana, que
    // comparten la sesión. Se crea con la primera. Ninguno guarda nada en el
    // disco: al cerrar Hex no queda ni sesión ni cookies.
    Q_INVOKABLE static QObject* browserProfile(QObject* view);
    // La persona ha escrito esa dirección: si es de casa, ese sitio vale.
    Q_INVOKABLE static void trust(QObject* profile, const QUrl& url);

    // Las reglas, sin navegador, para las pruebas.
    static bool fileMayAsk(const QUrl& url, bool mainFrame, bool network);
    // `initiator`: la página que lo pide; vacío si no es ninguna (la persona) o
    // si no dice cuál es.
    static bool browserMayAsk(const QUrl& url, const QUrl& initiator, bool mainFrame, const QSet<QString>& trusted);
    // Cómo se apunta un sitio de casa en `trusted`: nombre y puerto.
    static QString site(const QUrl& url);
};

}
