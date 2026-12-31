// Un modelo que contesta en varios mensajes con destinatario y llama a herramientas con
// `atem_xml` (Muse Glimmer), con el motor de mentira de fake_messages.hpp. El de verdad no
// cabe en el equipo de desarrollo.
#include <QJsonArray>
#include <QJsonDocument>

#include "chat_session_fixture.hpp"

namespace {

QStringList messages(const QStringList& script, int block = 0) {
    QStringList args{"--bos", "<bos>", "--ctx", "30000", "--messages",
                     QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(script)).toJson(QJsonDocument::Compact))};
    if (block > 0)
        args << "--block" << QString::number(block);
    return args;
}

const QString kThenUser = QStringLiteral("<|eom|><|start|>assistant to=user<|message|>");

bool ask(ChatSession& chat, const char* text) {
    chat.send(QString::fromUtf8(text));
    return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 8000);
}

}

class ChatSessionMessagesTest : public QObject {
    Q_OBJECT
private slots:
    // No tiene cómo no razonar: apagado, el esfuerzo más bajo y no el de fábrica.
    void apagadoVaElEsfuerzoMasBajo() {
        const char* const expected[] = {"low", "low", "medium", "high"};
        for (int level = 0; level <= 3; ++level) {
            ChatSession chat;
            QVERIFY(startReady(chat, messages({" to=user<|message|>va {esfuerzo}<|eot|>"})));
            QVERIFY(chat.usesModelTemplate());
            QVERIFY(chat.canThink());
            chat.setThinkingLevel(level);
            QVERIFY(ask(chat, "hola"));
            QCOMPARE(textAt(chat, 1), QStringLiteral("va ") + QLatin1String(expected[level]));
        }
    }

    // Cortada en tramos, por donde caiga: también al razonar o justo entre dos mensajes.
    void unaRespuestaLargaSigueEnteraPorTramos() {
        const QString thought = QStringLiteral("primero cuento hasta tres y luego contesto");
        const QString answer = QStringLiteral("Uno, dos y tres. Eso es todo lo que hay que contar hoy.");
        for (const int block : {35, 45, 60, 68, 69, 70, 75, 90}) {
            ChatSession chat;
            QVERIFY(startReady(chat, messages({" to=self<|message|>" + thought + kThenUser + answer + "<|eot|>",
                                               " to=user<|message|>" + answer + "<|eot|>"}, block)));
            chat.setThinkingLevel(1);
            QVERIFY(ask(chat, "cuenta"));
            QCOMPARE(textAt(chat, 1), answer);
            QCOMPARE(textAt(chat, 1, MessageModel::ThinkingRole), thought);
            // Y sin razonar, con lo de antes ya en la conversación.
            QVERIFY(ask(chat, "otra vez"));
            QCOMPARE(textAt(chat, 3), answer);
        }
    }

    // Razona, avisa, llama y contesta: la llamada no se ve y el resultado le llega.
    void llamaAUnaHerramienta() {
        const QString call = QStringLiteral(
            "<atem:function_calls>\n<atem:invoke name=\"create_document\">\n"
            "<atem:parameter name=\"name\">notas</atem:parameter>\n<atem:parameter name=\"format\">md</atem:parameter>\n"
            "<atem:parameter name=\"content\"># Notas\n\nUna línea con </atem:parameter> escrito y otra más larga para que se corte."
            "</atem:parameter>\n</atem:invoke>\n</atem:function_calls>");
        const QString content = QStringLiteral("# Notas\n\nUna línea con </atem:parameter> escrito y otra más larga para que se corte.");
        const QString said = QStringLiteral("<|eom|><|start|>assistant to=commentary<|message|>Te lo preparo.");
        // Entera, y cortada a media llamada.
        for (const int block : {0, 120}) {
            ChatSession chat;
            QVERIFY(startReady(chat, messages({" to=self<|message|>hago un documento" + (block > 0 ? QString() : said) +
                                                   "<|eom|><|start|>assistant to=create_document<|message|>" + call + "<|eot|>",
                                               " to=user<|message|>Hecho.<|eot|>"}, block)));
            chat.setThinkingLevel(1);
            QVERIFY(ask(chat, "hazme unas notas"));
            QCOMPARE(textAt(chat, 1), block > 0 ? QStringLiteral("Hecho.") : QStringLiteral("Te lo preparo.\n\nHecho."));
            const QVariantList files = chat.messages()->index(1).data(MessageModel::FilesRole).toList();
            QCOMPARE(files.size(), 1);
            QCOMPARE(files[0].toMap().value("content").toString(), content);
        }
    }

    // Ve la mesa y lee de ella. En el mensaje siguiente, cada resultado sigue a nombre de
    // su herramienta: los identificadores se repiten en cada mensaje.
    void veLaMesaYCadaResultadoLlevaSuNombre() {
        QTemporaryDir dir;
        const auto call = [](const QString& name, const QString& key, const QString& value) {
            return QStringLiteral(" to=%1<|message|><atem:function_calls>\n<atem:invoke name=\"%1\">\n<atem:parameter name=\"%2\">%3"
                                  "</atem:parameter>\n</atem:invoke>\n</atem:function_calls><|eot|>").arg(name, key, value);
        };
        const QString done = QStringLiteral(" to=user<|message|>Va de un faro.<|eot|>");
        ChatSession chat;
        QVERIFY(chat.desk()->add(file(dir, "uno.md", "# El faro\n\nHabía un faro.\n")).isEmpty());
        QVERIFY(startReady(chat, messages({call("desk_read", "file", "uno.md"), done, call("to_desk", "files", "nada"),
                                            " to=user<|message|>{resultados}<|eot|>"})));
        QVERIFY(chat.seesDesk());
        QVERIFY(ask(chat, "¿de qué va?"));
        QCOMPARE(textAt(chat, 1), QStringLiteral("Va de un faro."));
        QVERIFY(ask(chat, "ponlo en la mesa"));
        QCOMPARE(textAt(chat, 3), QStringLiteral("desk_read,to_desk"));
    }
};

QTEST_MAIN(ChatSessionMessagesTest)
#include "test_chat_session_messages.moc"
