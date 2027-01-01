#pragma once

// Lo común a las pruebas de `ChatSession` (test_chat_session_*.cpp), que van
// sobre el runtime de mentira (`FAKE_RUNTIME`). Todas usan QTEST_MAIN, con
// QGuiApplication: guardar o ver un documento creado maqueta texto con fuentes.

#include <QColor>
#include <QDate>
#include <QFile>
#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QTest>

#include "hexcore/chat_session.hpp"
#include "hexcore/command_runner.hpp"
#include "hexcore/conversation_store.hpp"
#include "pdf_fixture.hpp"
#include "canned_web.hpp"
#include "desk_home.hpp"

using hexcore::ChatSession;
using hexcore::ConversationStore;
using hexcore::MessageModel;

inline QString textAt(ChatSession& chat, int row, int role = MessageModel::TextRole) {
    return chat.messages()->data(chat.messages()->index(row), role).toString();
}

// Una imagen de 2x3 de un solo color, en un fichero.
inline QString picture(const QTemporaryDir& dir, const QString& name, const QColor& colour) {
    QImage image(2, 3, QImage::Format_RGB888);
    image.fill(colour);
    const QString path = dir.filePath(name);
    return image.save(path) ? path : QString();
}

inline QString file(const QTemporaryDir& dir, const QString& name, const QByteArray& bytes) {
    const QString path = dir.filePath(name);
    QFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() ? path : QString();
}

inline QVariantList documentsAt(ChatSession& chat, int row) {
    return chat.messages()->data(chat.messages()->index(row), MessageModel::DocumentsRole).toList();
}

// Un modelo que llama a herramientas y sigue el guion de llamadas `calls` (ver fake_runtime).
inline QStringList withTools(const QString& calls) {
    return {"--bos", "<bos>", "--ctx", "30000", "--tools", "--calls", calls};
}

// Busca y luego lee el primer resultado.
inline const char* const kSearchAndRead =
    "[{\"name\":\"web_search\",\"arguments\":{\"query\":\"precio cafe\"}},"
    "{\"name\":\"web_read\",\"arguments\":{\"url\":\"https://example.org/precios\"}}]";

// Un modelo de imagen de mentira: el motor de pruebas hace imágenes si la ruta lleva «flux».
inline QString imageModel(const QTemporaryDir& dir) {
    return file(dir, QStringLiteral("flux2-prueba.hnf"), "x");
}

inline QVariantList generatedAt(ChatSession& chat, int row) {
    return chat.messages()->data(chat.messages()->index(row), MessageModel::GeneratedRole).toList();
}

// Pide una imagen apaisada.
inline const char* const kDrawFox =
    "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a red fox in the snow\",\"aspect\":\"landscape\"}}]";

// Una memoria de mentira: da el bloque que se le diga y apunta lo que le llega.
class FakeMemory : public hexcore::memory::MemoryHooks {
public:
    QString block;
    int asked = 0;
    qint64 askedFor = -1;
    int contextTokens = 0;
    QList<QPair<qint64, qint64>> saved;
    QString contextFor(qint64 conversation, int tokens) override {
        ++asked;
        askedFor = conversation;
        contextTokens = tokens;
        return block;
    }
    void turnSaved(qint64 conversation, qint64 userMessage) override { saved.append({conversation, userMessage}); }
    QString note;
    QString closingNote(bool) override { return note; }
    bool keeps = false;
    QStringList checked;
    bool keepsMessage(const QString& message) override {
        checked.append(message);
        return keeps;
    }
    QString told;
    QString noteFor(const QString&) override { return told; }
    QString matching;
    QStringList shown;
    QString matchingFor(const QString&, const QString& inFront) override {
        shown.append(inFront);
        return matching;
    }
};

// Contesta el permiso de un modelo de verdad: lo que propone corre en este equipo. Un
// comando que cierra, borra o instala, no: decirle a todo que sí le cerró el escritorio
// a la persona (2027-01-01, `taskkill` al número de los servicios de Windows).
inline void answerRealModel(ChatSession& chat) {
    const QVariantMap asked = chat.permission();
    const QString command = asked.value("command").toString();
    const bool allowed = asked.value("danger").toString().isEmpty() && !asked.value("elevated").toBool() &&
                         !hexcore::CommandRunner::installs(command);
    qInfo().noquote() << (allowed ? "PERMISO:" : "PERMISO NEGADO:") << asked.value("title").toString() << command;
    chat.answerPermission(allowed);
}

inline bool startReady(ChatSession& chat, const QStringList& extra = {}) {
    chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), extra);
    return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 5000);
}
