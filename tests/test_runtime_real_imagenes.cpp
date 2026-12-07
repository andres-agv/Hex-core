// Pruebas de RuntimeRealTest: crear imágenes y mirarlas (visión).
#include "test_runtime_real.hpp"

// El modelo de texto pide imágenes con `create_image` y el de imagen las crea,
// cerrando el de texto y volviéndolo a cargar (HEXCORE_IMAGE_SWAP=0 deja los dos
// cargados). Crea una, la cambia y para una tercera a medias. Con
// HEXCORE_IMAGE_OUT=<carpeta> deja allí las imágenes.
void RuntimeRealTest::creaImagenesConElModeloReal() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    const QString imageModel = qEnvironmentVariable("HEXCORE_IMAGE_MODEL");
    if (qEnvironmentVariable("HEXCORE_RUNTIME").isEmpty() || qEnvironmentVariable("HEXCORE_MODEL").isEmpty() ||
        imageModel.isEmpty())
        QSKIP("HEXCORE_RUNTIME, HEXCORE_MODEL y HEXCORE_IMAGE_MODEL sin definir");
    ChatSession chat;
    chat.setImageModel(imageModel);
    chat.setVramGb(qEnvironmentVariable("HEXCORE_IMAGE_SWAP") == QLatin1String("0") ? 1000 : 0);
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"), {"--ctx", "auto"});
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    if (!chat.canUseTools())
        QSKIP("este modelo no llama a herramientas");
    chat.setTemperature(0);
    QStringList activity;
    connect(chat.messages(), &QAbstractItemModel::dataChanged, this,
            [&](const QModelIndex& index, const QModelIndex&, const QList<int>& roles) {
        const QString now = index.data(MessageModel::ActivityRole).toString();
        if (roles.contains(MessageModel::ActivityRole) && !now.isEmpty() && (activity.isEmpty() || activity.last() != now))
            activity.append(now);
    });
    const QString out = qEnvironmentVariable("HEXCORE_IMAGE_OUT");
    const auto ask = [&](const QString& text, int row) {
        activity.clear();
        QElapsedTimer timer;
        timer.start();
        chat.send(text);
        QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 600000);
        const QVariantList generated = chat.messages()->data(chat.messages()->index(row),
                                                             MessageModel::GeneratedRole).toList();
        qInfo().noquote() << "\n>>" << text << QStringLiteral("(%1 s)").arg(timer.elapsed() / 1000.0, 0, 'f', 1)
                          << "\n   actividad:" << activity.join(QStringLiteral(" | "))
                          << "\n   respuesta:" << chat.messages()->data(chat.messages()->index(row), MessageModel::TextRole).toString()
                          << "\n   nota:" << chat.messages()->data(chat.messages()->index(row), MessageModel::NoteRole).toString();
        for (const QVariant& g : generated) {
            const QVariantMap image = g.toMap();
            qInfo().noquote() << "   imagen:" << image.value("width").toInt() << "x" << image.value("height").toInt()
                              << "semilla" << image.value("seed").toString() << "pasos" << image.value("steps").toInt()
                              << QStringLiteral("%1 s").arg(image.value("seconds").toDouble(), 0, 'f', 1)
                              << (image.value("edited").toBool() ? "editada" : "nueva")
                              << "\n   prompt:" << image.value("prompt").toString();
            if (!out.isEmpty())
                QFile::copy(image.value("path").toString(),
                            QDir(out).filePath(QStringLiteral("fila%1-%2.png").arg(row).arg(image.value("seed").toString())));
        }
        return generated;
    };
    const QVariantList first = ask(QStringLiteral("Dibújame un gato naranja durmiendo encima de un libro abierto."), 1);
    QCOMPARE(first.size(), 1);
    QVERIFY(QImage(first[0].toMap().value("path").toString()).width() > 0);
    QVERIFY(chat.runtime().running());
    const QVariantList second = ask(QStringLiteral("Hazlo de noche, con una lámpara encendida."), 3);
    QCOMPARE(second.size(), 1);
    // Lo cambia sobre la anterior: con ella de referencia o con su misma semilla.
    QVERIFY(second[0].toMap().value("edited").toBool() ||
            second[0].toMap().value("seed") == first[0].toMap().value("seed"));

    // Parar a medias: el de texto vuelve y se puede seguir.
    activity.clear();
    chat.send(QStringLiteral("Ahora dibuja un faro en una tormenta."));
    QTRY_VERIFY_WITH_TIMEOUT(chat.messages()->data(chat.messages()->index(5), MessageModel::ActivityRole)
                                 .toString().startsWith(QStringLiteral("Creating the image")), 300000);
    chat.stop();
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    qInfo().noquote() << "\n>> parar: actividad:" << activity.join(QStringLiteral(" | ")) << "nota:"
                      << chat.messages()->data(chat.messages()->index(5), MessageModel::NoteRole).toString();
    QCOMPARE(chat.messages()->data(chat.messages()->index(5), MessageModel::NoteRole).toString(),
             QStringLiteral("cancelled"));
    QVERIFY(chat.runtime().running());
    ask(QStringLiteral("¿Qué me dibujaste antes?"), 7);
}

// Imágenes con el prompt formateado aquí: la imagen ya procesada se queda en el
// KV y los turnos siguientes, que reenvían la conversación entera con su
// marcador, no la vuelven a pedir ni duplican nada.
void RuntimeRealTest::imagenesConElPromptEntero() {
    RuntimeClient client;
    QSignalSpy ready(&client, &RuntimeClient::ready);
    client.start(qEnvironmentVariable("HEXCORE_RUNTIME"), {"--model", qEnvironmentVariable("HEXCORE_MODEL")});
    QVERIFY2(ready.wait(300000), "el modelo no llegó a estar listo");
    if (!client.model().multimodal || client.model().chatTemplateBytes == 0 || !client.model().announcesTokens)
        QSKIP("hace falta un modelo con visión y plantilla");
    QSignalSpy received(&client, &RuntimeClient::chatTemplateReceived);
    client.requestChatTemplate();
    QVERIFY(received.wait(10000));
    hexcore::ChatTemplate chatTemplate;
    QString error;
    QVERIFY2(chatTemplate.load(received.first().at(1).toString(), &error), qPrintable(error));
    const bool rewrites = rewritesAnsweredTurn(received.first().at(1).toString(), client.model());

    QSignalSpy completed(&client, &RuntimeClient::turnCompleted);
    QSignalSpy errors(&client, &RuntimeClient::requestFailed);
    connect(&client, &RuntimeClient::requestFailed, this,
            [](const QString&, const QString& code, const QString& message) { qInfo().noquote() << "error:" << code << message; });
    const QJsonObject generation{{"temperature", 0}, {"max_visible_tokens", 24}, {"max_thinking_tokens", 0},
                                 {"preformatted", true}, {"reuse_prefix", true}, {"close_turn", false}};
    const auto solid = [&](const QColor& colour) {
        QImage image(224, 224, QImage::Format_RGB888);
        image.fill(colour);
        return client.sendImage(QByteArray(reinterpret_cast<const char*>(image.constBits()), image.sizeInBytes()),
                                image.width(), image.height(), int(image.bytesPerLine()));
    };
    const auto withImage = [](const QString& text) {
        return QJsonObject{{"role", "user"},
                           {"content", QJsonArray{QJsonObject{{"type", "image"}},
                                                  QJsonObject{{"type", "text"}, {"text", text}}}}};
    };
    QJsonArray history;
    const auto ask = [&](const QJsonObject& message, const QStringList& attachments, QJsonObject* event) {
        hexcore::ChatTemplate::Inputs inputs;
        inputs.messages = history;
        inputs.messages.append(message);
        inputs.bosToken = client.model().bosToken;
        inputs.eosToken = client.model().eosToken;
        inputs.extra = {{"enable_thinking", false}};
        QString prompt, why;
        if (!chatTemplate.render(inputs, &prompt, &why)) {
            qWarning().noquote() << "plantilla:" << why;
            return false;
        }
        completed.clear();
        errors.clear();
        client.sendTurn({QJsonObject{{"role", "user"}, {"content", prompt}}}, generation, "0", attachments);
        if (!QTest::qWaitFor([&] { return completed.count() + errors.count() > 0; }, 180000) || completed.isEmpty())
            return false;
        *event = completed.first().at(1).toJsonObject();
        history.append(message);
        history.append(QJsonObject{{"role", "assistant"}, {"content", event->value("visible_text").toString()}});
        qInfo().noquote() << "respuesta:" << event->value("visible_text").toString()
                          << "| procesados" << event->value("usage").toObject().value("prefill_tokens").toInt()
                          << "reutilizados" << event->value("usage").toObject().value("prefill_reused").toInt()
                          << "contexto" << event->value("model_state").toObject().value("cache_position").toInt();
        return true;
    };
    const auto position = [](const QJsonObject& event) {
        return event.value("model_state").toObject().value("cache_position").toInt();
    };
    const auto reused = [](const QJsonObject& event) {
        return event.value("usage").toObject().value("prefill_reused").toInt();
    };

    // Los puestos que ocupa el prompt de un turno, imágenes incluidas.
    const auto promptPositions = [](const QJsonObject& event) {
        return event.value("model_state").toObject().value("cache_position_before").toInt() +
               event.value("usage").toObject().value("prefill_tokens").toInt();
    };

    // La misma pregunta sin imagen, para saber cuánto ocupa la imagen.
    const QString colourQuestion = QStringLiteral("¿De qué color es esta imagen? Responde con una sola palabra.");
    QJsonObject plain;
    QVERIFY(ask(QJsonObject{{"role", "user"}, {"content", colourQuestion}}, {}, &plain));
    history = QJsonArray();
    client.send({{"type", "reset"}, {"session", "0"}});

    QJsonObject first, second, third;
    QVERIFY(ask(withImage(colourQuestion), {solid(Qt::red)}, &first));
    QVERIFY(first.value("visible_text").toString().contains(QStringLiteral("roj"), Qt::CaseInsensitive));
    const int afterFirst = position(first);
    // La imagen ocupa decenas de puestos como poco, no solo su marcador. Cuántos
    // depende del modelo: el Qwen 3.5 da muchos menos que Gemma 4.
    qInfo() << "puestos de la imagen:" << promptPositions(first) - promptPositions(plain);
    QVERIFY2(promptPositions(first) - promptPositions(plain) >= 32,
             qPrintable(QStringLiteral("la imagen ocupa %1 puestos").arg(promptPositions(first) - promptPositions(plain))));

    // Solo texto: la imagen sigue ahí y no se vuelve a procesar.
    QVERIFY(ask(QJsonObject{{"role", "user"}, {"content", QStringLiteral("Dilo otra vez, en mayúsculas.")}}, {}, &second));
    QVERIFY(second.value("visible_text").toString().contains(QStringLiteral("ROJ")));
    QVERIFY2(reused(second) >= mustReuse(first, rewrites), "el turno de texto reprocesó la imagen");
    QVERIFY(position(second) < afterFirst + 80);

    // Otra imagen: se procesa solo la nueva.
    QVERIFY(ask(withImage(QStringLiteral("¿Y esta otra? Una sola palabra.")), {solid(Qt::blue)}, &third));
    QVERIFY(third.value("visible_text").toString().contains(QStringLiteral("azul"), Qt::CaseInsensitive));
    QVERIFY2(reused(third) >= mustReuse(second, rewrites), "el segundo adjunto hizo reprocesar lo anterior");

    // Con el KV vacío las imágenes del prompt ya no están: se dice, no se inventa.
    client.send({{"type", "reset"}, {"session", "0"}});
    QJsonObject fourth;
    QVERIFY(!ask(QJsonObject{{"role", "user"}, {"content", QStringLiteral("¿Cuántas imágenes te he enseñado?")}}, {}, &fourth));
    QCOMPARE(errors.count(), 1);
    QCOMPARE(errors.first().at(1).toString(), QStringLiteral("image_marker_mismatch"));
}

// Lo mismo desde la sesión de chat, con disco por medio: enviar una imagen,
// seguir hablando, cerrar el motor, reabrir la conversación y que el modelo
// vuelva a ver la imagen guardada.
void RuntimeRealTest::imagenesEnLaSesionYAlReabrir() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    QTemporaryDir dir;
    QImage picture(320, 240, QImage::Format_RGB888);
    picture.fill(Qt::red);
    const QString red = dir.filePath("roja.png");
    QVERIFY(picture.save(red));
    const QString path = dir.filePath("conversations.db");
    qint64 saved = 0;
    int beforeClosing = 0;
    {
        hexcore::ConversationStore store;
        QVERIFY(store.open(path));
        ChatSession chat;
        chat.setStore(&store);
        QSignalSpy templates(&chat.runtime(), &RuntimeClient::chatTemplateReceived);
        QSignalSpy turns(&chat.runtime(), &RuntimeClient::turnCompleted);
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        if (!chat.vision() || !chat.usesModelTemplate())
            QSKIP("hace falta un modelo con visión y plantilla");
        const auto text = [&](int row, int role = MessageModel::TextRole) {
            return chat.messages()->data(chat.messages()->index(row), role).toString();
        };
        chat.send(QStringLiteral("¿De qué color es esta imagen? Responde con una sola palabra."), {red});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 180000);
        QVERIFY2(text(1).contains(QStringLiteral("roj"), Qt::CaseInsensitive), qPrintable(text(1) + text(1, MessageModel::NoteRole)));
        const int afterImage = chat.contextUsed();
        QVERIFY(!templates.isEmpty() && !turns.isEmpty());
        const QJsonObject imageTurn = turns.last().at(1).toJsonObject();
        const bool rewrites = rewritesAnsweredTurn(templates.first().at(1).toString(), chat.runtime().model());
        chat.send(QStringLiteral("Dilo otra vez, en mayúsculas."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        qInfo().noquote() << "con imagen:" << text(1) << "| después:" << text(3) << "| contexto tras la imagen"
                          << afterImage << "reutilizados" << chat.lastPrefillReused();
        QVERIFY(text(3).contains(QStringLiteral("ROJ")));
        QVERIFY(chat.lastPrefillReused() >= mustReuse(imageTurn, rewrites));
        beforeClosing = chat.contextUsed();
        saved = chat.currentConversation();
    }
    hexcore::ConversationStore store;
    QVERIFY(store.open(path));
    ChatSession chat;
    chat.setStore(&store);
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    QSignalSpy failures(&chat.runtime(), &RuntimeClient::requestFailed);
    chat.openConversation(saved);
    QCOMPARE(chat.messages()->rowCount(), 4);
    chat.send(QStringLiteral("Mira otra vez la imagen: ¿es roja, verde o azul? Una sola palabra."));
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 180000);
    const QString answer = chat.messages()->data(chat.messages()->index(5), MessageModel::TextRole).toString();
    qInfo().noquote() << "al reabrir:" << answer << "| contexto" << chat.contextUsed();
    QVERIFY(chat.messages()->data(chat.messages()->index(5), MessageModel::NoteRole).toString().isEmpty());
    QVERIFY(answer.contains(QStringLiteral("roj"), Qt::CaseInsensitive));
    QCOMPARE(failures.count(), 0);
    // La imagen ocupa su sitio en el contexto: no se ha quedado en solo texto. Con
    // ella, el contexto crece respecto al de antes de cerrar (se suma un turno
    // corto); sin ella, bajaría lo que ocupa la imagen, que es más que ese turno.
    qInfo() << "contexto antes de cerrar" << beforeClosing << "| al reabrir" << chat.contextUsed();
    QVERIFY(chat.contextUsed() > beforeClosing);
}

// Varias imágenes en un mismo turno, y una conversación entera con imágenes
// devuelta al motor de una vez (lo que hace falta al reabrirla).
void RuntimeRealTest::variasImagenesEnUnTurno() {
    RuntimeClient client;
    QSignalSpy ready(&client, &RuntimeClient::ready);
    client.start(qEnvironmentVariable("HEXCORE_RUNTIME"), {"--model", qEnvironmentVariable("HEXCORE_MODEL")});
    QVERIFY2(ready.wait(300000), "el modelo no llegó a estar listo");
    if (!client.model().multimodal || client.model().chatTemplateBytes == 0 || !client.model().announcesTokens)
        QSKIP("hace falta un modelo con visión y plantilla");
    QSignalSpy received(&client, &RuntimeClient::chatTemplateReceived);
    client.requestChatTemplate();
    QVERIFY(received.wait(10000));
    hexcore::ChatTemplate chatTemplate;
    QString error;
    QVERIFY2(chatTemplate.load(received.first().at(1).toString(), &error), qPrintable(error));
    const bool rewrites = rewritesAnsweredTurn(received.first().at(1).toString(), client.model());

    QSignalSpy completed(&client, &RuntimeClient::turnCompleted);
    QSignalSpy errors(&client, &RuntimeClient::requestFailed);
    connect(&client, &RuntimeClient::requestFailed, this,
            [](const QString&, const QString& code, const QString& message) { qInfo().noquote() << "error:" << code << message; });
    const QJsonObject generation{{"temperature", 0}, {"max_visible_tokens", 32}, {"max_thinking_tokens", 0},
                                 {"preformatted", true}, {"reuse_prefix", true}, {"close_turn", false}};
    const auto solid = [&](const QColor& colour) {
        QImage image(224, 224, QImage::Format_RGB888);
        image.fill(colour);
        return client.sendImage(QByteArray(reinterpret_cast<const char*>(image.constBits()), image.sizeInBytes()),
                                image.width(), image.height(), int(image.bytesPerLine()));
    };
    const auto user = [](const QString& text, int images) {
        if (images == 0)
            return QJsonObject{{"role", "user"}, {"content", text}};
        QJsonArray parts;
        for (int i = 0; i < images; ++i)
            parts.append(QJsonObject{{"type", "image"}});
        parts.append(QJsonObject{{"type", "text"}, {"text", text}});
        return QJsonObject{{"role", "user"}, {"content", parts}};
    };
    // Envía `messages` enteros y devuelve el evento final, o vacío si falló.
    const auto run = [&](const QJsonArray& messages, const QStringList& attachments) {
        hexcore::ChatTemplate::Inputs inputs;
        inputs.messages = messages;
        inputs.bosToken = client.model().bosToken;
        inputs.eosToken = client.model().eosToken;
        inputs.extra = {{"enable_thinking", false}};
        QString prompt, why;
        if (!chatTemplate.render(inputs, &prompt, &why))
            return QJsonObject();
        completed.clear();
        errors.clear();
        client.sendTurn({QJsonObject{{"role", "user"}, {"content", prompt}}}, generation, "0", attachments);
        if (!QTest::qWaitFor([&] { return completed.count() + errors.count() > 0; }, 180000) || completed.isEmpty())
            return QJsonObject();
        const QJsonObject event = completed.first().at(1).toJsonObject();
        qInfo().noquote() << "respuesta:" << event.value("visible_text").toString()
                          << "| procesados" << event.value("usage").toObject().value("prefill_tokens").toInt()
                          << "reutilizados" << event.value("usage").toObject().value("prefill_reused").toInt()
                          << "contexto" << event.value("model_state").toObject().value("cache_position").toInt();
        return event;
    };
    const auto answer = [](const QJsonObject& event) { return event.value("visible_text").toString(); };
    const auto position = [](const QJsonObject& event) {
        return event.value("model_state").toObject().value("cache_position").toInt();
    };
    const auto inOrder = [](const QString& text, const QString& first, const QString& second) {
        const qsizetype a = text.indexOf(first, 0, Qt::CaseInsensitive);
        const qsizetype b = text.indexOf(second, 0, Qt::CaseInsensitive);
        return a >= 0 && b > a;
    };

    const auto promptPositions = [](const QJsonObject& event) {
        return event.value("model_state").toObject().value("cache_position_before").toInt() +
               event.value("usage").toObject().value("prefill_tokens").toInt();
    };

    // Dos imágenes en un mensaje: las ve las dos y en su orden.
    const QString question = QStringLiteral("¿De qué color es cada una de estas dos imágenes, en orden? Responde solo con los dos colores.");
    // La misma pregunta sin imágenes, para saber cuánto ocupan.
    const QJsonObject plain = run(QJsonArray{user(question, 0)}, {});
    QVERIFY(!plain.isEmpty());
    client.send({{"type", "reset"}, {"session", "0"}});
    QJsonArray history{user(question, 2)};
    const QJsonObject both = run(history, {solid(Qt::red), solid(Qt::blue)});
    QVERIFY(!both.isEmpty());
    QVERIFY2(inOrder(answer(both), "roj", "azul"), qPrintable(answer(both)));
    // Dos imágenes, decenas de puestos cada una como poco (ver imagenesConElPromptEntero).
    qInfo() << "puestos de las dos imágenes:" << promptPositions(both) - promptPositions(plain);
    QVERIFY(promptPositions(both) - promptPositions(plain) >= 64);

    // El turno siguiente no reprocesa ninguna.
    history.append(QJsonObject{{"role", "assistant"}, {"content", answer(both)}});
    history.append(user(QStringLiteral("¿Y cuál era la primera? Una sola palabra."), 0));
    const QJsonObject after = run(history, {});
    QVERIFY(!after.isEmpty());
    QVERIFY(answer(after).contains(QStringLiteral("roj"), Qt::CaseInsensitive));
    QVERIFY(after.value("usage").toObject().value("prefill_reused").toInt() >= mustReuse(both, rewrites));

    // Con el KV vacío, la conversación entera con sus dos imágenes vuelve en un
    // solo turno, y el modelo contesta lo mismo.
    client.send({{"type", "reset"}, {"session", "0"}});
    const QJsonObject restored = run(history, {solid(Qt::red), solid(Qt::blue)});
    QVERIFY(!restored.isEmpty());
    QCOMPARE(answer(restored), answer(after));
    QCOMPARE(position(restored), position(after));

    // Imágenes en mensajes distintos, con mucho texto entre medias: el texto
    // lejano a un marcador va por el camino normal y la imagen se sigue viendo.
    client.send({{"type", "reset"}, {"session", "0"}});
    QString filler;
    for (int i = 0; i < 120; ++i)
        filler += QStringLiteral("El informe número %1 no dice nada relevante sobre este asunto. ").arg(i);
    QJsonArray longHistory{
        user(QStringLiteral("Recuerda esta imagen, te preguntaré luego. Responde solo: vale."), 1),
        QJsonObject{{"role", "assistant"}, {"content", "Vale."}},
        user(filler + QStringLiteral("Responde solo: leído."), 0),
        QJsonObject{{"role", "assistant"}, {"content", "Leído."}},
        user(QStringLiteral("¿De qué color es esta otra imagen, y de qué color era la primera? Responde solo con los dos colores, primero el de esta."), 1)};
    const QJsonObject far = run(longHistory, {solid(Qt::green), solid(Qt::red)});
    QVERIFY(!far.isEmpty());
    // El relleno deja la imagen del principio muy lejos del final: bastante más que
    // los 512 tokens que el motor manda junto a un marcador. El Qwen 3.5 lo mete en
    // menos puestos que Gemma 4 (1.917 frente a 2.297, medido).
    QVERIFY(position(far) > 1500);
    QVERIFY2(inOrder(answer(far), "roj", "verde"), qPrintable(answer(far)));

    // Más adjuntos que marcadores, o menos: se dice.
    client.send({{"type", "reset"}, {"session", "0"}});
    QVERIFY(run(QJsonArray{user(question, 2)}, {solid(Qt::red)}).isEmpty());
    QCOMPARE(errors.count(), 1);
    QCOMPARE(errors.first().at(1).toString(), QStringLiteral("image_marker_mismatch"));
}
