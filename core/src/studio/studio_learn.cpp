// Studio: saber qué admite un modelo sin generar nada con él.
#include "hexcore/studio/studio.hpp"

namespace hexcore::studio {

namespace {
constexpr int kScoutLimitMs = 30000;
}

bool Studio::remote() const {
    return RuntimeClient::isRemote(m_runtimePath);
}

void Studio::setRuntime(const QString& path) {
    if (path == m_runtimePath)
        return;
    m_runtimePath = path;
    // Otro motor puede abrir lo que el de antes no.
    m_asked.clear();
    m_learnError.clear();
    emit learned();
}

void Studio::connectScout() {
    m_scoutLimit.setSingleShot(true);
    m_scoutLimit.setInterval(kScoutLimitMs);
    connect(&m_scoutLimit, &QTimer::timeout, &m_scout, &RuntimeClient::abort);
    connect(&m_scout, &RuntimeClient::eventReceived, this, [this](const QJsonObject& event) {
        if (event.value(QStringLiteral("type")).toString() == QLatin1String("ready"))
            m_store.keepAnnouncement(m_scouted, event.value(QStringLiteral("model")).toObject());
    });
    connect(&m_scout, &RuntimeClient::ready, &m_scout, &RuntimeClient::shutdown);
    const auto ended = [this] {
        if (m_scout.running())
            return;
        m_scoutLimit.stop();
        emit learned();
    };
    // Con `failed` puede seguir en marcha un momento, o no haber llegado a arrancar.
    connect(&m_scout, &RuntimeClient::failed, this, [this, ended](const QString& reason) {
        m_learnError = reason;
        QTimer::singleShot(0, this, ended);
    });
    connect(&m_scout, &RuntimeClient::stopped, this, ended);
    connect(&m_scout, &RuntimeClient::diagnostic, this,
            [](const QString& line) { qInfo().noquote() << "motor del Estudio (qué admite):" << line; });
}

void Studio::learn(const QString& kind, const QString& model) {
    if (model.isEmpty() || m_runtimePath.isEmpty() || remote() || working() || m_scout.running())
        return;
    if (m_asked.contains(model) || !m_store.announcement(model).isEmpty())
        return;
    if (m_mayLook && !m_mayLook())
        return;   // se vuelve a pedir cuando quien usa la tarjeta acabe
    qInfo().noquote() << "estudio: mirando qué admite el modelo de" << kind;
    m_asked.append(model);
    m_scouted = model;
    m_learnError.clear();
    m_scoutLimit.start();
    m_scout.start(m_runtimePath, {QStringLiteral("--model"), model});
    emit learned();
}

}
