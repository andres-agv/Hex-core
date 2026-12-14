#include "hexcore/remote/account_gate.hpp"

namespace hexcore {

AccountGate::AccountGate(RemoteDevices* devices, QObject* parent) : QObject(parent), m_devices(devices) {}

void AccountGate::setAccount(RemoteAccount* account) {
    if (m_account)
        disconnect(m_account, nullptr, this, nullptr);
    m_account = account;
    m_hadAccount = account && account->exists();
    if (!account)
        return;
    // Lo que entró sin cuenta, o con otra contraseña, ya no vale.
    if (!m_hadAccount)
        m_devices->clear();
    connect(account, &RemoteAccount::replaced, this, [this] { m_devices->clear(); });
    connect(account, &RemoteAccount::changed, this, [this] {
        const bool now = m_account->exists();
        if (now && !m_hadAccount)
            m_devices->clear();
        m_hadAccount = now;
    });
}

void AccountGate::enter(const QString& user, const QString& password, bool create, bool fromHome, const QString& peer,
                        QObject* context, std::function<void(const Outcome&)> done) {
    if (!m_account)
        return done({});
    if (!m_account->exists()) {
        // Sin cuenta: la crea el primero que llega, y solo desde casa.
        if (!create)
            return done({Entry::Setup, {}, 0});
        if (!fromHome)
            return done({Entry::SetupHome, {}, 0});
        const QString problem = RemoteAccount::problem(user, password);
        if (!problem.isEmpty())
            return done({Entry::Bad, problem, 0});
        m_account->create(user, password);
        return done({});
    }
    m_account->checkAsync(user, password, peer, context, [done](RemoteAccount::Result result, int seconds) {
        if (result == RemoteAccount::Result::Wait)
            done({Entry::Wait, {}, seconds});
        else if (result == RemoteAccount::Result::Wrong)
            done({Entry::Wrong, {}, 0});
        else
            done({});
    });
}

}
