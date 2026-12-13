#include "hexcore/confirmed_tool.hpp"

namespace hexcore {

ConfirmedTool::ConfirmedTool(QObject* parent) : ChatTool(parent) {
    m_pool.setMaxThreadCount(1);
}

// Por si quien hereda no lo hizo; a estas alturas sus miembros ya no existen.
ConfirmedTool::~ConfirmedTool() {
    stopWork();
}

void ConfirmedTool::stopWork() {
    cancel();
    m_pool.waitForDone();
}

QString ConfirmedTool::declined() const {
    return QStringLiteral("Nothing was changed: the person did not allow it. Do not ask again; tell them briefly "
                          "that nothing was done.");
}

void ConfirmedTool::run(const ToolCall& call, const ToolContext&) {
    cancel();
    const quint64 run = m_run;
    m_call = call;
    Work work;
    work.stop = m_stop = std::make_shared<std::atomic_bool>(false);
    work.say = [](const QString&) {};
    m_pool.start([this, run, call, work] {
        ToolPermission ask;
        QString error;
        const bool ok = prepare(call, work, &ask, &error);
        QMetaObject::invokeMethod(this, [this, run, call, ok, ask, error] {
            if (run != m_run)
                return;
            if (!ok) {
                emit finished(failure(call, error));
                return;
            }
            m_waiting = true;
            emit permissionNeeded(ask);
        }, Qt::QueuedConnection);
    });
}

void ConfirmedTool::permit(bool allowed) {
    if (!m_waiting)
        return;
    m_waiting = false;
    const ToolCall call = m_call;
    if (!allowed) {
        ToolResult result = resultFor(call);
        result.declined = true;
        result.text = declined();
        emit finished(result);
        return;
    }
    const quint64 run = m_run;
    m_performing = true;
    Work work;
    work.stop = m_stop;
    const QString kind = activityKind();
    work.say = [this, run, kind](const QString& text) {
        QMetaObject::invokeMethod(this, [this, run, text, kind] {
            if (run == m_run)
                emit activity({text, kind});
        }, Qt::QueuedConnection);
    };
    m_pool.start([this, run, call, work] {
        ToolResult result = resultFor(call);
        bool failed = false;
        result.text = perform(call, work, &failed);
        result.failed = failed;
        QMetaObject::invokeMethod(this, [this, run, result] {
            if (run != m_run)
                return;
            m_performing = false;
            emit finished(result);
        }, Qt::QueuedConnection);
    });
}

void ConfirmedTool::cancel() {
    ++m_run;
    m_waiting = false;
    m_performing = false;
    if (m_stop)
        m_stop->store(true);
}

// Haciendo ya lo permitido: se le pide parar, pero su resultado sigue yendo al
// turno (`perform` dice qué quedó hecho y qué se deshizo).
void ConfirmedTool::wrapUp() {
    if (!m_performing) {
        cancel();
        return;
    }
    if (m_stop)
        m_stop->store(true);
}

}
