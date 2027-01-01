// ChatSession: la mesa de trabajo del chat. Cuándo se trabaja con ella, el índice que
// va con el mensaje, y lo que creó el modelo: al crearlo pasa a la mesa, y lo que la
// persona ve o guarda después es el fichero que hay en ella.
#include "hexcore/chat_session.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>

#include "agent_desk.hpp"
#include "chat_messages.hpp"
#include "desk_intake.hpp"
#include "desk_tool.hpp"
#include "document_content.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/document_writer.hpp"

namespace hexcore {

using namespace detail;

bool ChatSession::seesDesk() const { return !m_engine.known() || canUseTools(); }

bool ChatSession::deskWork() const { return !agent() && m_toolBox.isActive(m_deskTool) && !m_desk.isEmpty(); }

// Si el último índice de la mesa que hay en la conversación es `index`: el
// modelo ya lo tiene, con el mensaje en el que se envió. Con `index` vacío, si hay alguno.
bool ChatSession::deskIndexSent(const QString& index) const {
    for (qsizetype i = m_history.size() - 1; i >= 0; --i) {
        const QString app = m_history.at(i).toObject().value(QStringLiteral("app")).toString();
        if (app.startsWith(Desk::overviewStart()))
            return index.isEmpty() || app == index || app.startsWith(index + QStringLiteral("\n\n"));
    }
    return false;
}

// Pone con el mensaje el índice de la mesa, mirando antes los ficheros: pueden
// haber cambiado fuera. Se queda con el mensaje en el que fue: solo se manda otro si
// la mesa cambió o ese mensaje ya no está (se reabrió, se hizo sitio).
void ChatSession::addDeskIndex() {
    if (!m_toolBox.isActive(m_deskTool) || m_turn.context.startsWith(Desk::overviewStart()))
        return;
    // Vacía desde el principio no se nombra; vaciada, sí: tiene delante un índice de antes.
    if (m_desk.isEmpty() && !deskIndexSent({}))
        return;
    m_desk.refresh();
    const QString index = m_desk.overview(qBound(800, contextLength() * 3 / 8, 6000),
                                          agent() ? m_agentDesk->folder() : QString()) +
                          (agent() ? m_agentDesk->projects() : QString());
    if (!deskIndexSent(index))
        m_turn.context = m_turn.context.isEmpty() ? index : index + QStringLiteral("\n\n") + m_turn.context;
}

// En el agente, el plan y las notas del proyecto, si no los tiene ya delante: al
// empezar, al reabrir, o cuando se compactó. false si no había nada que poner.
bool ChatSession::addAgentNotes() {
    if (!agent() || !m_toolBox.isActive(m_deskTool))
        return false;
    const QString start = AgentDesk::contextStart();
    bool sent = m_turn.context.contains(start);
    for (const QJsonValue& message : std::as_const(m_history))
        sent = sent || message[QLatin1String("app")].toString().contains(start);
    const QString notes = defuseMarks(m_agentDesk->context(sent, !m_card.isEmpty(), qBound(800, contextLength() / 4, 6000)),
                                      modelMarks());
    if (!notes.isEmpty())
        m_turn.context += (m_turn.context.isEmpty() ? QString() : QStringLiteral("\n\n")) + notes;
    return !notes.isEmpty();
}

QString ChatSession::projectName() const {
    const QString title = persistent() && m_conversation > 0 ? m_store->conversation(m_conversation).title : QString();
    return title.trimmed().isEmpty() ? tr("Project") : title;
}

QVariantMap ChatSession::toDesk(const QVariantList& files) {
    QJsonArray works;
    for (const QVariant& file : files)
        works.append(QJsonObject::fromVariantMap(file.toMap()));
    const DeskIntake done = putOnDesk(&m_desk, works, projectName());
    return {{QStringLiteral("count"), int(done.names.size())},
            {QStringLiteral("folder"), done.folder},
            {QStringLiteral("error"), done.error}};
}

// Lo que acaba de crear, si es un fichero de texto, va a la mesa: ahí se sigue con él.
// Un PDF, un Word o un Excel no: en la mesa estaría su texto, y al pedirle un cambio
// lo haría en ese texto y no en el documento. Uno de la persona con el mismo nombre no
// se pisa. Solo si el modelo ya tiene las herramientas de la mesa (ver `chooseTools`).
void ChatSession::keepOnDesk(ToolResult* result) {
    if (agent() && m_toolBox.isActive(m_deskTool))
        m_agentDesk->toolDone(result);
    result->extra.remove(QStringLiteral("desk"));   // ya está en ella
    QJsonObject document = result->extra.value(QStringLiteral("document")).toObject();
    const QString format = document.value(QStringLiteral("format")).toString();
    if (agent() || !m_toolBox.isActive(m_deskTool) || document.isEmpty() || format == QLatin1String("zip"))
        return;
    if (isLaidOut(format)) {
        // Sin decírselo, el 9B pasaba el PDF a la mesa como texto y cambiaba eso.
        result->text += QStringLiteral("\nIt is not on the desk. To change it, call create_document again with the same "
                                       "name and format and the whole document; the desk tools cannot change it.");
        return;
    }
    const DeskIntake done = putOnDesk(&m_desk, {document}, projectName(),
                                      [this](const QString& path) { return createdHere(path); });
    if (done.paths.isEmpty())
        return;   // queda su ficha, con el botón para pasarlo
    document.insert(QStringLiteral("desk"), done.paths.first());
    result->extra.insert(QStringLiteral("document"), document);
    result->extra.insert(QStringLiteral("made"), true);   // parar no lo deshace: ya está escrito
    result->text += QStringLiteral("\nIt is also on the person's desk as %1, a file in %2: there is no need to call "
                                   "to_desk. To change it later, use desk_edit; do not create it again.")
                        .arg(done.names.first(), done.folder);
}

// Ese fichero de la mesa lo creó el modelo en esta conversación.
bool ChatSession::createdHere(const QString& path) const {
    for (int row = 0; row < m_messages.rowCount(); ++row)
        for (const QVariant& file : m_messages.index(row).data(MessageModel::FilesRole).toList())
            if (file.toMap().value(QStringLiteral("desk")).toString() == path)
                return true;
    return false;
}

// El fichero de la mesa en el que está un documento creado; vacío si no está (o se quitó).
QString ChatSession::deskCopy(const QVariantMap& file) const {
    const QString path = file.value(QStringLiteral("desk")).toString();
    return m_desk.has(path) && QFileInfo::exists(path) ? path : QString();
}

void ChatSession::saveDocument(const QVariantMap& file, const QUrl& target) {
    const QString url = file.value(QStringLiteral("url")).toString();
    if (!target.isLocalFile()) {
        emit sourceSaved(url, {}, tr("that is not a folder on this computer"));
        return;
    }
    const QString path = target.toLocalFile();
    QString error;
    // Como está en la mesa, que puede haber cambiado desde que se creó.
    if (const QString there = deskCopy(file); !there.isEmpty()) {
        QFile from(there);
        QSaveFile to(path);
        if (!from.open(QIODevice::ReadOnly))
            error = from.errorString();
        else if (!to.open(QIODevice::WriteOnly) || to.write(from.readAll()) < 0 || !to.commit())
            error = to.errorString();
    } else {
        error = writeDocument(file.value(QStringLiteral("format")).toString(),
                              file.value(QStringLiteral("title")).toString(),
                              file.value(QStringLiteral("content")).toString(), path);
    }
    emit sourceSaved(url, error.isEmpty() ? QDir::toNativeSeparators(path) : QString(), error);
}

QString ChatSession::previewDocument(const QVariantMap& file) {
    if (const QString there = deskCopy(file); !there.isEmpty())
        return there;
    // Cada documento en su carpeta: dos con el mismo nombre no se pisan.
    const QString key = file.value(QStringLiteral("url")).toString().section(QLatin1Char(':'), 1);
    QDir folder(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
    if (key.isEmpty() || !folder.mkpath(QStringLiteral("Hex-core/") + key))
        return {};
    const QString path = folder.filePath(QStringLiteral("Hex-core/%1/%2").arg(key, file.value(QStringLiteral("name")).toString()));
    const QString error = writeDocument(file.value(QStringLiteral("format")).toString(),
                                        file.value(QStringLiteral("title")).toString(),
                                        file.value(QStringLiteral("content")).toString(), path);
    return error.isEmpty() ? path : QString();
}

void ChatSession::unpackToDesk(const QString& zip) {
    const QString path = localPath(zip);
    const QPointer<ChatSession> self(this);
    QThreadPool::globalInstance()->start([self, path, home = Desk::homeFolder(), opened = m_desk.opened()] {
        const Unpacked unpacked = unpackZip(path, home);
        QMetaObject::invokeMethod(qApp, [self, path, opened, unpacked] {
            // Se cambió de conversación mientras tanto: esta ya no es su mesa.
            if (!self || self->m_desk.opened() != opened) {
                if (!unpacked.folder.isEmpty())
                    QDir(unpacked.folder).removeRecursively();
                return;
            }
            const DeskIntake done = putOnDesk(&self->m_desk, unpacked);
            const QString name = QFileInfo(path).fileName();
            emit self->zipOnDesk(!done.error.isEmpty() ? tr("%1 could not be unpacked: %2").arg(name, done.error)
                                 : done.names.isEmpty() ? tr("%1 has nothing to work on here. It is unpacked in %2")
                                                              .arg(name, done.folder)
                                                        : QString());
        }, Qt::QueuedConnection);
    });
}

}
