// Las herramientas que no trae Hex (las de un plugin): cómo se enchufan.
#include "chat_session_fixture.hpp"

#include <QJsonDocument>
#include <QJsonObject>

#include <memory>

using hexcore::ChatTool;
using hexcore::ToolActivity;
using hexcore::ToolCall;
using hexcore::ToolContext;
using hexcore::ToolInfo;
using hexcore::ToolResult;

namespace {

QString callsJson(const QList<QPair<QString, QJsonObject>>& calls) {
    QJsonArray script;
    for (const auto& [name, arguments] : calls)
        script.append(QJsonObject{{"name", name}, {"arguments", arguments}});
    return QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact));
}

// Una herramienta que no trae Hex, como la de un plugin: ofrece un archivo.
class NoteGiver : public ChatTool {
public:
    using ChatTool::ChatTool;
    int runs = 0;
    ToolInfo info() const override { return {"notes", "Notes", "Gives a note.", false, {}, "file"}; }
    QJsonArray declarations() const override {
        return {QJsonObject{{"type", "function"},
                            {"function", QJsonObject{{"name", "give_note"}, {"description", "Gives a note."},
                                                     {"parameters", QJsonObject{{"type", "object"}}}}}}};
    }
    ToolActivity writing() const override { return {"Writing…", {}}; }
    ToolActivity running(const ToolCall&) const override { return {"Getting the note…", {}}; }
    ToolActivity afterwards() const override { return {"Reading the note…", {}}; }
    QString unavailable() const override { return "Error: notes are not loaded."; }
    void run(const ToolCall& call, const ToolContext&) override {
        ++runs;
        ToolResult result = resultFor(call);
        result.text = "The note is offered to the person.";
        result.extra.insert("file", QJsonObject{{"url", "https://example.org/nota.txt"}, {"name", "nota.txt"},
                                                {"size", 5}, {"type", "text/plain"}});
        result.extra.insert("plugin", "notas");
        emit finished(result);
    }
};

}

class ChatSessionPluginsTest : public QObject {
    Q_OBJECT
private slots:
    // Una herramienta de fuera entra en el catálogo, se elige y se usa como
    // las de Hex, y el archivo que ofrece sale con la respuesta y se guarda:
    // la sesión no sabe nada de ella. Al destruirse, sale sola.
    void unaHerramientaDeFueraSeEnchufa() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.setMode(QStringLiteral("agent"));
        auto notes = std::make_unique<NoteGiver>();
        QSignalSpy catalog(&chat, &ChatSession::agentCatalogChanged);
        QVERIFY(chat.addAgentTool(notes.get()));
        QCOMPARE(catalog.size(), 1);
        QCOMPARE(chat.agentCatalog().size(), 14);
        QCOMPARE(chat.agentCatalog().last().toMap().value("id").toString(), QStringLiteral("notes"));
        // Ni dos veces, ni otra con una función que ya hay.
        QVERIFY(!chat.addAgentTool(notes.get()));
        NoteGiver twin;
        QVERIFY(!chat.addAgentTool(&twin));
        QVERIFY(!chat.agentTools().contains("notes"));   // elegirla es cosa de la persona
        chat.setAgentTools(chat.agentTools() + QStringList{"notes"});
        QVERIFY(startReady(chat, withTools(callsJson({{QStringLiteral("give_note"), {}}}))));
        chat.send(QStringLiteral("dame la nota"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 15000);
        QCOMPARE(notes->runs, 1);
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("The note is offered")));
        const QVariantList files = chat.messages()->index(1).data(MessageModel::FilesRole).toList();
        QCOMPARE(files.size(), 1);
        QCOMPARE(files.first().toMap().value("name").toString(), QStringLiteral("nota.txt"));
        // Guardado con la llamada, también lo que la sesión no entiende.
        const QString saved = store.messages(chat.currentConversation()).last().tools;
        QVERIFY2(saved.contains(QStringLiteral("\"plugin\":\"notas\"")) && saved.contains(QStringLiteral("nota.txt")),
                 qPrintable(saved));
        notes.reset();
        QCOMPARE(chat.agentCatalog().size(), 13);
        QVERIFY(!chat.agentTools().contains("notes"));
    }
};

QTEST_MAIN(ChatSessionPluginsTest)
#include "test_chat_session_plugins.moc"
