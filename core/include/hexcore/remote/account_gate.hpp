#pragma once

#include <QObject>
#include <QString>

#include <functional>

#include "hexcore/remote/remote_account.hpp"
#include "hexcore/remote/remote_devices.hpp"

namespace hexcore {

// La puerta de la cuenta, la misma para todo lo que este Hex sirve a otros
// aparatos (el móvil, el motor prestado): quién puede crearla, cómo se entra
// con ella y qué pasa con los aparatos ya emparejados cuando cambia. Cada
// servidor la tiene con su lista de aparatos y solo traduce el resultado a su
// protocolo. Sin cuenta puesta (`setAccount`; pruebas) se entra sin nada.
class AccountGate : public QObject {
    Q_OBJECT
public:
    // `devices`: los emparejados por este servidor; vive más que la puerta.
    explicit AccountGate(RemoteDevices* devices, QObject* parent = nullptr);

    void setAccount(RemoteAccount* account);
    RemoteAccount* account() const { return m_account; }
    // Se puede entrar ya: hay cuenta, o no hace falta. Mientras no, ninguna
    // clave vale: hay que crear la cuenta antes.
    bool open() const { return !m_account || m_account->exists(); }

    enum class Entry {
        Ok,          // dentro: se le puede dar su clave
        Setup,       // no hay cuenta y no pidió crearla
        SetupHome,   // no hay cuenta y solo se crea desde casa
        Bad,         // el usuario o la contraseña nuevos no valen (`detail`: cuál)
        Wrong,       // no son los de la cuenta
        Wait,        // demasiados intentos (`seconds`)
    };
    struct Outcome {
        Entry entry = Entry::Ok;
        QString detail;
        int seconds = 0;
    };

    // Entra con la cuenta, o la crea si no la hay (`create`; solo `fromHome`).
    // `done` llega enseguida o, cuando hay que comprobar la contraseña (tarda,
    // va fuera de este hilo), más tarde y solo si `context` sigue vivo: quien
    // llama mira entonces si quien preguntó sigue ahí.
    void enter(const QString& user, const QString& password, bool create, bool fromHome, const QString& peer,
               QObject* context, std::function<void(const Outcome&)> done);

private:
    RemoteDevices* m_devices;
    RemoteAccount* m_account = nullptr;
    bool m_hadAccount = false;
};

}
