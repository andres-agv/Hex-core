#pragma once

// `watchers.db`: el registro de los observadores (`hexcore::Watchers`). Fichero
// propio, como la memoria y el Estudio: no toca el de las conversaciones.

#include <QList>
#include <QString>

#include "hexcore/watchers.hpp"

namespace hexcore::detail {

class WatcherStore {
public:
    WatcherStore();
    ~WatcherStore();
    WatcherStore(const WatcherStore&) = delete;
    WatcherStore& operator=(const WatcherStore&) = delete;

    // `:memory:` para no guardar nada.
    bool open(const QString& file, QString* error);
    QList<Watcher> all() const;
    // Lo apunta y devuelve su número; 0 si no se pudo.
    qint64 add(const Watcher& watcher);
    bool update(const Watcher& watcher);
    bool remove(qint64 id);

private:
    QString m_connection;
};

}
