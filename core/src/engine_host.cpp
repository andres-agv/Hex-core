#include "hexcore/engine_host.hpp"

#include "hexcore/turn_prompt.hpp"

#include <utility>

namespace hexcore {

EngineHost::EngineHost(QObject* parent) : QObject(parent) {
    connect(&m_client, &RuntimeClient::ready, this, [this] {
        if (m_client.model().chatTemplateBytes == 0) {
            settle(false, QStringLiteral("el HNF no trae plantilla"));
        } else if (!m_client.model().announcesTokens) {
            settle(false, QStringLiteral("el motor no anuncia los tokens de la plantilla (es anterior a ese cambio)"));
        } else {
            // Aún no está listo para conversar: falta la plantilla.
            m_templateRequest = m_client.requestChatTemplate();
            emit modelChanged();
        }
    });
    connect(&m_client, &RuntimeClient::chatTemplateReceived, this,
            [this](const QString& id, const QString& source) {
        if (id != m_templateRequest)
            return;
        m_templateRequest.clear();
        QString error;
        const bool ok = m_template.load(source, &error);
        settle(ok, ok ? QString() : QStringLiteral("la plantilla del HNF no se pudo interpretar: ") + error);
    });
    connect(&m_client, &RuntimeClient::requestFailed, this,
            [this](const QString& id, const QString& code, const QString& message, const QJsonObject&) {
        if (id.isEmpty() || id != m_templateRequest)
            return;
        m_templateRequest.clear();
        settle(false, message.isEmpty() ? code : message);
    });
    connect(&m_client, &RuntimeClient::failed, this, [this](const QString& reason) {
        // El motor que se está cerrando para lanzar otro, para soltar la
        // memoria o para dejar sitio no cuenta como fallo.
        if (m_restarting || m_unloading || m_releasing)
            return;
        m_wakePending = false;
        emit failed(reason);
    });
    connect(&m_client, &RuntimeClient::stopped, this, [this] {
        if (std::exchange(m_releasing, false)) {
            emit released();
            return;
        }
        if (std::exchange(m_unloading, false) && !m_restarting) {
            // Si mientras se cerraba hizo falta otra vez, se vuelve a cargar ya.
            if (m_wakePending)
                relaunch();
            else
                setAsleep(true);
            return;
        }
        if (std::exchange(m_restarting, false)) {
            launch(m_nextRuntime, m_nextModel, m_nextArguments);
            return;
        }
        emit stopped();
    });
}

void EngineHost::launch(const QString& runtimePath, const QString& modelPath, const QStringList& extraArguments) {
    m_runtimePath = runtimePath;
    m_modelPath = modelPath;
    m_arguments = extraArguments;
    m_wakePending = false;
    m_useTemplate = false;
    m_templateNote.clear();
    emit launching();
    setAsleep(false);
    m_client.start(runtimePath, QStringList{QStringLiteral("--model"), modelPath} + extraArguments);
}

void EngineHost::park(const QString& runtimePath, const QString& modelPath, const QStringList& extraArguments) {
    m_runtimePath = runtimePath;
    m_modelPath = modelPath;
    m_arguments = extraArguments;
    m_wakePending = false;
    m_useTemplate = false;
    m_templateNote.clear();
    m_known = false;
    setAsleep(true);
    emit modelChanged();
}

void EngineHost::restart(const QString& runtimePath, const QString& modelPath, const QStringList& extraArguments) {
    m_wakePending = false;
    if (!running()) {
        m_unloading = false;
        launch(runtimePath, modelPath, extraArguments);
        return;
    }
    // El nuevo se lanza cuando el anterior haya soltado la memoria.
    m_restarting = true;
    m_nextRuntime = runtimePath;
    m_nextModel = modelPath;
    m_nextArguments = extraArguments;
    m_client.shutdown();
}

void EngineHost::unload() {
    if (!canUnload())
        return;
    m_unloading = true;
    m_client.shutdown();
}

void EngineHost::wake() {
    if (m_asleep)
        relaunch();
    else if (m_unloading)
        m_wakePending = true;
}

void EngineHost::release() {
    if (!running()) {
        emit released();
        return;
    }
    m_releasing = true;
    m_client.shutdown();
}

void EngineHost::settle(bool useTemplate, const QString& note) {
    m_useTemplate = useTemplate;
    m_templateNote = note;
    m_keepsReasoning = useTemplate && templateKeepsReasoning(m_template, m_client.model());
    m_known = true;
    // Sin plantilla no hay herramientas ni mesa: que quede el porqué.
    if (!useTemplate)
        qWarning("formatea el motor, sin herramientas ni mesa: %s", qUtf8Printable(note));
    emit modelChanged();
    emit ready();
}

void EngineHost::setAsleep(bool asleep) {
    if (asleep == m_asleep)
        return;
    m_asleep = asleep;
    emit asleepChanged();
}

}
