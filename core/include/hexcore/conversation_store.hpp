#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <memory>

#include "hexcore/past_talk.hpp"

class QTemporaryDir;

namespace hexcore {

struct ConversationSummary {
    qint64 id = 0;
    QString title;
    QDateTime updatedAt;
    // Anclada: va arriba de la lista, aparte, sea cual sea su fecha.
    bool pinned = false;
    // En una búsqueda, el trozo de lo que se dijo donde sale lo buscado; vacío
    // si sale en el título.
    QString snippet;
    // De qué modo es: "chat" o "agent". Una conversación no cambia de modo.
    QString mode = QStringLiteral("chat");
    // Las herramientas que se le eligieron, si es de agente (sus ids).
    QStringList tools;
};

// Un documento adjunto a un mensaje: el texto que se le sacó, tal como se le dio
// al modelo. `truncated`: no cabía entero y se le dio solo el principio. Con
// `url` es una fuente de la web leída para ese mensaje, y `name` su título.
struct StoredDocument {
    QString name;
    QString text;
    bool truncated = false;
    QString url;
    // El texto entero, si se recortó. Puede ser un libro: `messages` no lo trae,
    // solo `attachedDocuments`. Vacío en los de antes del esquema 7.
    QString whole;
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
    // Nombres de las imágenes adjuntas dentro del almacén (ver `imagePath`), en su orden.
    QStringList images;
    QList<StoredDocument> documents;
    // De una respuesta que usó herramientas: sus vueltas en JSON (ver
    // `ChatSession`), con lo que devolvió cada llamada. Vacío si no usó ninguna.
    QString tools;
    // Lo que el modelo razonó antes de la respuesta final (lo de antes de cada
    // llamada va en `tools`). Vacío en las guardadas por un Hex anterior.
    QString thinking = {};
};

// La ficha con la que el modelo sigue una conversación compactada: su resumen de
// los mensajes hasta `upTo`, que ya no se le mandan. Los mensajes siguen enteros
// en el almacén. Cada una sustituye a la anterior.
struct ConversationCard {
    QString text;
    qint64 upTo = 0;
    // El último mensaje que había al hacerla: el aviso va debajo de él.
    qint64 shownAfter = 0;
    QDateTime createdAt = {};
};

// Las conversaciones en disco, en un fichero SQLite. Guarda todo lo que se dijo,
// completo y en orden, con su fecha: es también lo que una capa de memoria leerá
// más adelante, así que aquí no se resume ni se recorta nada.
//
// Las imágenes adjuntas se copian a la carpeta `attachments`, junto al fichero,
// con el nombre sacado de su contenido: la misma imagen se guarda una vez. De un
// documento adjunto se guarda el texto, dentro del propio fichero SQLite.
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
    // `mode`: "chat" (lo de siempre) o "agent", con sus herramientas.
    qint64 createConversation(const QString& title, const QString& model,
                              const QString& mode = QStringLiteral("chat"), const QStringList& tools = {});
    // De la más reciente a la más antigua. Con `mode`, solo las de ese modo.
    QList<ConversationSummary> conversations(const QString& mode = {}) const;
    // Una, por su id; con id 0 si no existe.
    ConversationSummary conversation(qint64 id) const;
    // Cambia las herramientas de una conversación de agente. false si no existe.
    bool setConversationTools(qint64 conversation, const QStringList& tools);
    // Las que tienen todas las palabras de `filter` entre el título y lo que se
    // dijo, sin distinguir mayúsculas ni acentos; en el mismo orden. Un filtro
    // vacío las da todas. Con `mode`, solo entre las de ese modo.
    QList<ConversationSummary> search(const QString& filter, const QString& mode = {}) const;
    QList<StoredMessage> messages(qint64 conversation) const;
    // Lo que escribió la persona en ese mensaje; vacío si no existe o no es suyo.
    QString messageText(qint64 conversation, qint64 message) const;
    // Lo que se dijo en las conversaciones del chat con palabras que empiezan
    // así, por parecido: con `all`, todas en un mismo mensaje; si no, alguna. De
    // las que las llevan en el título y no en lo que se dijo, cómo empezaron.
    QList<PastTalk> talksAbout(const QStringList& beginnings, bool all, const TalkFilter& filter = {}) const;
    // Lo que dice cada una de qué va algo: más cuantos menos mensajes la llevan.
    // Siempre más de cero.
    QList<double> rarity(const QStringList& beginnings) const;
    // Todos los que llevan todas esas palabras (`statementWords`: con espacios, es
    // una frase seguida), sin tope ni texto: lo que escribió la persona o, si lo
    // dice la respuesta, a qué contesta. Si lo dice el título, el primero.
    QList<MessagePlace> messagesSaying(const QStringList& words) const;
    // Las conversaciones del chat en las que la persona escribió esos días, de
    // la última a la primera; sin `question` ni lo que se dijo.
    QList<PastTalk> talksOn(const TalkFilter& filter) const;
    void removeConversation(qint64 conversation);
    // Le cambia el título. No la mueve en la lista: renombrarla no es usarla.
    // false si no existe o el título queda vacío.
    bool renameConversation(qint64 conversation, const QString& title);
    // La ancla arriba de la lista o la suelta. Tampoco la mueve por fecha.
    // false si no existe.
    bool pinConversation(qint64 conversation, bool pinned);

    // Devuelve el id del mensaje, o 0 si no se pudo guardar. `images` son nombres
    // devueltos por `importImage`.
    // El mensaje entra entero (con sus imágenes y documentos) o no entra.
    // `note` e `inContext`, como en `StoredMessage`: un turno que empieza se
    // guarda fuera del contexto hasta que haya algo que mandarle al modelo.
    qint64 appendMessage(qint64 conversation, const QString& role, const QString& text,
                         const QStringList& images = {}, const QList<StoredDocument>& documents = {},
                         const QString& note = {}, bool inContext = true);
    bool updateMessage(qint64 message, const QString& text, const QString& note, bool inContext);
    bool setInContext(qint64 message, bool inContext);
    // Guarda las vueltas de herramientas de una respuesta (JSON).
    bool setTools(qint64 message, const QString& tools);
    // Guarda lo que razonó antes de esa respuesta.
    bool setThinking(qint64 message, const QString& thinking);
    // Las fichas de una conversación, de la primera a la última, que es la que vale.
    bool addCard(qint64 conversation, const ConversationCard& card);
    QList<ConversationCard> cards(qint64 conversation) const;
    // Los documentos que adjuntó la persona en una conversación, en orden y con
    // su texto entero (`whole`); sin las fuentes de la web.
    QList<StoredDocument> attachedDocuments(qint64 conversation) const;
    // Añade documentos a un mensaje ya guardado, detrás de los que tenga: las
    // fuentes de la web llegan después de escribirlo.
    bool addDocuments(qint64 message, const QList<StoredDocument>& documents);
    // Por qué falló la primera de esas escrituras desde la última vez que se
    // preguntó (el disco lleno, el fichero bloqueado); vacío si fueron bien.
    // Preguntar lo deja a cero. Quien guarda lo mira para decírselo a la
    // persona: un mensaje que no se guarda no se puede perder en silencio.
    QString takeWriteError();

    // Copia una imagen al almacén y devuelve el nombre con el que queda, o vacío
    // si no se pudo.
    QString importImage(const QString& sourcePath, QString* error = nullptr);
    // La ruta del fichero de una imagen guardada.
    QString imagePath(const QString& name) const;

    // La mesa de trabajo de una conversación (desk.hpp): las rutas de sus
    // ficheros, en orden. `setDeskFiles` la deja tal cual se le da.
    QStringList deskFiles(qint64 conversation) const;
    bool setDeskFiles(qint64 conversation, const QStringList& paths);
    // Dónde se guardan las versiones anteriores de los ficheros de las mesas:
    // junto al fichero de conversaciones (con `:memory:`, en su carpeta temporal).
    QString deskHistoryFolder() const;

private:
    void prepareIndex();
    bool prepareCards(QString* why);
    void addTitled(QList<PastTalk>& talks, const QStringList& beginnings, const TalkFilter& filter) const;
    bool wrote(bool ok, const QString& why);
    bool insertDocuments(qint64 message, const QList<StoredDocument>& documents, QString* why);

    QString m_writeError;
    QString m_connection;
    bool m_indexed = false;                  // hay índice para buscar lo dicho
    QString m_files;                          // carpeta de las imágenes
    std::unique_ptr<QTemporaryDir> m_temporary;   // con `:memory:`
};

}
