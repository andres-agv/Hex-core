#pragma once

#include <QObject>

namespace hexui {

// El HTML que se enseña en el panel lateral lo ha escrito el modelo o ha
// salido de un fichero cualquiera: corre encerrado. `protect` le pone a su
// perfil de WebEngine el filtro de lo que puede pedir:
//   - ficheros del equipo (él mismo y lo que tenga al lado): sí; sin red no
//     hay por dónde sacarlos;
//   - Internet (imágenes, hojas de estilo, bibliotecas de una CDN): solo si
//     `network`, que es el interruptor de la web del chat, y nunca una
//     dirección de casa ni de este equipo, por su nombre o su número (un
//     nombre de fuera que lleve a un número de casa no se detecta aquí);
//   - cambiar de página: no; los enlaces se abren en el navegador de la
//     persona (eso lo hace `PanelHtml.qml`).
class WebGuard : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    // `profile` es un `WebEngineProfile` de QML. Se puede llamar otra vez
    // para cambiar `network`.
    Q_INVOKABLE static void protect(QObject* profile, bool network);
    // Lo que se le contesta a una petición: vale para las pruebas sin navegador.
    static bool allows(const QUrl& url, bool mainFrame, bool network);
};

}
