// El mismo cliente contra helios_runtime y un modelo de verdad. Solo corre si
// HEXCORE_RUNTIME y HEXCORE_MODEL apuntan al ejecutable y al HNF; necesita GPU.
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTest>

#include "hexcore/chat_template.hpp"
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
        if (client.model().architecture != QLatin1String("gemma4"))
            QSKIP("solo se conoce el token inicial de gemma4");

        QSignalSpy received(&client, &RuntimeClient::chatTemplateReceived);
        client.requestChatTemplate();
        QVERIFY(received.wait(10000));
        hexcore::ChatTemplate chatTemplate;
        QString error;
        QVERIFY2(chatTemplate.load(received.first().at(1).toString(), &error), qPrintable(error));

        const QString question = QStringLiteral("Di tres colores, separados por comas.");
        hexcore::ChatTemplate::Inputs inputs;
        inputs.messages = {QJsonObject{{"role", "user"}, {"content", question}}};
        inputs.bosToken = QStringLiteral("<bos>");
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
