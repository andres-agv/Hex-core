#pragma once

#include "hexcore/memory/memory_hooks.hpp"
#include "hexcore/memory/memory_store.hpp"

#include <QJsonArray>
#include <QObject>
#include <QSet>
#include <QVariantList>

#include <functional>

// La memoria en marcha: lo que `ChatSession` ve por `MemoryHooks` y lo que la
// ventana ve en Configuración › Memoria.
//
// Trabaja fuera del turno: tras un turno guardado solo encola; los trabajos
// corren de uno en uno cuando el modelo está libre, por un turno de fondo que
// le pide a quien la monta (`setRunner`), y se apartan sin gastar intento si
// la persona escribe. No conoce a `ChatSession` ni a `ConversationStore`: las
// tres funciones que necesita se las da `attachMemory` (memory_wiring.hpp).
//
// Fase 1: solo se guarda lo que la persona pide recordar («recuerda que…») y
// lo que escribe aquí. Lo deducido por el modelo (candidatos) es la fase 2.
namespace hexcore::memory {

class MemoryService : public QObject, public MemoryHooks {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool available READ available CONSTANT)
    // Los confirmados, del más nuevo al más antiguo. Cada uno: id, sentence,
    // quote, origin (explicit, extracted, manual), conversation (0 si no hay),
    // confirmedAt.
    Q_PROPERTY(QVariantList facts READ factsForView NOTIFY factsChanged)
    // Trabajos esperando o en marcha.
    Q_PROPERTY(bool working READ working NOTIFY workingChanged)

public:
    // Lanza un turno de fondo: mensajes para la plantilla, tope de respuesta y
    // de razonamiento. Devuelve su id, o vacío si ahora no se puede.
    using Runner = std::function<QString(const QJsonArray& messages, int maxTokens, int thinkingTokens)>;
    using ReadyCheck = std::function<bool()>;
    // El texto de un mensaje guardado; vacío si ya no existe.
    using MessageReader = std::function<QString(qint64 conversation, qint64 message)>;

    // El almacén es de quien llama y debe vivir más que el servicio.
    explicit MemoryService(MemoryStore* store, QObject* parent = nullptr);

    void setRunner(Runner run, ReadyCheck ready);
    void setMessageReader(MessageReader read);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    bool available() const { return m_store && m_store->isOpen(); }
    bool working() const;

    QVariantList factsForView() const;
    // Configuración › Memoria. Lo que escribe la persona entra confirmado.
    Q_INVOKABLE bool add(const QString& text);
    Q_INVOKABLE bool edit(qint64 id, const QString& text);
    Q_INVOKABLE bool forget(qint64 id);
    Q_INVOKABLE bool forgetAll();

    // MemoryHooks
    QString contextFor(qint64 conversation, int contextTokens) override;
    void turnSaved(qint64 conversation, qint64 userMessage) override;
    QString closingNote() override;
    bool keepsMessage(const QString& personMessage) override;

    // Los mensajes de esa conversación de los que salió un recuerdo vigente
    // (para marcarlos en el chat).
    QSet<qint64> rememberedMessages(qint64 conversation) const;

    // Del turno de fondo y de las conversaciones (los conecta `attachMemory`).
    void backgroundFinished(const QString& id, const QString& answer);
    void backgroundFailed(const QString& id, const QString& reason, bool yielded);
    void backgroundAvailable();
    void conversationRemoved(qint64 conversation);

    // Tope de lo que puede escribir el extractor y de lo que puede razonar.
    static constexpr int kExtractTokens = 400;
    static constexpr int kExtractThinking = 0;

signals:
    void enabledChanged();
    void factsChanged();
    void workingChanged();
    // Se guardó un recuerdo que pidió la persona (para avisarle).
    void remembered(const QString& sentence);

private:
    void tryRun();
    void scheduleRun();

    MemoryStore* m_store = nullptr;
    Runner m_run;
    ReadyCheck m_ready;
    MessageReader m_read;
    bool m_enabled = true;
    qint64 m_job = 0;     // el trabajo en marcha
    QString m_turn;       // su turno de fondo
    QString m_message;    // el mensaje del que se extrae
    bool m_scheduled = false;
};

}
