#pragma once

#include "hexcore/memory/memory_hooks.hpp"
#include "hexcore/memory/memory_store.hpp"
#include "hexcore/past_talk.hpp"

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
// funciones que necesita se las da `attachMemory` (memory_wiring.hpp).
//
// Lo que entra: lo que la persona escribe aquí, lo que el modelo apunta en su
// ficha mientras conversa (`takeNote`) y, de red por si no lo hace, lo que ella
// pide recordar («recuerda que…»): de esos mensajes saca algo el extractor y,
// si no saca nada, se guarda su frase tal cual (`literalRequest`).
namespace hexcore::memory {

class MemoryService : public QObject, public MemoryHooks {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool available READ available CONSTANT)
    // Los confirmados: los prioritarios primero y, en cada grupo, del más nuevo
    // al más antiguo. Cada uno: id, sentence, quote, origin (explicit, extracted,
    // manual), conversation (0 si no hay), confirmedAt, section (about, habits,
    // likes, dislikes o vacío), priority (prioritario), always (es de quién es
    // la persona: va siempre, prioritario o no) y fits (el modelo elegido lo
    // tiene delante).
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

    // Lo que se dijo en otras conversaciones, con alguna palabra que empiece
    // así, las conversaciones de unos días, lo que pesa cada palabra y todos los
    // mensajes que llevan todas las palabras (para olvidarlos).
    using FindTalks = std::function<QList<PastTalk>(const QStringList& words, const TalkFilter& filter)>;
    using ListTalks = std::function<QList<PastTalk>(const TalkFilter& filter)>;
    using WeighWords = std::function<QList<double>(const QStringList& words)>;
    using FindMessages = std::function<QList<MessagePlace>(const QStringList& words)>;

    // El almacén es de quien llama y debe vivir más que el servicio.
    explicit MemoryService(MemoryStore* store, QObject* parent = nullptr);

    void setRunner(Runner run, ReadyCheck ready);
    void setMessageReader(MessageReader read);
    void setArchive(FindTalks find, ListTalks list, WeighWords weigh, FindMessages saying);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    bool available() const { return m_store && m_store->isOpen(); }
    bool working() const;

    QVariantList factsForView() const;
    // Configuración › Memoria. Lo que escribe la persona entra confirmado.
    Q_INVOKABLE bool add(const QString& text);
    Q_INVOKABLE bool edit(qint64 id, const QString& text);
    // Lo mismo, con su apartado (`sectionName`; vacío, ninguno).
    Q_INVOKABLE bool revise(qint64 id, const QString& text, const QString& section);
    Q_INVOKABLE bool forget(qint64 id);
    Q_INVOKABLE bool setPriority(qint64 id, bool priority);
    Q_INVOKABLE bool forgetAll();

    // MemoryHooks
    QString contextFor(qint64 conversation, int contextTokens) override;
    void turnSaved(qint64 conversation, qint64 userMessage) override;
    QString closingNote(bool notes) override;
    bool keepsMessage(const QString& personMessage) override;
    QString noteFor(const QString& personMessage) override;
    QString matchingFor(const QString& personMessage, const QString& shown) override;
    bool takesNotes() const override { return m_enabled && available(); }
    NoteAnswer takeNote(const Note& note, const PersonMessage& from) override;
    NoteAnswer fixNote(const QString& fixed, const PersonMessage& from) override;
    NoteAnswer dropNote(const QString& what, const PersonMessage& from) override;
    NoteAnswer recall(const RecallRequest& request) override;

    // El contexto del modelo elegido: de él sale cuántos recuerdos caben. 0:
    // aún no se sabe y no cambia nada.
    void setContextTokens(int tokens);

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
    // Los confirmados, en el orden en que entran en el bloque.
    QList<Fact> ordered() const;
    // Los de `facts` que el modelo elegido tiene siempre delante (`alwaysKnown`, los que quepan); sin tope si
    // aún no se sabe cuál.
    QList<qint64> inBlock(const QList<Fact>& facts) const;
    // La frase de la persona, tal cual, si `message` la pide guardar.
    void saveLiteral(const QString& message, const Job& job);
    // Olvida ese recuerdo y esconde de `recall` los mensajes que lo dicen; las
    // conversaciones no se tocan.
    bool erase(qint64 id);
    // `talks` sin lo que la persona pidió olvidar.
    QList<PastTalk> withoutForgotten(const QList<PastTalk>& talks) const;

    MemoryStore* m_store = nullptr;
    Runner m_run;
    ReadyCheck m_ready;
    MessageReader m_read;
    FindTalks m_find;
    ListTalks m_list;
    WeighWords m_weigh;
    FindMessages m_saying;
    bool m_enabled = true;
    qint64 m_job = 0;     // el trabajo en marcha
    QString m_turn;       // su turno de fondo
    QString m_message;    // el mensaje del que se extrae
    bool m_scheduled = false;
    bool m_forgot = false;   // el mensaje en curso pidió olvidar, y se hizo
    int m_contextTokens = 0;
};

}
