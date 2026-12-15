#pragma once

#include <QObject>
#include <QUrl>

namespace hexui {

// Lo que las pantallas necesitan saber de un enlace para decidir dónde se abre
// (lo decide `FileActions.openLink`).
class Links : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    // Una página de Internet: ni un fichero, ni un correo, ni algo de casa.
    Q_INVOKABLE static bool isPublicPage(const QUrl& url);
    // La persona lo pide fuera: pulsa con Ctrl (Cmd en un Mac).
    Q_INVOKABLE static bool wantsOutside();
    // Lo que escribe en la barra (ver `hexcore::addressFromText`).
    Q_INVOKABLE static QUrl typed(const QString& text);
};

}
