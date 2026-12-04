// El mismo cliente contra helios_runtime y un modelo de verdad. Solo corre si
// HEXCORE_RUNTIME y HEXCORE_MODEL apuntan al ejecutable y al HNF; necesita GPU.
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/chat_session.hpp"
#include "hexcore/chat_template.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/runtime_client.hpp"

using hexcore::RuntimeClient;

class RuntimeRealTest : public QObject {
    Q_OBJECT
private slots:
    void cargaPideLaPlantillaYConversa() {
        const QString runtime = qEnvironmentVariable("HEXCORE_RUNTIME");
        const QString modelPath = qEnvironmentVariable("HEXCORE_MODEL");
        if (runtime.isEmpty() || modelPath.isEmpty())
            QSKIP("HEXCORE_RUNTIME y HEXCORE_MODEL sin definir");

        RuntimeClient client;
        QSignalSpy ready(&client, &RuntimeClient::ready);
        QSignalSpy failed(&client, &RuntimeClient::failed);
        connect(&client, &RuntimeClient::failed, this, [](const QString& why) { qWarning() << why; });
        client.start(runtime, {"--model", modelPath});
        QVERIFY2(ready.wait(300000), "el modelo no llegó a estar listo");
        QCOMPARE(failed.count(), 0);
        qInfo() << "modelo" << client.model().architecture << "contexto" << client.model().maxSeqLen
                << "visión" << client.model().multimodal
                << "plantilla" << client.model().chatTemplateBytes << "bytes";

        if (client.model().chatTemplateBytes > 0) {
            QSignalSpy received(&client, &RuntimeClient::chatTemplateReceived);
            client.requestChatTemplate();
            QVERIFY(received.wait(10000));
            QCOMPARE(int(received.first().at(1).toString().toUtf8().size()),
                     client.model().chatTemplateBytes);
        }

        QSignalSpy deltas(&client, &RuntimeClient::textDelta);
        QSignalSpy completed(&client, &RuntimeClient::turnCompleted);
        QSignalSpy errors(&client, &RuntimeClient::requestFailed);
        const QJsonArray messages{QJsonObject{
            {"role", "user"}, {"content", "¿Cuál es la capital de Francia? Responde con una sola palabra."}}};
        client.sendTurn(messages, {{"temperature", 0}, {"max_visible_tokens", 32},
                                   {"max_thinking_tokens", 0}});
        QVERIFY2(completed.wait(120000), "el turno no terminó");
        QCOMPARE(errors.count(), 0);
        QString joined;
        for (const auto& delta : deltas)
            joined += delta.at(1).toString();
        const QJsonObject event = completed.first().at(1).toJsonObject();
        qInfo() << "respuesta" << joined << "motivo" << event.value("finish_reason").toString()
                << "tok/s" << event.value("timings").toObject().value("tokens_per_second").toDouble();
        QCOMPARE(event.value("visible_text").toString(), joined);
        QVERIFY(joined.contains(QStringLiteral("París"), Qt::CaseInsensitive) ||
                joined.contains(QStringLiteral("Paris"), Qt::CaseInsensitive));

        QSignalSpy stopped(&client, &RuntimeClient::stopped);
        client.shutdown();
        QVERIFY(stopped.wait(30000));
    }

    // La plantilla del HNF, aplicada aquí, tiene que dar el mismo prompt que el
    // formato que el motor lleva escrito: mismos tokens de entrada y misma respuesta.
    void laPlantillaDaElMismoPromptQueElMotor() {
        RuntimeClient client;
        QSignalSpy ready(&client, &RuntimeClient::ready);
        client.start(qEnvironmentVariable("HEXCORE_RUNTIME"), {"--model", qEnvironmentVariable("HEXCORE_MODEL")});
        QVERIFY2(ready.wait(300000), "el modelo no llegó a estar listo");
        if (client.model().chatTemplateBytes == 0)
            QSKIP("este HNF no trae plantilla");
        if (!client.model().announcesTokens)
            QSKIP("este motor no anuncia los tokens de la plantilla");
        qInfo() << "tokens anunciados:" << client.model().bosToken << client.model().eosToken;

        QSignalSpy received(&client, &RuntimeClient::chatTemplateReceived);
        client.requestChatTemplate();
        QVERIFY(received.wait(10000));
        hexcore::ChatTemplate chatTemplate;
        QString error;
        QVERIFY2(chatTemplate.load(received.first().at(1).toString(), &error), qPrintable(error));

        const QString question = QStringLiteral("Di tres colores, separados por comas.");
        hexcore::ChatTemplate::Inputs inputs;
        inputs.messages = {QJsonObject{{"role", "user"}, {"content", question}}};
        inputs.bosToken = client.model().bosToken;
        inputs.eosToken = client.model().eosToken;
        inputs.extra = {{"enable_thinking", false}};
        QString prompt;
        QVERIFY2(chatTemplate.render(inputs, &prompt, &error), qPrintable(error));
        qInfo().noquote() << "prompt:" << QString(prompt).replace('\n', "\\n");

        QSignalSpy completed(&client, &RuntimeClient::turnCompleted);
        QSignalSpy errors(&client, &RuntimeClient::requestFailed);
        const QJsonObject base{{"temperature", 0}, {"max_visible_tokens", 48}, {"max_thinking_tokens", 0}};

        client.sendTurn({QJsonObject{{"role", "user"}, {"content", question}}}, base);
        QVERIFY(completed.wait(120000));
        const QJsonObject byEngine = completed.takeFirst().at(1).toJsonObject();

        client.send({{"type", "reset"}, {"session", "0"}});
        QJsonObject preformatted = base;
        preformatted.insert("preformatted", true);
        preformatted.insert("close_turn", false);
        client.sendTurn({QJsonObject{{"role", "user"}, {"content", prompt}}}, preformatted);
        QVERIFY(completed.wait(120000));
        const QJsonObject byTemplate = completed.takeFirst().at(1).toJsonObject();
        QCOMPARE(errors.count(), 0);

        qInfo().noquote() << "motor:    " << byEngine.value("usage").toObject().value("prefill_tokens").toInt()
                          << "tokens," << byEngine.value("visible_text").toString();
        qInfo().noquote() << "plantilla:" << byTemplate.value("usage").toObject().value("prefill_tokens").toInt()
                          << "tokens," << byTemplate.value("visible_text").toString();
        QCOMPARE(byTemplate.value("usage").toObject().value("prefill_tokens").toInt(),
                 byEngine.value("usage").toObject().value("prefill_tokens").toInt());
        QCOMPARE(byTemplate.value("visible_text").toString(), byEngine.value("visible_text").toString());
    }

    // Con `--ctx auto` el motor elige el contexto según la memoria libre: tiene
    // que dar al menos el fijo de antes y seguir conversando.
    void conContextoAutomatico() {
        using hexcore::ChatSession;
        ChatSession chat;
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"),
                   {"--ctx", "auto"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        qInfo() << "contexto automático:" << chat.contextLength();
        QVERIFY(chat.contextLength() >= 4096);
        chat.send(QStringLiteral("Di solo: hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        QVERIFY(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole)
                    .toString().contains(QStringLiteral("hola"), Qt::CaseInsensitive));
        qInfo() << "tok/s" << chat.tokensPerSecond();
    }

    // Parar a media respuesta: el texto cortado que guarda el cliente tiene que
    // ser lo que el motor conserva en el KV, o el turno siguiente lo reprocesa.
    void pararAMediaRespuestaYSeguir() {
        using hexcore::ChatSession;
        using hexcore::MessageModel;
        ChatSession chat;
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        if (!chat.usesModelTemplate())
            QSKIP("sin plantilla del modelo no hay prefijo que comprobar");
        const auto text = [&](int row, int role = MessageModel::TextRole) {
            return chat.messages()->data(chat.messages()->index(row), role).toString();
        };

        chat.send(QStringLiteral("Mi número secreto es el 7391. Ahora escribe un texto largo, "
                                 "de al menos diez párrafos, sobre la historia de la navegación."));
        QTRY_VERIFY_WITH_TIMEOUT(text(1).size() > 200, 120000);
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 60000);
        QCOMPARE(text(1, MessageModel::NoteRole), QStringLiteral("cancelled"));
        const int afterStop = chat.contextUsed();
        const qsizetype partial = text(1).size();
        QVERIFY(afterStop > 0);

        chat.send(QStringLiteral("¿Cuál era mi número secreto? Responde solo con el número."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        qInfo().noquote() << "cortada en" << partial << "caracteres; contexto tras parar" << afterStop
                          << "; reutilizados en el siguiente" << chat.lastPrefillReused()
                          << "; respuesta:" << text(3);
        QVERIFY(text(3).contains(QStringLiteral("7391")));
        // Todo lo que había en el KV al parar se reutiliza, salvo como mucho un
        // par de tokens en la costura con el cierre del turno.
        QVERIFY2(chat.lastPrefillReused() >= afterStop - 2,
                 qPrintable(QStringLiteral("reutilizados %1 de %2").arg(chat.lastPrefillReused()).arg(afterStop)));
    }
    // Guardar, cerrar el motor, volver a abrir y continuar: el modelo tiene que
    // acordarse de lo que se dijo en la conversación guardada, y solo de eso.
    void guardarCerrarReabrirYSeguir() {
        using hexcore::ChatSession;
        using hexcore::MessageModel;
        QTemporaryDir dir;
        const QString path = dir.filePath("conversations.db");
        qint64 saved = 0;
        {
            hexcore::ConversationStore store;
            QVERIFY(store.open(path));
            ChatSession chat;
            chat.setStore(&store);
            chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
            chat.send(QStringLiteral("Mi número secreto es el 7391. Responde solo: entendido."));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
            saved = chat.currentConversation();
            QVERIFY(saved > 0);
        }
        hexcore::ConversationStore store;
        QVERIFY(store.open(path));
        ChatSession chat;
        chat.setStore(&store);
        QCOMPARE(chat.conversations()->rowCount(), 1);
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        const auto text = [&](int row) {
            return chat.messages()->data(chat.messages()->index(row), MessageModel::TextRole).toString();
        };
        // Otra conversación por medio, con otro número, para que el KV no esté vacío.
        chat.send(QStringLiteral("Mi número secreto es el 1024. Responde solo: entendido."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        QVERIFY(chat.currentConversation() != saved);

        chat.openConversation(saved);
        QCOMPARE(chat.messages()->rowCount(), 2);
        chat.send(QStringLiteral("¿Cuál era mi número secreto? Responde solo con el número."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        qInfo().noquote() << "guardada:" << text(1) << "; al reabrir:" << text(3)
                          << "; plantilla del modelo:" << chat.usesModelTemplate()
                          << "; contexto" << chat.contextUsed();
        QVERIFY(text(3).contains(QStringLiteral("7391")));
        QVERIFY(!text(3).contains(QStringLiteral("1024")));
        QCOMPARE(store.messages(saved).size(), 4);
        QCOMPARE(store.conversations().size(), 2);
    }
};

// Sin motor y modelo indicados no hay nada que probar: 77 le dice a CTest «saltada».
int main(int argc, char* argv[]) {
    if (qEnvironmentVariableIsEmpty("HEXCORE_RUNTIME") || qEnvironmentVariableIsEmpty("HEXCORE_MODEL"))
        return 77;
    QCoreApplication app(argc, argv);
    RuntimeRealTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_runtime_real.moc"
