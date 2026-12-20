#include "hexcore/background_tasks.hpp"

#include <QVariantMap>

#include "background_command.hpp"

namespace hexcore {

BackgroundTasks::BackgroundTasks(QObject* parent) : QObject(parent) {
    m_timer.setInterval(2000);
    connect(&m_timer, &QTimer::timeout, this, &BackgroundTasks::refresh);
    m_timer.start();
    refresh();
}

void BackgroundTasks::refresh() {
    QVariantList tasks;
    for (const detail::BackgroundTask& task : detail::runningInBackground())
        tasks.append(QVariantMap{{QStringLiteral("pid"), task.pid},
                                 {QStringLiteral("command"), task.command},
                                 {QStringLiteral("log"), task.log},
                                 {QStringLiteral("started"), task.started}});
    if (tasks == m_tasks)
        return;
    m_tasks = tasks;
    emit tasksChanged();
}

void BackgroundTasks::stop(qint64 pid) {
    detail::stopInBackground(pid);
    refresh();
}

}
