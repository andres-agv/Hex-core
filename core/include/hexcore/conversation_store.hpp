#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

namespace hexcore {

struct ConversationSummary {
    qint64 id = 0;
    QString title;
    QDateTime updatedAt;
};

struct StoredMessage {
    qint64 id = 0;
    QString role;        // "user" o "assistant"
    QString text;
    // Cómo acabó, si no fue de la forma normal: "cancelled", "max_tokens",
    // "context_full" o el texto de un error.
    QString note;
    // false: se enseña, pero no forma parte de lo que el modelo llegó a procesar
    // (un turno rechazado). No se le vuelve a enviar.
    bool inContext = true;
    QDateTime createdAt;
};

// Las conversaciones en disco, en un fichero SQLite. Guarda todo lo que se dijo,
// completo y en orden, con su fecha: es también lo que una capa de memoria leerá
// más adelante, así que aquí no se resume ni se recorta nada.
class ConversationStore {
public:
    ConversationStore();
    ~ConversationStore();
    ConversationStore(const ConversationStore&) = delete;
    ConversationStore& operator=(const ConversationStore&) = delete;

    // Abre o crea el fichero. `:memory:` vale para pruebas.
    bool open(const QString& path, QString* error = nullptr);
    bool isOpen() const;

    // `model` es la arquitectura con la que se empezó la conversación.
    qint64 createConversation(const QString& title, const QString& model);
    // De la más reciente a la más antigua.
    QList<ConversationSummary> conversations() const;
    QList<StoredMessage> messages(qint64 conversation) const;
    void removeConversation(qint64 conversation);

    // Devuelve el id del mensaje, o 0 si no se pudo guardar.
    qint64 appendMessage(qint64 conversation, const QString& role, const QString& text);
    void updateMessage(qint64 message, const QString& text, const QString& note, bool inContext);

private:
    QString m_connection;
};

}
