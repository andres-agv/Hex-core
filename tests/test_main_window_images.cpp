// Las imágenes que crea el modelo de imagen, mientras se hacen y ya hechas.
// La ventana de verdad sobre el runtime de mentira; lo común, en window_test_support.
#include <functional>
#include "window_test_support.hpp"

class MainWindowImagesTest : public WindowTestBase {
    Q_OBJECT

private slots:
    void init() { resetSettings(); }

    // Con un modelo de imagen, la imagen que pide el modelo de texto sale debajo
    // de su respuesta, con «Detalles» plegado (lo que pidió la persona, el prompt,
    // la semilla…) y para guardarla.
    void elModeloCreaUnaImagen() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QString flux = dir.filePath(QStringLiteral("flux2-prueba.hnf"));
        {
            QFile model(flux);
            QVERIFY(model.open(QIODevice::WriteOnly) && model.write("x") == 1);
        }
        m_settings.setImageModelPath(flux);
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QCOMPARE(chat.imageModel(), flux);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "Aquí tienes el zorro en la nieve.", "--tools",
                    "--calls",
                    "[[\"Voy a dibujar un zorro.\",{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a red fox in "
                    "the snow, soft morning light\",\"aspect\":\"landscape\"}}]]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("dibújame un zorro en la nieve"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(shown(window->contentItem(), QStringLiteral("generatedPicture")), 5000);
        QVERIFY(!shown(window->contentItem(), QStringLiteral("imageDetails")));
        // Los botones, dentro de la imagen.
        QQuickItem* toggle = shown(window->contentItem(), QStringLiteral("imageDetailsToggle"));
        QVERIFY(toggle);
        QQuickItem* picture = shown(window->contentItem(), QStringLiteral("generatedPicture"));
        QVERIFY(picture->isAncestorOf(toggle));
        // En el orden en que lo dijo: lo de antes de pedirla encima, la imagen, y
        // lo que escribió después, debajo.
        std::function<QString(QQuickItem*)> textIn = [&](QQuickItem* item) {
            QString all = item->property("text").toString();
            for (QQuickItem* child : item->childItems())
                all += QLatin1Char(' ') + textIn(child);
            return all;
        };
        QQuickItem* lead = shown(window->contentItem(), QStringLiteral("leadText"));
        QVERIFY(lead);
        QVERIFY(textIn(lead).contains(QStringLiteral("Voy a dibujar un zorro.")));
        QQuickItem* answer = shown(window->contentItem(), QStringLiteral("answerText"));
        QVERIFY(answer);
        QVERIFY(textIn(answer).contains(QStringLiteral("Aquí tienes el zorro")));
        QVERIFY(!textIn(answer).contains(QStringLiteral("Voy a dibujar")));
        // Se mira cuando la lista ya ha colocado las piezas.
        auto ordered = [&] {
            const qreal leadY = lead->mapToScene({0, 0}).y();
            const qreal pictureY = picture->mapToScene({0, 0}).y();
            const qreal answerY = answer->mapToScene({0, 0}).y();
            return leadY < pictureY && pictureY < answerY;
        };
        QTRY_VERIFY2(ordered(), qPrintable(QStringLiteral("%1 %2 %3").arg(lead->mapToScene({0, 0}).y())
                                               .arg(picture->mapToScene({0, 0}).y()).arg(answer->mapToScene({0, 0}).y())));
        QVERIFY(picture->isAncestorOf(shown(window->contentItem(), QStringLiteral("saveImage"))));
        QVERIFY(picture->isAncestorOf(shown(window->contentItem(), QStringLiteral("enlargeImage"))));
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("imageDetails")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("imageDetails"),
                         QStringLiteral("a red fox in the snow, soft morning light")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("imageDetails"),
                         QStringLiteral("Pediste: dibújame un zorro en la nieve")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("imageDetails"), QStringLiteral("1344×768")));
        // Lo que usó queda escrito con la respuesta.
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("toolsUsedText"), QStringLiteral("Imagen creada")));

        // Guardar: una copia donde se elija, con su nota al lado.
        const QVariantMap image = chat.messages()->data(chat.messages()->index(1),
                                                        hexcore::MessageModel::GeneratedRole).toList().value(0).toMap();
        const QString target = QDir::toNativeSeparators(dir.filePath(QStringLiteral("zorro.png")));
        chat.saveImage(image.value("url").toString(), QUrl::fromLocalFile(target));
        QCOMPARE(QImage(target).size(), QSize(1344, 768));
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("downloadNote"), "Guardado en " + target));

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_imagen.png")));
        }
        // Agrandar: el visor, sobre el chat, con la imagen; Escape lo cierra.
        QObject* viewer = window->findChild<QObject*>("imageViewer");
        QVERIFY(viewer);
        QVERIFY(!viewer->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("enlargeImage")), "clicked"));
        QTRY_VERIFY(viewer->property("opened").toBool());
        QCOMPARE(viewer->property("image").toMap().value("url").toString(), image.value("url").toString());
        if (!folder.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_visor_imagen.png")));
        }
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!viewer->property("visible").toBool());

        // Mientras el de texto vuelve y contesta, el logo de Hex pequeño, girando.
        chat.messages()->setActivity(1, QStringLiteral("Escribiendo la respuesta…"), QStringLiteral("image"));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("imageIcon")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("webIcon")));
        if (!folder.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_creando_imagen.png")));
        }
        chat.messages()->setActivity(1, {});
    }

    // Una imagen con fondo transparente se ve sobre cuadros, como en los editores.
    void laImagenTransparenteSobreCuadros() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QString model = dir.filePath(QStringLiteral("alpha-image-prueba.hnf"));
        {
            QFile file(model);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write("x") == 1);
        }
        m_settings.setImageModelPath(model);
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "Aquí tienes el logo.", "--tools", "--calls",
                    "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a fox logo isolated on a transparent "
                    "background\",\"transparent\":true}}]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("un logo de un zorro sin fondo"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(shown(window->contentItem(), QStringLiteral("generatedPicture")), 5000);
        QVERIFY(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::GeneratedRole)
                    .toList().value(0).toMap().value("transparent").toBool());
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_imagen_transparente.png")));
        }
        m_settings.setImageModelPath({});
    }

    // Mientras se crea la imagen, un recuadro de su tamaño con el logo de Hex,
    // lo que se está haciendo y los pasos; la línea de actividad no se repite.
    void elRecuadroMientrasSeCreaLaImagen() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QString flux = dir.filePath(QStringLiteral("flux2-prueba.hnf"));
        {
            QFile model(flux);
            QVERIFY(model.open(QIODevice::WriteOnly) && model.write("x") == 1);
        }
        m_settings.setImageModelPath(flux);
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--tools", "--calls",
                    "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a lento forest at sunset\","
                    "\"aspect\":\"landscape\"}}]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("dibuja un bosque al atardecer"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(window->contentItem(), QStringLiteral("imageInProgress")), 10000);
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("imageInProgressText"),
                             QStringLiteral("Creando la imagen")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("generatedPicture")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("sourcesToggle")));
        QQuickItem* box = shown(window->contentItem(), QStringLiteral("imageInProgress"));
        QVERIFY2(box && box->width() > box->height(), qPrintable(QStringLiteral("%1x%2").arg(box ? box->width() : -1).arg(box ? box->height() : -1)));
        // Mientras pinta, la píldora de la cabecera enseña el modelo de imagen.
        QVERIFY(chat.imageWorking());
        QTRY_VERIFY(textOf(window, "modelInfo").contains(QStringLiteral("flux2")));
        // Va por la mitad, para la captura.
        chat.messages()->setActivity(1, QStringLiteral("Creando la imagen… 2 de 4"), QStringLiteral("image"));
        QVariantMap half{{"pending", true}, {"width", 1344}, {"height", 768}, {"step", 2}, {"steps", 4}};
        chat.messages()->setGenerated(1, {half});
        // El mismo recuadro: el progreso no lo rehace (y el logo no vuelve a empezar).
        QCOMPARE(shown(window->contentItem(), QStringLiteral("imageInProgress")), box);
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(700);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_recuadro_imagen.png")));
        }
        QObject* percent = box->findChild<QObject*>(QStringLiteral("imageProgress"));
        QVERIFY(percent);
        QTRY_COMPARE(percent->property("text").toString(), QStringLiteral("50 %"));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("imageInProgressText"), QStringLiteral("Creando la imagen")));
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QTRY_VERIFY(!shown(window->contentItem(), QStringLiteral("imageInProgress")));
        // Y al acabar, otra vez el de chat.
        QTRY_VERIFY(!chat.imageWorking());
        QTRY_VERIFY(!textOf(window, "modelInfo").contains(QStringLiteral("flux2")));
    }

    // Igual con un archivo ofrecido: lo que dijo antes («te lo preparo ahora:»)
    // encima, la ficha debajo de eso y la respuesta final al final. Antes la
    // ficha quedaba debajo de todo, lejos de donde el modelo la anunciaba.
    void laFichaVaTrasLoDichoAntes() {
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "Lleva tres apartados.", "--tools", "--calls",
                    "[[\"Te lo preparo ahora:\",{\"name\":\"create_document\",\"arguments\":{\"name\":\"Notas\","
                    "\"format\":\"txt\",\"content\":\"# Notas\\n\\nuno\"}}]]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("hazme unas notas"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        std::function<QString(QQuickItem*)> textIn = [&](QQuickItem* item) {
            QString all = item->property("text").toString();
            for (QQuickItem* child : item->childItems())
                all += QLatin1Char(' ') + textIn(child);
            return all;
        };
        QQuickItem* lead = nullptr;
        QQuickItem* card = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((lead = shown(window->contentItem(), QStringLiteral("leadText")))
                                     && (card = shown(window->contentItem(), QStringLiteral("offeredFile"))), 5000);
        QQuickItem* answer = shown(window->contentItem(), QStringLiteral("answerText"));
        QVERIFY(answer);
        QVERIFY(textIn(lead).contains(QStringLiteral("Te lo preparo ahora:")));
        QVERIFY(textIn(answer).contains(QStringLiteral("Lleva tres apartados.")));
        QVERIFY(!textIn(answer).contains(QStringLiteral("Te lo preparo")));
        const auto y = [](QQuickItem* item) { return item->mapToScene({0, 0}).y(); };
        QTRY_VERIFY2(y(lead) < y(card) && y(card) < y(answer),
                     qPrintable(QStringLiteral("%1 %2 %3").arg(y(lead)).arg(y(card)).arg(y(answer))));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(400);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_ficha_tras_lo_dicho.png")));
        }
    }
};

QTEST_MAIN(MainWindowImagesTest)
#include "test_main_window_images.moc"
