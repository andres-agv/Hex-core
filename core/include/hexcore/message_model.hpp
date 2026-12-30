#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include "hexcore/chat_event.hpp"
#include "hexcore/conversation_store.hpp"

namespace hexcore {

// Los mensajes de la conversación, en orden, para que una vista los pinte.
class MessageModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles { RoleRole = Qt::UserRole + 1, TextRole, NoteRole, ImagesRole, ThinkingRole, DocumentsRole, ActivityRole, SourcesRole, FilesRole, ActivityKindRole, GeneratedRole, ToolsUsedRole, RememberedRole, CardsRole, CommandsRole, CompactedRole };

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Pone en la lista lo que cuenta la sesión. Es como se llena en la
    // aplicación; los `set…` de abajo son sus piezas.
    void apply(const ChatEvent& event);

    // `images`: rutas de los ficheros de las imágenes adjuntas. `documents`: los
    // documentos adjuntos, cada uno con su nombre (`name`) y si se recortó (`truncated`).
    int append(const QString& role, const QString& text, const QString& note = {},
               const QStringList& images = {}, const QVariantList& documents = {});
    QString text(int row) const;
    void setText(int row, const QString& text);
    // El razonamiento del modelo antes de contestar, aparte de la respuesta.
    void setThinking(int row, const QString& thinking);
    // Lo que se está haciendo antes de contestar («buscando en la web…»), y las
    // fuentes de la web con las que se contestó: cada una con `title`, `url`,
    // `host` y `pdf`.
    // `kind`: con qué se está, para el icono: "web" o "document".
    void setActivity(int row, const QString& activity, const QString& kind = QStringLiteral("web"));
    void setSources(int row, const QVariantList& sources);
    // Los archivos que el modelo le ofrece a la persona con la respuesta: cada
    // uno con `name`, `url`, `host`, `size` (bytes, -1 si no se sabe) y `type`.
    void setFiles(int row, const QVariantList& files);
    // Las tarjetas que van encima de la respuesta (el tiempo).
    void setCards(int row, const QVariantList& cards);
    void setCommands(int row, const QVariantList& commands);
    // Las herramientas que usó la respuesta: `name`, `count`, `ms`, `failed`.
    void setToolsUsed(int row, const QVariantList& tools);
    // Las imágenes que creó el modelo con esa respuesta: cada una con `url` (del
    // fichero), `path`, `prompt`, `seed`, `width`, `height`, `steps`, `model`,
    // `seconds`, `edited` y `request` (lo que pidió la persona). La que se está
    // creando va al final con `pending`, su tamaño y por qué paso va (`step`, `steps`).
    void setGenerated(int row, const QVariantList& generated);
    // Cómo acabó un mensaje cuando no fue de la forma normal: "cancelled",
    // "max_tokens", "context_full" o el texto de un error.
    void setNote(int row, const QString& note);
    // Tras ese mensaje se compactó la conversación: el aviso va debajo.
    void setCompacted(int row);
    // El id del mensaje en el almacén (0: sin guardar).
    void setStoredId(int row, qint64 id);
    // Marca los mensajes de los que la memoria guardó algo; desmarca el resto.
    void setRemembered(const QSet<qint64>& storedIds);
    void clear();

private:
    struct Message {
        QString role;
        QString text;
        QString note;
        QStringList images;
        QString thinking;
        QVariantList documents;
        QString activity;
        QString activityKind;
        QVariantList sources;
        QVariantList files;
        QVariantList cards;
        QVariantList generated;
        QVariantList toolsUsed;
        QVariantList commands;
        qint64 storedId = 0;
        bool remembered = false;
        bool compacted = false;
    };
    QList<Message> m_messages;
};

// Las conversaciones guardadas, de la más reciente a la más antigua.
class ConversationListModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles { IdRole = Qt::UserRole + 1, TitleRole, UpdatedRole, SnippetRole, PeriodRole, PinnedRole };
    // Cuándo se tocó por última vez, para agruparlas en la barra: hoy, ayer,
    // los 7 días de antes, los 30 de antes o más atrás. Por fecha del
    // calendario, no por horas: lo de anoche es «ayer». Las ancladas van
    // aparte, en `Pinned`, encima de todas.
    enum Period { Today, Yesterday, LastWeek, LastMonth, Older, Pinned };
    static Period periodOf(const QDateTime& when, const QDateTime& now);

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void reload(const QList<ConversationSummary>& conversations);

private:
    QList<ConversationSummary> m_conversations;
};

}
