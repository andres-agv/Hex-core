#pragma once

#include "hexcore/memory/fact_rules.hpp"
#include "hexcore/memory/memory_types.hpp"
#include "hexcore/past_talk.hpp"

#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>

// Los recuerdos en disco, en `memory.db` junto a `conversations.db`. Fichero
// propio a propósito: la memoria nunca escribe en las conversaciones ni cambia
// su esquema, así que un Hex sin memoria las sigue abriendo, y borrar
// `memory.db` deja la memoria a cero sin tocar nada más.
//
// Reglas que garantiza este almacén (y prueba `MemoryStoreTest`):
//  - Una clave (sujeto, atributo) puede tener varios `Confirmed`: quien tiene
//    dos hermanas guarda el nombre de cada una. Un valor distinto convive con
//    lo que hay; uno igual es un duplicado y no entra.
//  - Solo una corrección («ya no…, ahora…») o editar un recuerdo sustituye: el
//    corregido pasa a `Superseded` en la misma transacción.
//  - Lo que propone el extractor entra como `Candidate`; solo lo pedido por la
//    persona («recuerda que…»), lo escrito por ella o lo que apunta el modelo
//    con sus palabras (`addNote`) entra `Confirmed`.
namespace hexcore::memory {

// Un trabajo de la cola (extraer de un mensaje; más adelante, resumir).
struct Job {
    enum class State { Pending, Running, Done, Failed };
    qint64 id = 0;
    QString kind;  // "extract"
    qint64 conversationId = 0;
    qint64 messageId = 0;
    State state = State::Pending;
    int attempts = 0;
    QString error;
    QDateTime createdAt;
};

class MemoryStore {
public:
    MemoryStore();
    ~MemoryStore();
    MemoryStore(const MemoryStore&) = delete;
    MemoryStore& operator=(const MemoryStore&) = delete;

    // Abre o crea el fichero. `:memory:` vale para pruebas. Los trabajos que
    // quedaron a medias (Hex se cerró) vuelven a la cola.
    bool open(const QString& path, QString* error = nullptr);
    bool isOpen() const;
    void close();

    // --- Hechos ---

    // Todos los hechos, del más nuevo al más antiguo.
    QList<Fact> facts() const;
    QList<Fact> facts(FactState state) const;
    // 0 si no existe.
    Fact fact(qint64 id) const;

    // Una propuesta del extractor sobre `message` (lo que escribió la persona).
    // La juzga (`judge`) contra lo que ya hay y, si vale, la guarda: pedida por
    // la persona, confirmada (y si corrige, sustituye al que corrige); deducida,
    // como candidato. Devuelve el id nuevo o 0, y el veredicto en `verdict`.
    // `now` es para las pruebas.
    qint64 propose(const Proposal& proposal, const QString& message, qint64 conversationId, qint64 messageId,
                   Verdict* verdict = nullptr, const QDateTime& now = {});

    // Uno escrito por la persona en Configuración: entra confirmado, con lo
    // que escribió como cita. No sustituye a nada (para eso, `edit`).
    qint64 addManual(const QString& subject, const QString& attribute, const QString& value,
                     const QString& sentence, const QDateTime& now = {});
    // Lo que pidió recordar, con su frase tal cual: cuando el extractor no sacó
    // nada de ella. Entra confirmado. 0 si ya hay uno vigente que dice lo mismo.
    qint64 addLiteral(const QString& sentence, qint64 conversationId, qint64 messageId, const QDateTime& now = {});
    // Una nota de su ficha, con palabras suyas: `origin` dice si la pidió ella o
    // la apuntó el modelo. Con `replaces`, sustituye a ese. 0 si ya está.
    qint64 addNote(const QString& sentence, Section section, bool important, FactOrigin origin, qint64 replaces,
                   qint64 conversationId, qint64 messageId, const QDateTime& now = {});
    // Cambia uno confirmado: el viejo pasa a sustituido y entra el nuevo, manual.
    qint64 edit(qint64 id, const QString& value, const QString& sentence, const QDateTime& now = {});

    // Corrige cómo está escrito uno confirmado: sigue siendo el mismo, de quien
    // era y de su mensaje. Que solo cambien las erratas lo mira quien llama.
    bool respell(qint64 id, const QString& sentence);

    // Hacer prioritario uno confirmado, o dejar de hacerlo, y su apartado. Lo
    // hereda el que lo sustituya.
    bool setPriority(qint64 id, bool priority);
    bool setSection(qint64 id, Section section);

    // La persona dice que sí a un candidato. Si era una corrección, sustituye
    // al que corregía, si sigue vigente.
    bool confirm(qint64 id, const QDateTime& now = {});
    // La persona lo descarta.
    bool reject(qint64 id);
    // Olvidar: borra el hecho y su historial (lo que sustituyó).
    bool forget(qint64 id);
    // Olvidar todo. Lo dicho hasta entonces tampoco vuelve por `recall`.
    bool forgetAll();

    // Los mensajes que dicen algo que la persona pidió olvidar: solo cuáles son.
    // `recall` no los enseña, ni a ellos ni a su respuesta.
    void hideMessage(qint64 messageId, qint64 conversationId);
    // Todos o ninguno.
    bool hideMessages(const QList<MessagePlace>& messages);
    QSet<qint64> hiddenMessages() const;
    // Cuándo se olvidó todo; sin valor si nunca.
    QDateTime forgottenUntil() const;

    // Los candidatos creados desde `since` (para la cuota diaria).
    int candidatesSince(const QDateTime& since) const;
    // Los candidatos sin respuesta desde antes de `before` pasan a rechazados.
    int expireCandidates(const QDateTime& before);

    // Se borró una conversación: sus hechos se quedan (llevan la cita copiada)
    // y pierden el enlace.
    void conversationRemoved(qint64 conversationId);

    // Se le dieron al modelo: cuenta las veces que entraron en el bloque. No
    // dice que sirvieran, así que no vale para ordenar (`memoryBlock`).
    void markUsed(const QList<qint64>& ids, const QDateTime& now = {});

    // --- Cola ---

    // Encola un trabajo; si ya existe uno igual (tipo y mensaje), no hace nada.
    // Devuelve su id (el nuevo o el que ya había); 0 si falla.
    qint64 enqueue(const QString& kind, qint64 conversationId, qint64 messageId);
    // El primer pendiente, en orden; id 0 si no hay.
    Job nextJob() const;
    Job job(qint64 id) const;
    void startJob(qint64 id);
    void finishJob(qint64 id);
    // Falló: cuenta un intento; con `maxAttempts` gastados queda `Failed`.
    void failJob(qint64 id, const QString& error, int maxAttempts = 3);
    // Se apartó para dejar paso a la persona: vuelve a pendiente sin gastar intento.
    void yieldJob(qint64 id);

private:
    qint64 insert(const Fact& fact);
    bool supersede(qint64 id, const QDateTime& when);
    qint64 writeManual(const QString& subject, const QString& attribute, const QString& value,
                       const QString& sentence, qint64 replaces, const QDateTime& now);
    QList<Fact> query(const QString& where, const QVariantList& values) const;

    QString m_connection;
};

QString jobStateName(Job::State state);

}
