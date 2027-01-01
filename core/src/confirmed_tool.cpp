#include "hexcore/confirmed_tool.hpp"

namespace hexcore {

ConfirmedTool::ConfirmedTool(QObject* parent) : AsyncTool(parent) {}

// Por si quien hereda no lo hizo; a estas alturas sus miembros ya no existen.
ConfirmedTool::~ConfirmedTool() {
    stopWork();
}

QString ConfirmedTool::declined() const {
    return QStringLiteral("Nothing was changed: the person did not allow it. Do not ask again; tell them briefly "
                          "that nothing was done.");
}

void ConfirmedTool::run(const ToolCall& call, const ToolContext&) {
    Work work;
    work.stop = begin();
    const Back back = backToTool();
    m_call = call;
    work.say = [](const QString&) {};
    this->work([this, back, call, work] {
        ToolPermission ask;
        QString error;
        const bool ok = prepare(call, work, &ask, &error);
        back([this, call, ok, ask, error] {
            if (!ok) {
                emit finished(failure(call, error));
                return;
            }
            m_waiting = true;
            if (ask.granted) {
                permit(true);
                return;
            }
            emit permissionNeeded(ask);
        });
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
    const Back back = backToTool();
    m_performing = true;
    Work work;
    work.stop = stop();
    const QString kind = activityKind();
    work.say = [this, back, kind](const QString& text) {
        back([this, text, kind] { emit activity({text, kind}); });
    };
    this->work([this, back, call, work] {
        ToolResult result = resultFor(call);
        bool failed = false;
        result.text = perform(call, work, &failed);
        result.failed = failed;
        performed(call, &result);
        back([this, result] {
            m_performing = false;
            emit finished(result);
        });
    });
}

void ConfirmedTool::cancel() {
    m_waiting = false;
    m_performing = false;
    AsyncTool::cancel();
}

// Haciendo ya lo permitido: se le pide parar, pero su resultado sigue yendo al
// turno (`perform` dice qué quedó hecho y qué se deshizo).
void ConfirmedTool::wrapUp() {
    if (!m_performing) {
        cancel();
        return;
    }
    askStop();
}

}
