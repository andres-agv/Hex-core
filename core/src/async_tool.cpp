#include "hexcore/async_tool.hpp"

namespace hexcore {

AsyncTool::AsyncTool(QObject* parent) : ChatTool(parent) {
    m_pool.setMaxThreadCount(1);
}

// Por si quien hereda no lo hizo; a estas alturas sus miembros ya no existen.
AsyncTool::~AsyncTool() {
    AsyncTool::cancel();
    m_pool.waitForDone();
}

void AsyncTool::cancel() {
    ++m_run;
    if (m_stop)
        m_stop->store(true);
}

AsyncTool::Stop AsyncTool::begin() {
    cancel();
    m_stop = std::make_shared<std::atomic_bool>(false);
    return m_stop;
}

AsyncTool::Back AsyncTool::backToTool() {
    const quint64 run = m_run;
    return [this, run](std::function<void()> then) {
        QMetaObject::invokeMethod(this, [this, run, then = std::move(then)] {
            if (run == m_run)
                then();
        }, Qt::QueuedConnection);
    };
}

void AsyncTool::work(std::function<void()> job) {
    m_pool.start(std::move(job));
}

void AsyncTool::askStop() {
    if (m_stop)
        m_stop->store(true);
}

void AsyncTool::stopWork() {
    cancel();
    m_pool.waitForDone();
}

}
