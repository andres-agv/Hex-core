#pragma once

// Lo que los comandos del modelo dejaron en marcha (un servidor, una
// compilación que pasó de los 30 segundos), para el lateral: qué es, desde
// cuándo, su salida y un botón para pararlo si el modelo se lía.

#include <QObject>
#include <QTimer>
#include <QVariantList>

namespace hexcore {

class BackgroundTasks : public QObject {
    Q_OBJECT
    // Cada uno: {pid, command, log, started (fecha)}; del más antiguo al más nuevo.
    Q_PROPERTY(QVariantList tasks READ tasks NOTIFY tasksChanged)

public:
    explicit BackgroundTasks(QObject* parent = nullptr);

    QVariantList tasks() const { return m_tasks; }
    // Lo para con todo lo que haya abierto.
    Q_INVOKABLE void stop(qint64 pid);
    // Vuelve a mirar ya (si no, cada dos segundos).
    Q_INVOKABLE void refresh();

signals:
    void tasksChanged();

private:
    QVariantList m_tasks;
    QTimer m_timer;
};

}
