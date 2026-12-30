// La caja de escribir: adjuntar imágenes y documentos, su tamaño y el pensamiento.
// La ventana de verdad sobre el runtime de mentira; lo común, en window_test_support.
#include "window_test_support.hpp"
#include "pdf_fixture.hpp"
#include "canned_web.hpp"

class MainWindowComposerTest : public WindowTestBase {
    Q_OBJECT

private slots:
    void init() { resetSettings(); }

    // Adjuntar imágenes, enviarlas y verlas en la conversación.
    void unMensajeConImagen() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        QImage picture(160, 100, QImage::Format_RGB888);
        picture.fill(QColor(200, 60, 40));
        const QString path = dir.filePath("foto de prueba.png");
        QVERIFY(picture.save(path));
        picture.fill(QColor(40, 60, 200));
        const QString other = dir.filePath("otra.png");
        QVERIFY(picture.save(other));
        const QStringList both{QUrl::fromLocalFile(path).toString(), QUrl::fromLocalFile(other).toString()};

        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {"--bos", "<bos>"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        QObject* sendButton = window->findChild<QObject*>("send");
        QObject* attach = window->findChild<QObject*>("attach");
        QVERIFY(sendButton && attach);
        // Adjuntar es el +.
        QVERIFY(attach->property("visible").toBool());
        QCOMPARE(attach->property("hint").toString(), QStringLiteral("Adjuntar imágenes, PDF, Word, Excel o texto"));
        QVERIFY(!sendButton->property("enabled").toBool());

        // Elegir ficheros deja las imágenes listas, y con ellas solas ya se puede enviar.
        QVERIFY(QMetaObject::invokeMethod(window, "attach", Q_ARG(QVariant, both)));
        QCOMPARE(window->property("attachedImages").toStringList(), both);
        QVERIFY(paints(window->contentItem(), QStringLiteral("foto de prueba.png")));
        QVERIFY(paints(window->contentItem(), QStringLiteral("otra.png")));
        QVERIFY(sendButton->property("enabled").toBool());
        // Elegir otra vez la misma no la repite.
        QVERIFY(QMetaObject::invokeMethod(window, "attach", Q_ARG(QVariant, QStringList{both.first()})));
        QCOMPARE(window->property("attachedImages").toStringList(), both);
        // Quitar una deja la otra; quitar las dos, nada que enviar.
        QQuickItem* remove = painted(window->contentItem(), "removeAttachment");
        QVERIFY(remove);
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QCOMPARE(window->property("attachedImages").toStringList(), QStringList{both.last()});
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), "removeAttachment"), "clicked"));
        QVERIFY(!sendButton->property("enabled").toBool());

        QVERIFY(QMetaObject::invokeMethod(window, "attach", Q_ARG(QVariant, both)));
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("¿qué ves?"));
        QVERIFY(QMetaObject::invokeMethod(sendButton, "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(window->property("attachedImages").toStringList().isEmpty());
        QCOMPARE(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole).toString(),
                 QStringLiteral("pre{160x100 #c83c28, 160x100 #283cc8}: <bos><user>(img)(img)¿qué ves?\nñ"));
        // Las imágenes están pintadas en el mensaje.
        QQuickItem* shown = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((shown = painted(window->contentItem(), "messageImage")) &&
                                 shown->property("status").toInt() == 1 /* Image.Ready */, 5000);
        QTRY_VERIFY(shown->isVisible());  // la lista aparece con la animación del inicio
        QVERIFY(shown->width() > 0 && shown->height() > 0);

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_imagen.png")));
        }
    }

    void sinVisionNoSeOfreceAdjuntar() {
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {"--no-vision"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        // Documentos sí se pueden adjuntar; una imagen se ignora.
        QVERIFY(window->findChild<QObject*>("attach")->property("visible").toBool());
        QCOMPARE(window->findChild<QObject*>("attach")->property("hint").toString(), QStringLiteral("Adjuntar PDF, Word, Excel o texto"));
        QVERIFY(QMetaObject::invokeMethod(window, "attach",
                                          Q_ARG(QVariant, QStringList{QStringLiteral("file:///C:/x/foto.PNG")})));
        QVERIFY(window->property("attachedImages").toStringList().isEmpty());
        QVERIFY(window->property("attachedDocuments").toStringList().isEmpty());
    }

    // Un texto largo pegado de golpe no va como mensaje: se adjunta como un
    // documento, y se avisa si no va a caber entero.
    void unTextoLargoPegadoVaComoAdjunto() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "2048", "--chars-per-token", "4"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.pasteLimit(), 500);
        QCOMPARE(chat.documentRoom(), 3072);
        QObject* input = window->findChild<QObject*>("input");
        QVERIFY(input);
        const auto names = [&] {
            QStringList found;
            for (const QString& url : window->property("attachedDocuments").toStringList())
                found.append(QUrl(url).fileName());
            return found;
        };

        // Lo corto se queda en la caja, se escriba o se pegue.
        input->setProperty("text", QStringLiteral("mira esto: "));
        input->setProperty("text", QStringLiteral("mira esto: ") + QStringLiteral("abc ").repeated(100));
        QVERIFY(names().isEmpty());
        input->setProperty("text", QStringLiteral("mira esto: "));

        // Lo largo, pegado de verdad (portapapeles y Ctrl+V), sale de la caja,
        // que se queda con lo que tenía, y va de adjunto.
        QVERIFY(QTest::qWaitForWindowExposed(window));
        qobject_cast<QQuickItem*>(input)->forceActiveFocus();
        input->setProperty("cursorPosition", 11);
        QGuiApplication::clipboard()->setText(QStringLiteral("linea del primero\n").repeated(140));   // 2520 caracteres
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(input->property("text").toString(), QStringLiteral("mira esto: "));
        QCOMPARE(names(), QStringList{QStringLiteral("Texto pegado.txt")});
        QVERIFY(paints(window->contentItem(), QStringLiteral("Texto pegado.txt")));
        // Cabe entero: no se avisa de nada.
        QVERIFY(!chat.readInParts(window->property("attachedDocuments").toStringList().first()));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("documentPartial")));

        // Otro, más largo que medio contexto: con su número, y con el aviso.
        input->setProperty("text", QStringLiteral("mira esto: ") + QStringLiteral("linea del segundo\n").repeated(400));
        QCOMPARE(input->property("text").toString(), QStringLiteral("mira esto: "));
        QCOMPARE(names(), (QStringList{QStringLiteral("Texto pegado.txt"), QStringLiteral("Texto pegado 2.txt")}));
        QQuickItem* partial = shown(window->contentItem(), QStringLiteral("documentPartial"));
        QVERIFY(partial);
        QCOMPARE(partial->property("text").toString(), QStringLiteral("se leerá por partes"));
        const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!shots.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_texto_pegado.png")));
        }
        // Se quita el que no cabe y se envía: el texto le llega al modelo como documento.
        QVERIFY(QMetaObject::invokeMethod(window, "detachDocument", Q_ARG(QVariant, 1)));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(chat.error().isEmpty());
        const QString answer = chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole).toString();
        QVERIFY2(answer.contains(QStringLiteral("<document name=\"Texto pegado.txt\">\nlinea del primero\nlinea del primero"))
                     && answer.contains(QStringLiteral("mira esto:")), qPrintable(answer.left(300)));
    }

    // Adjuntar documentos: se ven con su nombre en la caja y en el mensaje, y su
    // texto le llega al modelo.
    void unMensajeConDocumentos() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const auto write = [&](const QString& name, const QByteArray& bytes) {
            QFile file(dir.filePath(name));
            return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size()
                       ? QUrl::fromLocalFile(file.fileName()).toString() : QString();
        };
        const QString pdf = write("informe anual.pdf", pdfWithPages({"Ventas: 42"}));
        const QString notes = write("notas.md", "# Apuntes");
        QImage picture(40, 30, QImage::Format_RGB888);
        picture.fill(QColor(200, 60, 40));
        QVERIFY(picture.save(dir.filePath("foto.png")));
        const QString photo = QUrl::fromLocalFile(dir.filePath("foto.png")).toString();

        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {"--bos", "<bos>"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QObject* sendButton = window->findChild<QObject*>("send");
        QVERIFY(!sendButton->property("enabled").toBool());

        // Cada fichero va a su sitio: la imagen con las imágenes, lo demás como documento.
        QVERIFY(QMetaObject::invokeMethod(window, "attach", Q_ARG(QVariant, (QStringList{pdf, photo, notes, pdf}))));
        QCOMPARE(window->property("attachedImages").toStringList(), QStringList{photo});
        QCOMPARE(window->property("attachedDocuments").toStringList(), (QStringList{pdf, notes}));
        QVERIFY(paints(window->contentItem(), QStringLiteral("informe anual.pdf")));
        QVERIFY(paints(window->contentItem(), QStringLiteral("PDF")));
        QVERIFY(paints(window->contentItem(), QStringLiteral("notas.md")));
        QVERIFY(sendButton->property("enabled").toBool());
        // Quitar uno deja el otro.
        QQuickItem* remove = painted(window->contentItem(), "removeDocument");
        QVERIFY(remove);
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QCOMPARE(window->property("attachedDocuments").toStringList(), QStringList{notes});
        QVERIFY(QMetaObject::invokeMethod(window, "detach", Q_ARG(QVariant, 0)));
        QVERIFY(QMetaObject::invokeMethod(window, "attach", Q_ARG(QVariant, QStringList{pdf})));

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("¿cuánto se vendió?"));
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_documentos_caja.png")));
        }
        QVERIFY(QMetaObject::invokeMethod(sendButton, "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(window->property("attachedDocuments").toStringList().isEmpty());
        QCOMPARE(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole).toString(),
                 QStringLiteral("pre: <bos><user><document name=\"notas.md\">\n# Apuntes\n</document>\n\n"
                                "<document name=\"informe anual.pdf\">\nVentas: 42\n</document>\n\n"
                                "¿cuánto se vendió?\nñ"));
        // En el mensaje se ven los nombres, no el texto de los documentos.
        QQuickItem* shown = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((shown = painted(window->contentItem(), "messageDocument")), 5000);
        QVERIFY(paints(window->contentItem(), QStringLiteral("informe anual.pdf")));
        QVERIFY(paints(window->contentItem(), QStringLiteral("¿cuánto se vendió?")));
        if (!folder.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_documentos.png")));
        }
    }

    // La caja lleva lo escrito arriba y, debajo, el clip a la izquierda y el
    // pensamiento y Enviar a la derecha; crece con el texto. El pensamiento se
    // elige en su tarjeta.
    void laCajaCreceCuandoHaceFalta() {
        hexui::installTranslation(QLocale("es"));
        CannedWeb web;
        ChatSession chat;
        chat.setWeb(&web);
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(),
                   {"--bos", "<bos>", "--think", "--tools", "--ctx", "30000"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QObject* input = window->findChild<QObject*>("input");
        auto* plus = window->findChild<QQuickItem*>("attach");
        auto* send = window->findChild<QQuickItem*>("send");
        auto* inputItem = qobject_cast<QQuickItem*>(input);
        QVERIFY(input && plus && send);
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        auto shot = [&](const char* name) {
            if (folder.isEmpty())
                return;
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(250);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(QString::fromLatin1(name))));
        };

        // Vacía, del alto justo: el texto de ayuda no la hace crecer.
        auto* box = inputItem->parentItem();
        while (box && box->objectName() != QLatin1String("composerBox"))
            box = box->parentItem();
        QVERIFY(box);
        const qreal empty = box->height();
        QVERIFY(empty < 120);
        input->setProperty("text", QStringLiteral("hola"));
        // El texto arriba; el clip y Enviar debajo, a la misma altura.
        QTRY_VERIFY(send->mapToScene({0, 0}).y() > inputItem->mapToScene({0, 0}).y() + 20);
        QVERIFY(qAbs(plus->mapToScene({0, plus->height() / 2}).y()
                     - send->mapToScene({0, send->height() / 2}).y()) < 2);
        QVERIFY(plus->mapToScene({0, 0}).x() < send->mapToScene({0, 0}).x());
        QCOMPARE(box->height(), empty);
        shot("hex-core_caja_una_fila.png");

        input->setProperty("text", QStringLiteral("dos\nlíneas"));
        QTRY_VERIFY(box->height() > empty);
        shot("hex-core_caja_doble.png");
        input->setProperty("text", QString());
        QTRY_COMPARE(box->height(), empty);

        // El pensamiento, en su tarjeta: cada nivel con lo que supone.
        QObject* thinkingMenu = window->findChild<QObject*>("thinkingMenu");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("thinking"), "clicked"));
        QTRY_VERIFY(thinkingMenu->property("opened").toBool());
        QQuickItem* moderate = paintedWith(window->contentItem(), QStringLiteral("thinkingChoice"), QStringLiteral("Moderado"));
        if (!moderate)
            moderate = paintedWith(qobject_cast<QQuickItem*>(thinkingMenu->property("contentItem").value<QObject*>()),
                                   QStringLiteral("thinkingChoice"), QStringLiteral("Moderado"));
        QVERIFY(moderate);
        QVERIFY(moderate->property("detail").toString().contains(QStringLiteral("calma")));
        QVERIFY(QMetaObject::invokeMethod(moderate, "clicked"));
        QCOMPARE(m_settings.thinking(), 2);
        QTRY_VERIFY(!thinkingMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("thinking"), "clicked"));
        QTRY_VERIFY(thinkingMenu->property("opened").toBool());
        QTest::qWait(300);
        shot("hex-core_pensamiento.png");
    }

    // Con un modelo que piensa aparece el selector junto a Enviar, y el
    // razonamiento sale plegado encima de la respuesta.
    void elPensamientoSeEligeYSeVeAparte() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QObject* selector = window->findChild<QObject*>("thinking");
        QVERIFY(selector && !selector->property("visible").toBool());
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), {"--bos", "<bos>", "--think", "--ctx", "30000"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(selector->property("visible").toBool());
        // Apagado, el cerebro solo; elegido un nivel, su inicial al lado.
        QCOMPARE(selector->property("text").toString(), QString());
        QCOMPARE(selector->property("hint").toString(), QStringLiteral("Pensar: no"));
        const qreal round = selector->property("width").toReal();
        QCOMPARE(round, selector->property("height").toReal());
        m_settings.setThinking(1);
        QCOMPARE(selector->property("text").toString(), QStringLiteral("Ligero"));
        m_settings.setThinking(3);
        QCOMPARE(selector->property("text").toString(), QStringLiteral("Extremo"));
        m_settings.setThinking(2);
        QCOMPARE(selector->property("text").toString(), QStringLiteral("Moderado"));
        QCOMPARE(selector->property("hint").toString(), QStringLiteral("Pensar: moderado"));
        QVERIFY(selector->property("width").toReal() > round);
        QCOMPARE(chat.thinkingLevel(), 2);

        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(
            paintsIn(window->contentItem(), QStringLiteral("thinkingBlock"), QStringLiteral("cavilo{tope=2048")), 5000);
        QVERIFY(paints(window->contentItem(), QStringLiteral("Razonamiento")));
        // La respuesta no lleva el razonamiento.
        QVERIFY(!paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("cavilo")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("pre:")));

        // Se despliega al pulsarlo.
        QQuickItem* block =
            paintedWith(window->contentItem(), QStringLiteral("thinkingBlock"), QStringLiteral("cavilo"));
        QVERIFY(block && !block->property("open").toBool());
        QQuickItem* toggle = painted(block, QStringLiteral("thinkingToggle"));
        QVERIFY(toggle && QMetaObject::invokeMethod(toggle, "clicked"));
        QVERIFY(block->property("open").toBool());
        QCOMPARE(toggle->property("text").toString(), QStringLiteral("Razonamiento"));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_pensamiento.png")));
        }
    }

    // Con el motor soltado por falta de uso, el mensaje espera a que vuelva a
    // cargarse: mientras tanto se ve Parar (no Enviar), y pararlo lo deja sin
    // enviar. Si no se para, sale solo y Parar sigue hasta que acaba.
    void pararMientrasElMotorDespierta() {
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {"--bos", "<bos>"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QObject* send = window->findChild<QObject*>("send");
        QObject* stop = window->findChild<QObject*>("stop");
        QVERIFY(send && stop);
        QVERIFY(send->property("visible").toBool());
        QVERIFY(!stop->property("visible").toBool());
        chat.setUnloadAfterMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(chat.asleep(), 5000);
        chat.setUnloadAfterMs(0);

        chat.send(QStringLiteral("uno"));
        QCOMPARE(chat.state(), ChatSession::State::Loading);
        QVERIFY(stop->property("visible").toBool());
        QVERIFY(!send->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(stop, "clicked"));
        QVERIFY(!stop->property("visible").toBool());
        QVERIFY(send->property("visible").toBool());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::NoteRole).toString(),
                 QStringLiteral("cancelled"));

        // Sin pararlo: Parar se ve desde que se envía hasta que acaba la respuesta.
        chat.setUnloadAfterMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(chat.asleep(), 5000);
        chat.setUnloadAfterMs(0);
        bool sendShown = false;
        chat.send(QStringLiteral("dos"));
        QVERIFY(stop->property("visible").toBool());
        while (chat.state() != ChatSession::State::Ready || chat.waiting()) {
            sendShown = sendShown || send->property("visible").toBool();
            QTest::qWait(5);
            QVERIFY(chat.state() != ChatSession::State::Failed);
        }
        QVERIFY(!sendShown);
        QVERIFY(send->property("visible").toBool());
        QVERIFY(!stop->property("visible").toBool());
    }

    // Al abrir Hex el modelo no está cargado: la primera letra lo empieza a
    // cargar, se sigue escribiendo mientras carga, y Enter antes de que acabe
    // manda el mensaje en cuanto está listo.
    void elModeloSeCargaAlEmpezarAEscribir() {
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.prepare(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {"--slow-start", "400"});
        QVERIFY(chat.asleep());
        QVERIFY(!chat.runtime().running());
        QObject* input = window->findChild<QObject*>("input");
        QObject* box = window->findChild<QObject*>("composerBox");
        QVERIFY(input && box);

        input->setProperty("text", QStringLiteral("h"));
        QCOMPARE(chat.state(), ChatSession::State::Loading);
        QVERIFY(input->property("enabled").toBool());
        input->setProperty("text", QStringLiteral("hola"));
        QVERIFY(QMetaObject::invokeMethod(box, "submit"));
        QCOMPARE(input->property("text").toString(), QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.messages()->rowCount(), 2, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole)
                                      .toString(), QStringLiteral("eco: hola"), 5000);
        QCOMPARE(input->property("text").toString(), QString());
    }
};

QTEST_MAIN(MainWindowComposerTest)
#include "test_main_window_composer.moc"
