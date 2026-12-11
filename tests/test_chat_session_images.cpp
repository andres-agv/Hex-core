// Imágenes: las que se adjuntan y las que crea el modelo de imagen.
#include "chat_session_fixture.hpp"

class ChatSessionImagesTest : public QObject {
    Q_OBJECT
private slots:
    // ---- Imágenes ----

    void unMensajeConImagen() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QSignalSpy failures(&chat.runtime(), &hexcore::RuntimeClient::requestFailed);

        chat.send(QStringLiteral("¿color?"), {red});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        // El motor recibió los píxeles (2x3, primero rojo) y el marcador donde lo pone la plantilla.
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre{2x3 #ff0000}: <bos><user>(img)¿color?\nñ"));
        QVERIFY(textAt(chat, 1, MessageModel::NoteRole).isEmpty());
        // La imagen queda copiada en el almacén, y es esa copia la que se enseña.
        const auto saved = store.messages(chat.currentConversation());
        QCOMPARE(saved[0].images.size(), 1);
        QVERIFY(QFile::exists(store.imagePath(saved[0].images.first())));
        QCOMPARE(chat.messages()->data(chat.messages()->index(0), MessageModel::ImagesRole).toStringList(),
                 QStringList{QUrl::fromLocalFile(store.imagePath(saved[0].images.first())).toString()});
        QVERIFY(chat.messages()->data(chat.messages()->index(1), MessageModel::ImagesRole).toStringList().isEmpty());

        // El turno siguiente reenvía la conversación con su marcador y sin adjunto:
        // el motor ya tiene esa imagen.
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(chat, 3).startsWith(QStringLiteral("pre: <bos><user>(img)¿color?\n<assistant>pre{2x3")));
        QVERIFY(textAt(chat, 3).endsWith(QStringLiteral("<user>sigue\nñ")));
        QVERIFY(textAt(chat, 3, MessageModel::NoteRole).isEmpty());
        QCOMPARE(failures.count(), 0);
    }

    void unaImagenSinTextoYConUrl() {
        QTemporaryDir dir;
        const QString blue = picture(dir, "azul.png", Qt::blue);
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QString(), {QUrl::fromLocalFile(blue).toString()});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre{2x3 #0000ff}: <bos><user>(img)\nñ"));
        QCOMPARE(store.conversations().first().title, QStringLiteral("Image"));
    }

    void sinAlmacenLaImagenSeLeeDeDondeEsta() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("mira"), {red});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre{2x3 #ff0000}: <bos><user>(img)mira\nñ"));
        QCOMPARE(chat.messages()->data(chat.messages()->index(0), MessageModel::ImagesRole).toStringList(),
                 QStringList{QUrl::fromLocalFile(red).toString()});
    }

    void cuandoFormateaElMotorLaImagenVaConElMensaje() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        ChatSession chat;
        QVERIFY(startReady(chat));
        QVERIFY(!chat.usesModelTemplate());
        chat.send(QStringLiteral("mira"), {red});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("eco{2x3 #ff0000}: mira"));
    }

    void unModeloQueNoVeNoAceptaImagenes() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--no-vision"}));
        QVERIFY(!chat.vision());
        chat.send(QStringLiteral("mira"), {red});
        QCOMPARE(chat.messages()->rowCount(), 0);
        QCOMPARE(chat.state(), ChatSession::State::Ready);
    }

    void unFicheroQueNoEsImagenDaElMotivo() {
        QTemporaryDir dir;
        const QString path = dir.filePath("notas.png");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("esto no es una imagen");
        file.close();
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("mira"), {path});
        QCOMPARE(chat.state(), ChatSession::State::Ready);
        QCOMPARE(chat.messages()->rowCount(), 2);
        QVERIFY(!textAt(chat, 1, MessageModel::NoteRole).isEmpty());
        QVERIFY(!store.messages(chat.currentConversation())[0].inContext);
        // Y se puede seguir.
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("pre: <bos><user>hola\nñ"));
    }

    // Varias imágenes en un mensaje: van al motor en su orden, en un solo turno.
    void variasImagenesEnUnMensaje() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        const QString blue = picture(dir, "azul.png", Qt::blue);
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QSignalSpy failures(&chat.runtime(), &hexcore::RuntimeClient::requestFailed);
        QSignalSpy turns(&chat.runtime(), &hexcore::RuntimeClient::turnCompleted);

        chat.send(QStringLiteral("¿colores?"), {red, QUrl::fromLocalFile(blue).toString()});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre{2x3 #ff0000, 2x3 #0000ff}: <bos><user>(img)(img)¿colores?\nñ"));
        const auto saved = store.messages(chat.currentConversation());
        QCOMPARE(saved[0].images.size(), 2);
        QCOMPARE(chat.messages()->data(chat.messages()->index(0), MessageModel::ImagesRole).toStringList(),
                 (QStringList{QUrl::fromLocalFile(store.imagePath(saved[0].images[0])).toString(),
                              QUrl::fromLocalFile(store.imagePath(saved[0].images[1])).toString()}));

        // El turno siguiente no adjunta ninguna.
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(chat, 3).startsWith(QStringLiteral("pre: <bos><user>(img)(img)¿colores?\n")));
        QCOMPARE(turns.count(), 2);
        QCOMPARE(failures.count(), 0);
    }

    // Si una de las imágenes no se puede leer, el mensaje entero se rechaza y
    // las otras no se quedan colgadas en el motor.
    void siUnaDeVariasNoSeLeeNoSeEnviaNinguna() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        const QString bad = dir.filePath("notas.png");
        QFile file(bad);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("esto no es una imagen");
        file.close();
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QSignalSpy failures(&chat.runtime(), &hexcore::RuntimeClient::requestFailed);
        chat.send(QStringLiteral("mira"), {red, bad});
        QCOMPARE(chat.state(), ChatSession::State::Ready);
        QVERIFY(!textAt(chat, 1, MessageModel::NoteRole).isEmpty());
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("pre: <bos><user>hola\nñ"));
        QCOMPARE(failures.count(), 0);
    }

    // Al reabrir, el motor (otro, vacío) no tiene las imágenes: el turno nuevo
    // se las adjunta todas, sin que la persona haga nada.
    void alReabrirElMotorRecuperaLasImagenes() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        const QString blue = picture(dir, "azul.png", Qt::blue);
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        qint64 saved = 0;
        {
            ChatSession chat;
            chat.setStore(&store);
            QVERIFY(startReady(chat, {"--bos", "<bos>", "--reply", "vale"}));
            chat.send(QStringLiteral("una"), {red});
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            chat.send(QStringLiteral("otra"), {blue});
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            QVERIFY(textAt(chat, 3, MessageModel::NoteRole).isEmpty());
            saved = chat.currentConversation();
        }
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QSignalSpy failures(&chat.runtime(), &hexcore::RuntimeClient::requestFailed);
        QSignalSpy turns(&chat.runtime(), &hexcore::RuntimeClient::turnCompleted);
        chat.openConversation(saved);
        QCOMPARE(chat.messages()->rowCount(), 4);
        QCOMPARE(chat.messages()->data(chat.messages()->index(2), MessageModel::ImagesRole).toStringList().size(), 1);

        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 5), QStringLiteral(
            "pre{2x3 #ff0000, 2x3 #0000ff}: <bos><user>(img)una\n<assistant>vale\n<user>(img)otra\n<assistant>vale\n<user>sigue\nñ"));
        QVERIFY(textAt(chat, 5, MessageModel::NoteRole).isEmpty());
        // Un solo turno, con las dos imágenes adjuntas.
        QCOMPARE(turns.count(), 1);
        QCOMPARE(failures.count(), 0);
        QCOMPARE(chat.messages()->rowCount(), 6);
        QCOMPARE(store.messages(saved).size(), 6);
    }

    // Si el fichero de una imagen ya no está, el modelo se queda sin ella y la
    // conversación sigue.
    void siFaltaElFicheroDeUnaImagenSeSigueSinElla() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--reply", "vale"}));
        chat.send(QStringLiteral("una"), {red});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const qint64 saved = chat.currentConversation();
        QVERIFY(QFile::remove(store.imagePath(store.messages(saved)[0].images.first())));
        chat.newConversation();
        chat.openConversation(saved);
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("vale"));
        QVERIFY(textAt(chat, 3, MessageModel::NoteRole).isEmpty());
    }

    // Parar antes de que el motor procese nada deja la cuenta de imágenes
    // desajustada: el motor lo dice y se rehace sola, sin error a la vista.
    void siLaCuentaDeImagenesFallaSeRehace() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QSignalSpy failures(&chat.runtime(), &hexcore::RuntimeClient::requestFailed);
        chat.send(QStringLiteral("lento"), {red});
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1, MessageModel::NoteRole), QStringLiteral("cancelled"));
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("pre{2x3 #ff0000}: <bos><user>(img)lento\n<assistant>\n<user>sigue\nñ"));
        QVERIFY(textAt(chat, 3, MessageModel::NoteRole).isEmpty());
        // (Entre los fallos puede estar también la primera petición de parar, que
        // llega antes de que el turno esté activo y se repite sola.)
        int mismatches = 0;
        for (const auto& failure : failures)
            mismatches += failure.at(1).toString() == QLatin1String("image_marker_mismatch") ? 1 : 0;
        QCOMPARE(mismatches, 1);
    }

    // Con un modelo de imagen, el modelo de texto puede llamar a `create_image`:
    // escribe él el prompt, la imagen sale con la respuesta y se guarda con ella.
    // Con VRAM de sobra los dos motores siguen vivos.
    void creaUnaImagen() {
        QTemporaryDir dir;
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QVERIFY(!chat.imageNeedsSwap());
        QVERIFY(startReady(chat, withTools(kDrawFox)));
        QSignalSpy reloaded(&chat.runtime(), &hexcore::RuntimeClient::ready);
        chat.send(QStringLiteral("dibuja un zorro"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);

        const QVariantList generated = generatedAt(chat, 1);
        QCOMPARE(generated.size(), 1);
        const QVariantMap image = generated[0].toMap();
        QCOMPARE(image.value("width").toInt(), 1344);
        QCOMPARE(image.value("height").toInt(), 768);
        QCOMPARE(image.value("prompt").toString(), QStringLiteral("a red fox in the snow"));
        QCOMPARE(image.value("seed").toString(), QStringLiteral("42"));
        QCOMPARE(image.value("steps").toInt(), 4);
        QCOMPARE(image.value("model").toString(), QStringLiteral("flux2-prueba"));
        QCOMPARE(image.value("request").toString(), QStringLiteral("dibuja un zorro"));
        QVERIFY(!image.value("edited").toBool());
        const QString path = image.value("path").toString();
        QCOMPARE(QImage(path).size(), QSize(1344, 768));
        QCOMPARE(image.value("url").toString(), QUrl::fromLocalFile(path).toString());

        // Al modelo le vuelve un resumen, no la imagen, y sigue con su respuesta.
        const QString prompt = textAt(chat, 1);
        QVERIFY2(prompt.startsWith(QStringLiteral("pre: <bos>(tools)create_document;create_image;</tools><system>")),
                 qPrintable(prompt.left(200)));
        QVERIFY(prompt.contains(QStringLiteral("create it with create_image")));
        // Retocar no es cambiar de encuadre (con edit sale la misma foto), y lo que
        // decide hacer lo hace en esa respuesta, sin anunciarlo y pararse.
        QVERIFY(prompt.contains(QStringLiteral("for another viewpoint, angle, framing or scene")));
        QVERIFY(prompt.contains(QStringLiteral("call create_image in that same answer")));
        QVERIFY(prompt.contains(QStringLiteral("for another viewpoint, angle or framing, a new image without edit or seed")));
        QVERIFY(prompt.contains(QStringLiteral("(tool_response)The image was created and is shown to the person "
                                               "under your answer (1344x768, seed 42). Prompt used: \"a red fox in the snow\".")));
        QVERIFY(textAt(chat, 1, MessageModel::ActivityRole).isEmpty());
        QVERIFY(textAt(chat, 1, MessageModel::NoteRole).isEmpty());
        // No hizo falta cerrar el de texto, y el de imagen se queda cargado.
        QCOMPARE(reloaded.count(), 0);
        QVERIFY(chat.runtime().running());
        QVERIFY(chat.imageRuntime().running());

        // Guardada con la conversación: al reabrirla vuelve a estar.
        const qint64 id = chat.currentConversation();
        QVERIFY(store.messages(id)[1].tools.contains(QStringLiteral("a red fox in the snow")));
        chat.newConversation();
        QCOMPARE(chat.messages()->rowCount(), 0);
        chat.openConversation(id);
        const QVariantList reopened = generatedAt(chat, 1);
        QCOMPARE(reopened.size(), 1);
        QCOMPARE(reopened[0].toMap().value("path").toString(), path);
        QCOMPARE(reopened[0].toMap().value("seed").toString(), QStringLiteral("42"));
        // Y lo que usó, con su tiempo.
        const QVariantList used =
            chat.messages()->data(chat.messages()->index(1), MessageModel::ToolsUsedRole).toList();
        QCOMPARE(used.size(), 1);
        QCOMPARE(used[0].toMap().value("name").toString(), QStringLiteral("create_image"));
        QCOMPARE(used[0].toMap().value("count").toInt(), 1);
        QVERIFY(used[0].toMap().value("ms").toDouble() > 0);
        QCOMPARE(used[0].toMap().value("failed").toInt(), 0);

        // Y se va con ella.
        chat.newConversation();
        chat.deleteConversation(id);
        QVERIFY(!QFile::exists(path));
    }

    // Lo que el modelo le dice a la persona antes de llamar se queda a la vista
    // mientras se crea la imagen, y la respuesta final va detrás; así se guarda.
    void loDichoAntesDeLaLlamadaSeQueda() {
        QTemporaryDir dir;
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QVERIFY(startReady(chat, withTools(
            "[[\"Voy a dibujar un zorro.\",{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a red fox\"}}]]")));
        chat.send(QStringLiteral("dibuja un zorro"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        const QString answer = textAt(chat, 1);
        QVERIFY2(answer.startsWith(QStringLiteral("Voy a dibujar un zorro.\n\npre: ")), qPrintable(answer.left(120)));
        QCOMPARE(generatedAt(chat, 1).size(), 1);
        // La imagen sabe cuánto se dijo antes: el chat lo pone encima de ella
        // y lo de después, debajo.
        const int said = QStringLiteral("Voy a dibujar un zorro.").size();
        QCOMPARE(generatedAt(chat, 1).first().toMap().value(QStringLiteral("said")).toInt(), said);
        QCOMPARE(store.messages(chat.currentConversation())[1].text, answer);
        // Y lo sigue sabiendo al reabrir la conversación.
        ChatSession reopened;
        reopened.setStore(&store);
        reopened.openConversation(chat.currentConversation());
        QCOMPARE(generatedAt(reopened, 1).size(), 1);
        QCOMPARE(generatedAt(reopened, 1).first().toMap().value(QStringLiteral("said")).toInt(), said);
    }

    // Dice que la imagen está hecha sin haber llamado a create_image: Hex borra
    // esa respuesta y se lo recuerda una vez; entonces la crea de verdad.
    void siDiceQueLaHizoSinPedirlaSeLeRecuerda() {
        QTemporaryDir dir;
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QStringList args = withTools("[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a red fox\"}}]");
        args << "--lie" << "Aquí tienes la nueva versión de la imagen.";
        QVERIFY(startReady(chat, args));
        chat.send(QStringLiteral("ponle árboles"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(generatedAt(chat, 1).size(), 1);
        QVERIFY2(!textAt(chat, 1).contains(QStringLiteral("nueva versión")), qPrintable(textAt(chat, 1)));
        QVERIFY(!store.messages(chat.currentConversation())[1].text.contains(QStringLiteral("nueva versión")));
        // El recordatorio no queda en lo que dijo la persona.
        QCOMPARE(store.messages(chat.currentConversation())[0].text, QStringLiteral("ponle árboles"));
    }

    // Una respuesta que no habla de ninguna imagen se queda tal cual.
    void sinImagenNoSeLeInsiste() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QStringList args = withTools("[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a red fox\"}}]");
        args << "--lie" << "Aquí tienes: la capital de Francia es París.";
        QVERIFY(startReady(chat, args));
        chat.send(QStringLiteral("¿cuál es la capital de Francia?"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(generatedAt(chat, 1).size(), 0);
        QCOMPARE(textAt(chat, 1), QStringLiteral("Aquí tienes: la capital de Francia es París."));
    }

    // «Versión» sin ninguna imagen en la conversación es otra cosa (un manual,
    // un programa): la respuesta no se borra ni se le pide una imagen.
    void unaVersionDeOtraCosaNoEsUnaImagen() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QStringList args = withTools("[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a red fox\"}}]");
        args << "--lie" << "Aquí tienes la versión de 1979 del manual.";
        QVERIFY(startReady(chat, args));
        chat.send(QStringLiteral("búscame el manual del apple 2"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(generatedAt(chat, 1).size(), 0);
        QCOMPARE(textAt(chat, 1), QStringLiteral("Aquí tienes la versión de 1979 del manual."));
    }

    // Y mientras se crea se ve; si la persona para, es lo que queda.
    void loDichoAntesSeVeMientrasSeCrea() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QVERIFY(startReady(chat, withTools(
            "[[\"Voy a dibujar un zorro.\",{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a lento fox\"}}]]")));
        chat.send(QStringLiteral("dibuja un zorro"));
        QTRY_VERIFY_WITH_TIMEOUT(textAt(chat, 1, MessageModel::ActivityRole) == QStringLiteral("Creating the image…"), 10000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("Voy a dibujar un zorro."));
        QCOMPARE(generatedAt(chat, 1).first().toMap().value(QStringLiteral("said")).toInt(),
                 QStringLiteral("Voy a dibujar un zorro.").size());
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("Voy a dibujar un zorro."));
    }

    // Con más resolución, la misma forma con más píxeles, hasta lo que admite el
    // modelo (4 MP en el de pruebas); y el modelo sabe que puede pedirla.
    void masResolucion_data() {
        QTest::addColumn<QString>("arguments");
        QTest::addColumn<QSize>("size");
        QTest::newRow("cuadrada máxima") << QStringLiteral("\"resolution\":\"max\"") << QSize(2048, 2048);
        QTest::newRow("apaisada máxima") << QStringLiteral("\"aspect\":\"landscape\",\"resolution\":\"max\"")
                                         << QSize(2704, 1536);
        QTest::newRow("vertical alta") << QStringLiteral("\"aspect\":\"portrait\",\"resolution\":\"high\"")
                                       << QSize(1088, 1904);
        QTest::newRow("normal") << QStringLiteral("\"resolution\":\"standard\"") << QSize(1024, 1024);
        QTest::newRow("baja") << QStringLiteral("\"resolution\":\"low\"") << QSize(720, 720);
        QTest::newRow("baja apaisada") << QStringLiteral("\"aspect\":\"landscape\",\"resolution\":\"low\"")
                                       << QSize(944, 544);
    }

    void masResolucion() {
        QFETCH(QString, arguments);
        QFETCH(QSize, size);
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        const QString call = QStringLiteral("[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a red fox\",%1}}]")
                                 .arg(arguments);
        QVERIFY(startReady(chat, withTools(call.toUtf8().constData())));
        chat.send(QStringLiteral("dibuja un zorro en grande"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        const QVariantMap image = generatedAt(chat, 1).value(0).toMap();
        QCOMPARE(QSize(image.value("width").toInt(), image.value("height").toInt()), size);
        QCOMPARE(QImage(image.value("path").toString()).size(), size);
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("4K (8 megapixels) is not possible")));
    }

    // Si a lo grande no cabe en la tarjeta, sale más pequeña (lo más que cabe) y
    // el modelo lo sabe para decirlo.
    void sinMemoriaParaTanta() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QVERIFY(startReady(chat, withTools(QStringLiteral(
            "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"tarjeta de 8 gigas\",\"resolution\":\"max\"}}]"))));
        chat.send(QStringLiteral("dibújalo a 4K"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        const QVariantMap image = generatedAt(chat, 1).value(0).toMap();
        QCOMPARE(QSize(image.value("width").toInt(), image.value("height").toInt()), QSize(1456, 1456));
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("so it was made at 1456x1456, the largest that fits")));
        QVERIFY(textAt(chat, 1, MessageModel::NoteRole).isEmpty());
    }

    // Ni a la normal: el modelo sabe que falta memoria y que puede pedirla baja;
    // y si ni baja cabe, que no lo intente más.
    void sinMemoriaNiParaLaNormal() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QVERIFY(startReady(chat, withTools(QStringLiteral(
            "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"tarjeta de 2 gigas\",\"resolution\":\"max\"}}]"))));
        chat.send(QStringLiteral("dibuja algo"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QVERIFY(generatedAt(chat, 1).isEmpty());
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("enough free memory to create the image at 1024x1024")),
                 qPrintable(textAt(chat, 1).right(600)));
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("resolution low")));

        ChatSession other;
        other.setImageModel(imageModel(dir));
        other.setVramGb(100);
        QVERIFY(startReady(other, withTools(QStringLiteral(
            "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a fox sin vram\",\"resolution\":\"low\"}}]"))));
        other.send(QStringLiteral("dibuja algo"));
        QTRY_COMPARE_WITH_TIMEOUT(other.state(), ChatSession::State::Ready, 10000);
        QVERIFY(textAt(other, 1).contains(QStringLiteral("not even at 720x720, the smallest size")));
        QVERIFY(textAt(other, 1).contains(QStringLiteral("Do not try again")));
    }

    // Si no caben los dos, se cierra el de texto, se crea la imagen, se cierra
    // el de imagen y vuelve el de texto, que sigue la respuesta.
    void sinSitioSeCambiaDeModelo() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(0);
        QVERIFY(chat.imageNeedsSwap());
        QVERIFY(startReady(chat, withTools(kDrawFox)));
        QSignalSpy reloaded(&chat.runtime(), &hexcore::RuntimeClient::ready);
        QSignalSpy imageReady(&chat.imageRuntime(), &hexcore::RuntimeClient::ready);
        chat.send(QStringLiteral("dibuja un zorro"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(generatedAt(chat, 1).size(), 1);
        QCOMPARE(imageReady.count(), 1);
        QCOMPARE(reloaded.count(), 1);
        QVERIFY(chat.runtime().running());
        QTRY_VERIFY_WITH_TIMEOUT(!chat.imageRuntime().running(), 5000);
        // El de texto, ya de vuelta, recibió el resultado y contestó.
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("(tool_response)The image was created")));
        QVERIFY(textAt(chat, 1, MessageModel::NoteRole).isEmpty());
    }

    // «Hazlo más oscuro»: la imagen anterior va de referencia, con su semilla.
    void cambiarLaUltimaImagen() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QVERIFY(startReady(chat, withTools(
            "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a red fox in the snow\",\"edit\":true,\"seed\":7}}]")));
        // Sin imagen anterior no hay nada que cambiar: sale una nueva.
        chat.send(QStringLiteral("dibuja un zorro"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        const QVariantMap first = generatedAt(chat, 1).value(0).toMap();
        QVERIFY(!first.value("edited").toBool());
        QCOMPARE(first.value("seed").toString(), QStringLiteral("7"));
        QCOMPARE(first.value("width").toInt(), 1024);
        QVERIFY(QImage(first.value("path").toString()).pixelColor(0, 0).red() != 255);

        chat.send(QStringLiteral("hazlo más oscuro"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        const QVariantMap second = generatedAt(chat, 3).value(0).toMap();
        QVERIFY(second.value("edited").toBool());
        QCOMPARE(second.value("seed").toString(), QStringLiteral("7"));
        // El motor de pruebas pone el rojo a tope cuando recibe referencias.
        QCOMPARE(QImage(second.value("path").toString()).pixelColor(0, 0).red(), 255);
        QVERIFY(second.value("path").toString() != first.value("path").toString());
    }

    // Fondo transparente con un modelo que sabe hacerlo: la imagen se guarda con su
    // alfa y, al cambiarla, la referencia va con él y sigue transparente.
    void fondoTransparente() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(file(dir, QStringLiteral("hex-image-prueba.hnf"), "x"));
        chat.setVramGb(100);
        QVERIFY(startReady(chat, withTools(
            "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a fox logo isolated on a transparent "
            "background\",\"transparent\":true,\"edit\":true,\"seed\":3}}]")));
        chat.send(QStringLiteral("hazme un logo de un zorro sin fondo"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        const QVariantMap first = generatedAt(chat, 1).value(0).toMap();
        QVERIFY(first.value("transparent").toBool());
        const QImage picture(first.value("path").toString());
        QVERIFY(picture.hasAlphaChannel());
        QCOMPARE(picture.pixelColor(0, 0).alpha(), 0);
        QCOMPARE(picture.pixelColor(picture.width() - 1, 0).alpha(), 255);
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("It has a transparent background.")));
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("isolated on a")));

        chat.send(QStringLiteral("ponle las orejas más grandes"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        const QVariantMap second = generatedAt(chat, 3).value(0).toMap();
        QVERIFY(second.value("edited").toBool());
        QVERIFY(second.value("transparent").toBool());
        const QImage changed(second.value("path").toString());
        QCOMPARE(changed.pixelColor(0, 0).alpha(), 0);
        // El motor de pruebas pone el verde a 0x77 si la referencia llegó con alfa.
        QCOMPARE(changed.pixelColor(changed.width() - 1, 0).green(), 0x77);
    }

    // Con un modelo que no sabe hacer fondos transparentes, sale con fondo y el
    // modelo de texto lo sabe para decirlo.
    void fondoTransparenteSinModeloQueSepa() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QVERIFY(startReady(chat, withTools(
            "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a fox logo isolated on a transparent "
            "background\",\"transparent\":true}}]")));
        chat.send(QStringLiteral("hazme un logo de un zorro sin fondo"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        const QVariantMap image = generatedAt(chat, 1).value(0).toMap();
        QVERIFY(!image.value("transparent").toBool());
        QVERIFY(!QImage(image.value("path").toString()).hasAlphaChannel());
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("This image model cannot make transparent backgrounds")));
    }

    // No cabe ni con el de texto cerrado: se le dice al modelo por qué, y el de
    // texto vuelve igualmente.
    void laImagenNoCabe() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QVERIFY(startReady(chat, withTools(
            "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a fox sin vram\"}}]")));
        QSignalSpy reloaded(&chat.runtime(), &hexcore::RuntimeClient::ready);
        chat.send(QStringLiteral("dibuja un zorro"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QVERIFY(generatedAt(chat, 1).isEmpty());
        // Primero con los dos cargados; luego, con el de texto cerrado.
        QCOMPARE(reloaded.count(), 1);
        QVERIFY(textAt(chat, 1).contains(
            QStringLiteral("(tool_response)Error: the graphics card does not have enough free memory to create the "
                           "image at 1024x1024 (no cabe: faltan 900 MiB de VRAM). Call create_image again right away "
                           "with the same prompt and resolution low")));
        QVERIFY(chat.runtime().running());
    }

    // Parar mientras se crea: se cancela en el motor de imagen y el mensaje se
    // queda sin respuesta, como al parar una búsqueda.
    void pararMientrasSeCrea() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QVERIFY(startReady(chat, withTools(
            "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a lento fox\"}}]")));
        chat.send(QStringLiteral("dibuja un zorro"));
        QTRY_VERIFY_WITH_TIMEOUT(textAt(chat, 1, MessageModel::ActivityRole) == QStringLiteral("Creating the image…"), 10000);
        QCOMPARE(textAt(chat, 1, MessageModel::ActivityKindRole), QStringLiteral("image"));
        // Mientras se crea, su hueco: con su tamaño y el paso por el que va.
        const QVariantList drawing = generatedAt(chat, 1);
        QCOMPARE(drawing.size(), 1);
        QVERIFY(drawing[0].toMap().value("pending").toBool());
        QCOMPARE(drawing[0].toMap().value("width").toInt(), 1024);
        QTRY_COMPARE(generatedAt(chat, 1).value(0).toMap().value("steps").toInt(), 4);
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(textAt(chat, 1, MessageModel::NoteRole), QStringLiteral("cancelled"));
        QVERIFY(generatedAt(chat, 1).isEmpty());
        QVERIFY(textAt(chat, 1, MessageModel::ActivityRole).isEmpty());
        QVERIFY(chat.runtime().running());
        // El guion vuelve a pedir la misma imagen: se puede parar otra vez.
        chat.send(QStringLiteral("otra"));
        QTRY_VERIFY_WITH_TIMEOUT(textAt(chat, 3, MessageModel::ActivityRole) == QStringLiteral("Creating the image…"), 10000);
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(textAt(chat, 3, MessageModel::NoteRole), QStringLiteral("cancelled"));
    }

    // Sin modelo de imagen no se le ofrece la herramienta, y si la llama igual
    // se le dice que no hay.
    void sinModeloDeImagen() {
        ChatSession chat;
        QVERIFY(startReady(chat, withTools(kDrawFox)));
        chat.send(QStringLiteral("dibuja un zorro"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QVERIFY(textAt(chat, 1).startsWith(QStringLiteral("pre: <bos>(tools)create_document;</tools><system>")));
        QVERIFY(!textAt(chat, 1).contains(QStringLiteral("create_image.")));
        QVERIFY(generatedAt(chat, 1).isEmpty());
        QVERIFY(!chat.imageRuntime().running());
    }

    // Con un modelo de chat que el catálogo marca como flojo para imágenes,
    // tampoco se le ofrece aunque haya modelo de imagen.
    void conModeloFlojoNoSeOfreceLaImagen() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        chat.setImageChat(false);
        QVERIFY(startReady(chat, withTools(kDrawFox)));
        chat.send(QStringLiteral("dibuja un zorro"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QVERIFY(!textAt(chat, 1).contains(QStringLiteral("create_image.")));
        QVERIFY(generatedAt(chat, 1).isEmpty());
    }
};

QTEST_MAIN(ChatSessionImagesTest)
#include "test_chat_session_images.moc"
