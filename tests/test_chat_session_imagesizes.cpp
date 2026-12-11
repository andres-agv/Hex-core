// Tamaño de las imágenes que crea el modelo de imagen: la resolución pedida, lo
// que el modelo pinta de una vez y lo que cabe en la tarjeta.
#include "chat_session_fixture.hpp"

class ChatSessionImageSizesTest : public QObject {
    Q_OBJECT
private slots:
    // Con más resolución, la misma forma con más píxeles; una imagen nueva, hasta
    // unos 2 MP aunque se pida la máxima (más grande, el modelo repite el motivo).
    void masResolucion_data() {
        QTest::addColumn<QString>("arguments");
        QTest::addColumn<QSize>("size");
        QTest::newRow("cuadrada máxima") << QStringLiteral("\"resolution\":\"max\"") << QSize(1440, 1440);
        QTest::newRow("apaisada máxima") << QStringLiteral("\"aspect\":\"landscape\",\"resolution\":\"max\"")
                                         << QSize(1904, 1088);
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
        QCOMPARE(textAt(chat, 1).contains(QStringLiteral("and not larger: in one go the image model repeats")),
                 arguments.contains(QStringLiteral("max")));
    }

    // La máxima sí se alcanza ampliando la última imagen, que va de referencia y
    // fija la composición.
    void ampliarLaUltimaImagen() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QVERIFY(startReady(chat, withTools(
            "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a red fox\",\"aspect\":\"landscape\","
            "\"edit\":true,\"seed\":5,\"resolution\":\"max\"}}]")));
        chat.send(QStringLiteral("dibuja un zorro en grande"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        const QVariantMap first = generatedAt(chat, 1).value(0).toMap();
        QCOMPARE(QSize(first.value("width").toInt(), first.value("height").toInt()), QSize(1904, 1088));
        chat.send(QStringLiteral("más grande"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        const QVariantMap second = generatedAt(chat, 3).value(0).toMap();
        QVERIFY(second.value("edited").toBool());
        QCOMPARE(QSize(second.value("width").toInt(), second.value("height").toInt()), QSize(2704, 1536));
    }

    // Un modelo que anuncia lo que pinta de una vez y no admite referencias (como
    // Qwen-Image): ni la máxima ni «editar» pasan de ahí, y el modelo de texto lo sabe.
    void sinReferenciasNoPasaDeLoNativo() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(file(dir, QStringLiteral("qwen-image-prueba.hnf"), "x"));
        chat.setVramGb(100);
        QVERIFY(startReady(chat, withTools(
            "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a red fox\",\"aspect\":\"landscape\","
            "\"edit\":true,\"seed\":5,\"resolution\":\"max\"}}]")));
        for (int row : {1, 3}) {
            chat.send(QStringLiteral("dibuja un zorro en grande"));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
            const QVariantMap image = generatedAt(chat, row).value(0).toMap();
            QCOMPARE(QSize(image.value("width").toInt(), image.value("height").toInt()), QSize(1680, 960));
            QVERIFY(textAt(chat, row).contains(QStringLiteral("the most this image model paints well")));
        }
    }

    // Si a lo grande no cabe en la tarjeta, sale más pequeña (lo más que cabe) y
    // el modelo lo sabe para decirlo.
    void sinMemoriaParaTanta() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QVERIFY(startReady(chat, withTools(QStringLiteral(
            "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"tarjeta de 8 gigas\",\"edit\":true,"
            "\"seed\":5,\"resolution\":\"max\"}}]"))));
        chat.send(QStringLiteral("dibuja algo"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        chat.send(QStringLiteral("amplíalo a 4K"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        const QVariantMap image = generatedAt(chat, 3).value(0).toMap();
        QCOMPARE(QSize(image.value("width").toInt(), image.value("height").toInt()), QSize(1456, 1456));
        QVERIFY(textAt(chat, 3).contains(QStringLiteral("so it was made at 1456x1456, the largest that fits")));
        QVERIFY(textAt(chat, 3, MessageModel::NoteRole).isEmpty());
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
};

QTEST_MAIN(ChatSessionImageSizesTest)
#include "test_chat_session_imagesizes.moc"
