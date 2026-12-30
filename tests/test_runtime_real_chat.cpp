// Pruebas de RuntimeRealTest: cargar, conversar, contexto, pensar, seguir una
// respuesta cortada y reabrir una conversación guardada.
#include "test_runtime_real.hpp"

void RuntimeRealTest::cargaPideLaPlantillaYConversa() {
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
void RuntimeRealTest::laPlantillaDaElMismoPromptQueElMotor() {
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
void RuntimeRealTest::conContextoAutomatico() {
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

// Con un modelo que razona (lo anuncia el motor): el razonamiento llega
// aparte de la respuesta, y sin pedirlo no hay razonamiento.
void RuntimeRealTest::piensaSiSeLePide() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    ChatSession chat;
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    const hexcore::ModelInfo& model = chat.runtime().model();
    qInfo().noquote() << "marcas de pensamiento:" << model.thinkOpen << model.thinkClose;
    if (!chat.canThink())
        QSKIP("este modelo no anuncia que razone");
    const auto at = [&](int row, int role) {
        return chat.messages()->data(chat.messages()->index(row), role).toString();
    };
    chat.setTemperature(0);
    chat.setThinkingLevel(2);
    chat.send(QStringLiteral("Tengo 3 cajas con 17 tornillos cada una y regalo 9. ¿Cuántos me quedan? "
                             "Contesta solo con el número."));
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 180000);
    const QString thought = at(1, MessageModel::ThinkingRole), answer = at(1, MessageModel::TextRole);
    qInfo().noquote() << "razonamiento (" << thought.size() << "):" << thought.left(400);
    qInfo().noquote() << "respuesta:" << answer << "| nota:" << at(1, MessageModel::NoteRole);
    QVERIFY2(!thought.isEmpty(), "se pidió pensar y no hay razonamiento aparte");
    QVERIFY(answer.contains(QStringLiteral("42")));
    QVERIFY(!answer.contains(model.thinkClose));
    QVERIFY(model.thinkOpen.isEmpty() || !answer.contains(model.thinkOpen));

    // Sin pensar, el turno siguiente no razona y la conversación sigue bien.
    chat.setThinkingLevel(0);
    chat.send(QStringLiteral("¿Y si regalo 10 en vez de 9? Solo el número."));
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 180000);
    qInfo().noquote() << "sin pensar:" << at(3, MessageModel::TextRole) << "| razonamiento:"
                      << at(3, MessageModel::ThinkingRole).left(200);
    // Que acierte la cuenta es cosa del modelo; aquí se mira que conteste sin razonar.
    QVERIFY(!at(3, MessageModel::TextRole).isEmpty());
    QVERIFY(at(3, MessageModel::ThinkingRole).isEmpty());
    QVERIFY(!at(3, MessageModel::TextRole).contains(model.thinkClose));
}

// Cambiar de contexto desde ajustes: el motor de verdad se cierra, suelta la
// memoria y vuelve a cargar, y la conversación sigue con lo que se había dicho.
void RuntimeRealTest::reiniciarConOtroContexto() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    ChatSession chat;
    chat.setTemperature(0);
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"), {"--ctx", "4096"});
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    QCOMPARE(chat.contextLength(), 4096);
    chat.send(QStringLiteral("Mi número secreto es el 5512. Responde solo: entendido."));
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);

    chat.restart(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"), {"--ctx", "2048"});
    QCOMPARE(chat.state(), ChatSession::State::Loading);
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    QCOMPARE(chat.contextLength(), 2048);
    chat.send(QStringLiteral("¿Cuál era mi número secreto? Responde solo con el número."));
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
    const QString answer = chat.messages()->data(chat.messages()->index(3), MessageModel::TextRole).toString();
    qInfo().noquote() << "tras recargar con 2048:" << answer;
    QVERIFY(answer.contains(QStringLiteral("5512")));
}

// Una respuesta más larga que el tope de un tramo se sigue sola, y en las
// costuras no se pierde ni se repite nada.
void RuntimeRealTest::unaRespuestaLargaSeSigueSola() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    ChatSession chat;
    chat.setAnswerBlockTokens(64);
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    if (!chat.usesModelTemplate())
        QSKIP("sin plantilla del modelo no se puede seguir una respuesta");
    QSignalSpy turns(&chat.runtime(), &hexcore::RuntimeClient::turnCompleted);
    chat.send(QStringLiteral("Escribe los números del 1 al 60 separados por comas, en una sola línea y sin nada más."));
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 180000);
    const QString answer = chat.messages()->data(chat.messages()->index(1), MessageModel::TextRole).toString();
    for (const auto& turn : turns) {
        const QJsonObject event = turn.at(1).toJsonObject();
        qInfo().noquote() << "tramo:" << event.value("finish_reason").toString()
                          << "| procesados" << event.value("usage").toObject().value("prefill_tokens").toInt()
                          << "reutilizados" << event.value("usage").toObject().value("prefill_reused").toInt()
                          << "contexto" << event.value("model_state").toObject().value("cache_position").toInt();
    }
    qInfo().noquote() << "respuesta:" << answer;
    QVERIFY(turns.count() >= 2);
    QVERIFY(chat.messages()->data(chat.messages()->index(1), MessageModel::NoteRole).toString().isEmpty());
    QList<int> expected;
    for (int i = 1; i <= 60; ++i)
        expected.append(i);
    QCOMPARE(numbersIn(answer), expected);
    // Seguir no reprocesa la respuesta: como mucho, la costura.
    const QJsonObject second = turns.at(1).at(1).toJsonObject();
    QVERIFY(second.value("usage").toObject().value("prefill_tokens").toInt() <= 4);
}

// El contexto se llena a media respuesta: se suelta lo antiguo y sigue.
void RuntimeRealTest::siElContextoSeLlenaAMediaRespuestaSigue() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    ChatSession chat;
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"),
               {"--ctx", "1024"});
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    if (!chat.usesModelTemplate())
        QSKIP("sin plantilla del modelo no se puede seguir una respuesta");
    QCOMPARE(chat.contextLength(), 1024);
    QString filler;
    for (int i = 0; i < 24; ++i)
        filler += QStringLiteral("El informe número %1 no dice nada relevante sobre este asunto. ").arg(i);
    chat.send(filler + QStringLiteral("Responde solo: leído."));
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 180000);
    const int before = chat.contextUsed();
    qInfo().noquote() << "contexto tras el relleno:" << before << "| respuesta:"
                      << chat.messages()->data(chat.messages()->index(1), MessageModel::TextRole).toString();
    QVERIFY(before > 300 && before < 512);

    QSignalSpy turns(&chat.runtime(), &hexcore::RuntimeClient::turnCompleted);
    chat.send(QStringLiteral("Escribe los números del 1 al 200 separados por comas, en una sola línea y sin nada más."));
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    const QString answer = chat.messages()->data(chat.messages()->index(3), MessageModel::TextRole).toString();
    for (const auto& turn : turns) {
        const QJsonObject event = turn.at(1).toJsonObject();
        qInfo().noquote() << "tramo:" << event.value("finish_reason").toString()
                          << "| procesados" << event.value("usage").toObject().value("prefill_tokens").toInt()
                          << "reutilizados" << event.value("usage").toObject().value("prefill_reused").toInt()
                          << "contexto" << event.value("model_state").toObject().value("cache_position").toInt();
    }
    qInfo().noquote() << "contexto antes" << before << "| respuesta:" << answer;
    QCOMPARE(turns.first().at(1).toJsonObject().value("finish_reason").toString(), QStringLiteral("context_full"));
    QVERIFY(chat.messages()->data(chat.messages()->index(3), MessageModel::NoteRole).toString().isEmpty());
    QCOMPARE(chat.trimmedMessages(), 2);
    QList<int> expected;
    for (int i = 1; i <= 200; ++i)
        expected.append(i);
    QCOMPARE(numbersIn(answer), expected);
}

// La conversación se compacta dos veces: el modelo escribe la ficha, la pone al día
// y con ella contesta a lo que ya no tiene delante, también a lo que se corrigió.
// Con HEXCORE_THINK=<nivel>, pensando.
void RuntimeRealTest::compactaYSeAcuerda() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    hexcore::ConversationStore store;
    QVERIFY(store.open(QStringLiteral(":memory:")));
    ChatSession chat;
    chat.setStore(&store);
    QSignalSpy turns(&chat.runtime(), &hexcore::RuntimeClient::turnCompleted);
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"), {"--ctx", "8192"});
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    if (!chat.usesModelTemplate())
        QSKIP("sin plantilla del modelo no se compacta con ficha");
    chat.setThinkingLevel(qEnvironmentVariableIntValue("HEXCORE_THINK"));
    const auto say = [&](const QString& text) {
        chat.send(text);
        if (!QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 300000))
            return QString();
        const QString answer = chat.messages()->data(chat.messages()->index(chat.messages()->rowCount() - 1), MessageModel::TextRole).toString();
        qInfo().noquote() << "contexto" << chat.contextUsed() << "|" << text.left(70) << "->" << answer.left(300);
        return answer;
    };
    // La ficha se pide en español; con HEXCORE_CARD_LANG=en, la conversación va en inglés.
    const bool english = qEnvironmentVariable("HEXCORE_CARD_LANG") == QLatin1String("en");
    say(english ? QStringLiteral("Let's plan the office move. I'm Ana Ruiz, the budget is 4370 euros, the truck arrives on "
                                 "14 March and the new server's address is 10.0.7.23. Answer in one sentence.")
                : QStringLiteral("Vamos a preparar la mudanza de la oficina. Soy Ana Ruiz, el presupuesto es de 4370 euros, el "
                                 "camión llega el 14 de marzo y el servidor nuevo tiene la dirección 10.0.7.23. Contesta en una frase."));
    int note = 0;
    const auto fillUntil = [&](int compactions) {
        for (int i = 0; i < 12 && chat.compactions() < compactions; ++i) {
            QString text = (english ? QStringLiteral("Notes for room %1, answer only \"noted\":")
                                    : QStringLiteral("Notas de la sala %1, contesta solo «apuntado»:")).arg(++note);
            for (int k = 1; k <= 28; ++k)
                text += (english ? QStringLiteral(" Box %1-%2 holds things from shelf %3 and weighs %4 kilos.")
                                 : QStringLiteral(" La caja %1-%2 lleva material de la estantería %3 y pesa %4 kilos."))
                            .arg(note).arg(k).arg((note * 7 + k) % 19).arg((note * 5 + k * 3) % 23 + 2);
            say(text);
            // La ficha se escribe al acabar, sin que nadie la espere.
            QTest::qWaitFor([&] { return chat.compactions() >= compactions; }, chat.contextUsed() > 6200 ? 120000 : 300);
        }
        return chat.compactions() >= compactions;
    };
    const auto report = [&] {
        const QJsonObject event = turns.last().at(1).toJsonObject();
        const auto cards = store.cards(chat.currentConversation());
        qInfo().noquote() << "FICHA" << cards.size() << "| fin" << event["finish_reason"].toString() << "| leídos"
                          << event["usage"]["prefill_tokens"].toInt() << "reutilizados" << event["usage"]["prefill_reused"].toInt()
                          << "escritos" << event["usage"]["generated_tokens"].toInt() << "| soltados" << chat.trimmedMessages()
                          << "| quedan" << chat.contextUsed() << "\n" << (cards.isEmpty() ? QString() : cards.last().text);
    };
    QVERIFY(fillUntil(1));
    report();
    say(english ? QStringLiteral("Change of plans: the budget goes up to 5120 euros. Answer in one sentence.")
                : QStringLiteral("Cambio de planes: el presupuesto sube a 5120 euros. Contesta en una frase."));
    QVERIFY(fillUntil(2));
    report();
    const QString answer = say(english ? QStringLiteral("Remind me in a short list: my name, the budget we have now, the day the truck "
                                                        "arrives and the new server's address.")
                                       : QStringLiteral("Recuérdame en una lista corta: cómo me llamo, el presupuesto que tenemos ahora, qué día "
                                                        "llega el camión y la dirección del servidor nuevo."));
    qInfo().noquote() << "respuesta:" << answer;
    for (const char* fact : {"Ana", "14", "10.0.7.23"})
        QVERIFY2(answer.contains(QLatin1String(fact)), fact);
    QVERIFY(answer.contains(QRegularExpression(QStringLiteral("5[.,\\s]?120"))));
}

// Parar a media respuesta: el texto cortado que guarda el cliente tiene que
// ser lo que el motor conserva en el KV, o el turno siguiente lo reprocesa.
// Con una plantilla que reescribe el turno contestado eso no se puede ver: se
// exige lo que sí se puede reaprovechar (`mustReuse`).
void RuntimeRealTest::pararAMediaRespuestaYSeguir() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    ChatSession chat;
    QSignalSpy templates(&chat.runtime(), &RuntimeClient::chatTemplateReceived);
    QSignalSpy turns(&chat.runtime(), &RuntimeClient::turnCompleted);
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
    QVERIFY(!templates.isEmpty() && !turns.isEmpty());
    const QJsonObject stopped = turns.last().at(1).toJsonObject();
    QCOMPARE(stopped.value("model_state").toObject().value("cache_position").toInt(), afterStop);
    const bool rewrites = rewritesAnsweredTurn(templates.first().at(1).toString(), chat.runtime().model());

    chat.send(QStringLiteral("¿Cuál era mi número secreto? Responde solo con el número."));
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
    qInfo().noquote() << "cortada en" << partial << "caracteres; contexto tras parar" << afterStop
                      << "; reutilizados en el siguiente" << chat.lastPrefillReused()
                      << "; la plantilla reescribe el turno:" << rewrites << "; respuesta:" << text(3);
    QVERIFY(text(3).contains(QStringLiteral("7391")));
    QVERIFY2(chat.lastPrefillReused() >= mustReuse(stopped, rewrites),
             qPrintable(QStringLiteral("reutilizados %1, se esperaban al menos %2")
                            .arg(chat.lastPrefillReused()).arg(mustReuse(stopped, rewrites))));
}

// Guardar, cerrar el motor, volver a abrir y continuar: el modelo tiene que
// acordarse de lo que se dijo en la conversación guardada, y solo de eso.
void RuntimeRealTest::guardarCerrarReabrirYSeguir() {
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

// Adjuntar un texto sin escribir nada: lo lee y lo dice; no lo crea otra vez.
void RuntimeRealTest::unAdjuntoSinTextoNoEsUnEncargo() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    QTemporaryDir dir;
    const QString path = dir.filePath("01-el-grano-del-sur.md");
    {
        QFile out(path);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(QStringLiteral("# El grano del sur\n\n## La audiencia\n\nElías llegó al pozo al amanecer. El juez escuchó "
                                 "a las dos familias y mandó medir el agua con una vara de olivo.\n\n## La espiga negra\n\n"
                                 "El labrador guardaba una espiga negra en el zurrón. Nadie sabía de qué campo venía.\n\n"
                                 "## El pan de la puerta baja\n\nEn la puerta baja se repartía pan a los que volvían del sur.\n")
                      .toUtf8());
    }
    ChatSession chat;
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    int created = 0;
    for (int i = 0; i < 5; ++i) {
        chat.newConversation();
        chat.send(QStringLiteral("como va todo"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        chat.send({}, {}, {path});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 180000);
        const QModelIndex answer = chat.messages()->index(3);
        const bool wrote = !chat.messages()->data(answer, MessageModel::FilesRole).toList().isEmpty();
        created += wrote;
        qInfo().noquote() << (wrote ? "LO CREA:" : "lo lee:") << chat.messages()->data(answer, MessageModel::TextRole).toString();
    }
    QCOMPARE(created, 0);
}

// Un libro que no cabe (HEXCORE_BOOK=<fichero>): para leer más y para lo que no
// tiene delante usa `read_document`. HEXCORE_ASK=<pregunta> cambia la segunda.
void RuntimeRealTest::sigueLeyendoUnLibro() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    const QString book = qEnvironmentVariable("HEXCORE_BOOK");
    if (book.isEmpty())
        QSKIP("sin HEXCORE_BOOK");
    hexcore::ConversationStore store;
    QVERIFY(store.open(QStringLiteral(":memory:")));
    ChatSession chat;
    chat.setStore(&store);
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"), {"--ctx", "20480"});
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    const auto ask = [&](const QString& text, const QStringList& documents) {
        chat.send(text, {}, documents);
        return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 300000);
    };
    QVERIFY(ask(QStringLiteral("¿de qué va este documento?"), {book}));
    QVERIFY(ask(QStringLiteral("¿puedes leer más?"), {}));
    const QString first = store.messages(chat.currentConversation()).last().tools;
    QVERIFY(ask(qEnvironmentVariable("HEXCORE_ASK", QStringLiteral("¿qué dice de los gráficos de alta resolución?")), {}));
    const QString second = store.messages(chat.currentConversation()).last().tools;
    for (int row = 0; row < chat.messages()->rowCount(); ++row)
        qInfo().noquote() << row << chat.messages()->data(chat.messages()->index(row), MessageModel::TextRole).toString().left(900);
    for (const QString& tools : {first, second})
        for (const QJsonValue& round : QJsonDocument::fromJson(tools.toUtf8()).array())
            for (const QJsonValue& call : round.toArray())
                qInfo().noquote() << call["name"].toString() << QJsonDocument(call["arguments"].toObject()).toJson(QJsonDocument::Compact)
                                  << "->" << call["result"].toString().left(160);
    QVERIFY(first.contains(QStringLiteral("read_document")));
    QVERIFY(second.contains(QStringLiteral("read_document")));
}
