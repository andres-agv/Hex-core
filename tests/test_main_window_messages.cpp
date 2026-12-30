// Cómo se pinta la respuesta: fuentes de la web, archivos, Markdown, enlaces y código.
// La ventana de verdad sobre el runtime de mentira; lo común, en window_test_support.
#include "panel_tabs.hpp"
#include "window_test_support.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "canned_web.hpp"
#include "weather_web.hpp"

class MainWindowMessagesTest : public WindowTestBase {
    Q_OBJECT

private slots:
    void init() { resetSettings(); }

    // El botón Web: con él puesto el modelo puede buscar y leer antes de
    // contestar, y las páginas que leyó se ven con la respuesta. Un PDF se
    // puede guardar donde la persona diga.
    void conWebSeVenLasFuentes() {
        hexui::installTranslation(QLocale("es"));
        CannedWeb web;
        web.results = {{"Precios del café", "https://example.org/precios", "resumen"},
                       {"Informe anual", "https://example.net/docs/informe.pdf", "resumen"}};
        web.pages["https://example.org/precios"] = {{"https://example.org/precios", "Precios del café", "El kilo está a 9 €.", false}, {}};
        web.pages["https://example.net/docs/informe.pdf"] = {{"https://example.net/docs/informe.pdf", "informe.pdf", "Subió un 4 %.", true}, {}};
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "El kilo está a **9 €** [1] y subió un 4 % [2].",
                    "--tools", "--calls",
                    "[{\"name\":\"web_search\",\"arguments\":{\"query\":\"precio cafe\"}},"
                    "[{\"name\":\"web_read\",\"arguments\":{\"url\":\"https://example.org/precios\"}},"
                    "{\"name\":\"web_read\",\"arguments\":{\"url\":\"https://example.net/docs/informe.pdf\"}}]]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        chat.setWeb(&web);
        // Con la web no permitida en Ajustes, un mensaje no la toca.
        m_settings.setWebAllowed(false);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("hola"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(web.asked.isEmpty());

        // Permitida (lo de entrada), el modelo la usa cuando quiere, sin botón.
        m_settings.setWebAllowed(true);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("¿cuánto cuesta el café?"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(web.asked.size(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(paintsIn(window->contentItem(), QStringLiteral("sourceLink"),
                                          QStringLiteral("Precios del café")), 5000);
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("sourceLink"), QStringLiteral("example.net")));
        // Recogidas en un contador encima de la respuesta; pulsarlo las despliega.
        QQuickItem* toggle = paintedWith(window->contentItem(), QStringLiteral("sourcesToggle"),
                                         QStringLiteral("Páginas visitadas: 2"));
        QVERIFY(toggle && toggle->isVisible());
        // La respuesta de ese mismo mensaje: cuelga del mismo cuerpo que el contador.
        QQuickItem* answer = paintedWith(toggle->parentItem()->parentItem(), QStringLiteral("modelMessage"), QStringLiteral("subió"));
        QQuickItem* link = paintedWith(window->contentItem(), QStringLiteral("sourceLink"), QStringLiteral("example.net"));
        QVERIFY(answer && link);
        // La respuesta va en trozos que se colocan un instante después.
        QTRY_VERIFY(toggle->mapToScene({0, 0}).y() < answer->mapToScene({0, 0}).y());
        QVERIFY(!link->isVisible());
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QVERIFY(link->isVisible());
        QVERIFY(link->mapToScene({0, 0}).y() < answer->mapToScene({0, 0}).y());

        // Guardar el PDF: va a donde se elija, y se dice cómo acabó.
        QVERIFY(chat.metaObject()->indexOfMethod("saveSource(QString,QUrl)") >= 0);
        const QString report = absolute("tmp/informe.pdf");
        chat.saveSource(QStringLiteral("https://example.net/docs/informe.pdf"), QUrl::fromLocalFile(report));
        QCOMPARE(web.downloads, QStringList{"https://example.net/docs/informe.pdf -> " + report});
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("downloadNote"), "Guardado en " + report));
        web.downloadError = QStringLiteral("no está");
        chat.saveSource(QStringLiteral("https://example.net/docs/informe.pdf"), QUrl::fromLocalFile(report));
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("downloadNote"), QStringLiteral("No se pudo descargar: no está")));

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_web.png")));
        }
    }

    // Compactada la conversación, una raya lo dice tras el mensaje en el que pasó, y
    // los mensajes de antes siguen ahí.
    void alCompactarSaleElAviso() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "4096", "--chars-per-token", "3", "--reply", "Vale, lo tengo."});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        for (int i = 0; i < 12 && chat.compactions() == 0; ++i) {
            chat.send(QStringLiteral("Nota %1: ").arg(i + 1) + QStringLiteral("queda por revisar el tejado. ").repeated(40));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            QTest::qWait(60);
        }
        QCOMPARE(chat.compactions(), 1);
        const int rows = chat.messages()->rowCount();
        chat.send(QStringLiteral("¿Seguimos?"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.messages()->rowCount(), rows + 2);
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("trimmed"),
                             QStringLiteral("solo conoce por su resumen, para caber en su contexto: %1").arg(chat.trimmedMessages())));
        int shown = 0;
        const auto count = [&](auto&& self, QQuickItem* item) -> void {
            shown += item->objectName() == QLatin1String("compacted") && item->isVisible();
            for (QQuickItem* child : item->childItems())
                self(self, child);
        };
        count(count, window->contentItem());
        QCOMPARE(shown, 1);
        if (const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT"); !folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(500);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_compactada.png")));
        }
    }

    // Un documento que crea el modelo sale como un archivo, con «Ver» y
    // «Guardar…»: se ve sin guardarlo y se guarda donde se elija.
    void elModeloCreaUnDocumento() {
        hexui::installTranslation(QLocale("es"));
        UrlCatcher catcher;
        QDesktopServices::setUrlHandler(QStringLiteral("file"), &catcher, "open");
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "Listo: una carta con saludo y despedida.",
                    "--tools", "--calls",
                    "[{\"name\":\"create_document\",\"arguments\":{\"name\":\"Carta al casero\",\"format\":\"docx\","
                    "\"content\":\"# Carta\n\nEstimado señor:\n\n**Un saludo.**\n\"}}]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("hazme una carta en word"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(paintsIn(window->contentItem(), QStringLiteral("fileName"),
                                          QStringLiteral("Carta al casero.docx")), 5000);
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("fileDetails"), QStringLiteral("Escrito por el modelo")));
        // Mientras trabaja con un documento, la hoja y no el globo.
        auto* model = chat.messages();
        model->setActivity(1, QStringLiteral("Escribiendo el documento…"), QStringLiteral("document"));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("documentIcon")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("webIcon")));
        const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!shots.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_escribiendo_documento.png")));
        }
        model->setActivity(1, QStringLiteral("Leyendo snake.py, README.md… 40 %"), QStringLiteral("document"));
        if (!shots.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_leyendo.png")));
        }
        model->setActivity(1, QStringLiteral("Buscando en la web: algo"));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("webIcon")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("documentIcon")));
        model->setActivity(1, {});
        QQuickItem* view = paintedWith(window->contentItem(), QStringLiteral("viewDocument"), QStringLiteral("Ver"));
        QVERIFY(view && view->isVisible());
        QQuickItem* save = paintedWith(window->contentItem(), QStringLiteral("saveFile"), QStringLiteral("Guardar…"));
        QVERIFY(save && save->isVisible());

        // Ver: se escribe aparte y se abre con lo que tenga el equipo.
        QVERIFY(QMetaObject::invokeMethod(view, "clicked"));
        QCOMPARE(catcher.urls.size(), 1);
        const QString preview = catcher.urls.first().toLocalFile();
        QVERIFY2(preview.endsWith(QStringLiteral("/Carta al casero.docx")), qPrintable(preview));
        QVERIFY(QFileInfo(preview).size() > 0);

        // Guardar: como una descarga, con su nota debajo y el botón de abrir.
        const QVariantList files = chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::FilesRole).toList();
        QCOMPARE(files.size(), 1);
        QTemporaryDir dir;
        const QString target = QDir::toNativeSeparators(dir.filePath("Carta al casero.docx"));
        chat.saveDocument(files.first().toMap(), QUrl::fromLocalFile(target));
        QVERIFY(QFileInfo(target).size() > 0);
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("downloadNote"), "Guardado en " + target));
        QQuickItem* open = paintedWith(window->contentItem(), QStringLiteral("openFile"), QStringLiteral("Abrir"));
        QTRY_VERIFY(open && open->isVisible());

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_documento.png")));
        }
        QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
    }

    // Un archivo que el modelo ofrece sale debajo de su respuesta: tipo, nombre,
    // tamaño y sitio, y el botón para descargarlo.
    // El tiempo: la tarjeta, con sus palabras en el idioma de la ventana y
    // encima de lo que contesta el modelo.
    void elTiempoSaleEnSuTarjeta() {
        hexui::installTranslation(QLocale("es"));
        WeatherWeb web;
        ChatSession chat;
        chat.setWeb(&web);
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "Mañana lloverá.", "--tools", "--calls",
                    "[{\"name\":\"weather\",\"arguments\":{\"place\":\"Toledo, ES\",\"day\":\"tomorrow\"}}]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("¿qué tiempo hará mañana en Toledo?"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(paintsIn(window->contentItem(), QStringLiteral("weatherPlace"),
                                          QStringLiteral("Toledo · Castilla-La Mancha, España")), 5000);
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("weatherSky"), QStringLiteral("Lluvia")));
        // De otro día no hay «ahora»: el número grande es la máxima.
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("weatherTemp"), QStringLiteral("13°")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("toolsUsedText"), QStringLiteral("El tiempo")));
        QQuickItem* card = painted(window->contentItem(), QStringLiteral("weatherCard"));
        QQuickItem* answer = paintedWith(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("Mañana lloverá"));
        QVERIFY(card && card->isVisible() && answer);
        QVERIFY(card->mapToScene({0, 0}).y() < answer->mapToScene({0, 0}).y());
    }

    // En el agente, cada comando va debajo de lo que el modelo dijo antes de
    // ejecutarlo y lo que dice después, debajo. El plan solo mientras trabaja.
    void cadaComandoVaConSuTexto() {
        ChatSession chat;
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({QStringLiteral("run_command")});
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
#ifdef Q_OS_WIN
        const QString command = QStringLiteral("Write-Output 'uno'");
#else
        const QString command = QStringLiteral("echo uno");
#endif
        const QJsonObject run{{"name", "run_command"}, {"arguments", QJsonObject{{"command", command}, {"why", "Prueba."}}}};
        const QJsonObject plan{
            {"name", "update_plan"},
            {"arguments", QJsonObject{{"steps", QJsonArray{QJsonObject{
                              {"step", "Mirar la versión"}, {"status", "done"}, {"result", "salió uno"}}}}}}};
        // El segundo comando, sin nada dicho antes: se ve su motivo.
        const QJsonObject other{{"name", "run_command"},
                                {"arguments", QJsonObject{{"command", command + QStringLiteral("; echo dos")},
                                                          {"why", "Compruebo otra cosa."}}}};
        const QJsonArray script{QJsonArray{QStringLiteral("Miro la versión."), run}, other, plan};
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "Ya está.", "--tools", "--calls",
                    QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact))});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("mira la versión"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        for (int i = 0; i < 2; ++i) {
            QTRY_VERIFY_WITH_TIMEOUT(!chat.permission().isEmpty() || chat.state() == ChatSession::State::Ready, 15000);
            if (!chat.permission().isEmpty())
                chat.answerPermission(true);
        }
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 60000);
        QTRY_VERIFY_WITH_TIMEOUT(
            paintedWith(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("Compruebo otra cosa")), 5000);
        QQuickItem* said = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT(
            (said = paintedWith(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("Miro la versión"))),
            5000);
        QQuickItem* line = painted(window->contentItem(), QStringLiteral("commandLine"));
        QQuickItem* answer = paintedWith(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("Ya está"));
        QVERIFY(line && answer);
        const auto y = [](QQuickItem* item) { return item->mapToScene({0, 0}).y(); };
        QVERIFY(y(said) < y(line));
        QVERIFY(y(line) < y(answer));
        // Acabado el turno, el plan ya no se enseña.
        QVERIFY(!painted(window->contentItem(), QStringLiteral("planCard")));
    }

    void conWebSeOfreceUnArchivo() {
        hexui::installTranslation(QLocale("es"));
        CannedWeb web;
        hexcore::WebPage page{"https://archivo.org/details/manual", "Manual del Apple I", "El manual de 1976.", false, {}};
        page.files = {{"Apple I manual.pdf", "https://archivo.org/download/manual/Apple%20I%20manual.pdf"}};
        web.pages["https://archivo.org/details/manual"] = {page, {}};
        web.files["https://archivo.org/download/manual/Apple%20I%20manual.pdf"] =
            {{"https://archivo.org/download/manual/Apple%20I%20manual.pdf", "Apple I manual.pdf", 2516582,
              "application/pdf"}, {}};
        ChatSession chat;
        chat.setWeb(&web);
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--reply", "Aquí tienes el manual.", "--tools", "--calls",
                    "[{\"name\":\"web_read\",\"arguments\":{\"url\":\"https://archivo.org/details/manual\"}},"
                    "{\"name\":\"web_download\",\"arguments\":{\"url\":\"https://archivo.org/download/manual/Apple%20I%20manual.pdf\"}}]"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("consígueme el manual del Apple I"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(paintsIn(window->contentItem(), QStringLiteral("fileName"),
                                          QStringLiteral("Apple I manual.pdf")), 5000);
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("fileDetails"), QStringLiteral("2,4 MB  ·  archivo.org")));
        QQuickItem* save = paintedWith(window->contentItem(), QStringLiteral("saveFile"), QStringLiteral("Descargar…"));
        QVERIFY(save && save->isVisible());
        // Debajo de la respuesta.
        QQuickItem* answer = paintedWith(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("Aquí tienes"));
        QVERIFY(answer);
        QVERIFY(save->mapToScene({0, 0}).y() > answer->mapToScene({0, 0}).y());
        // Nada se ha bajado todavía, y no hay nada que abrir.
        QVERIFY(web.downloads.isEmpty());
        QQuickItem* open = paintedWith(window->contentItem(), QStringLiteral("openFile"), QStringLiteral("Abrir"));
        QVERIFY(open && !open->isVisible());
        // Descargado, se puede abrir desde la misma ficha.
        const QString manual = absolute("tmp/Apple I manual.pdf");
        chat.saveSource(QStringLiteral("https://archivo.org/download/manual/Apple%20I%20manual.pdf"),
                        QUrl::fromLocalFile(manual));
        QCOMPARE(web.downloads.size(), 1);
        QTRY_VERIFY(open->isVisible());
        // Cómo acabó, debajo de la ficha y no en la caja de escritura.
        QQuickItem* note = paintedWith(window->contentItem(), QStringLiteral("downloadNote"), "Guardado en " + manual);
        QVERIFY(note && note->isVisible());
        QTRY_VERIFY(note->mapToScene({0, 0}).y() > save->mapToScene({0, 0}).y() + save->height());
        QVERIFY(note->mapToScene({0, 0}).y() < window->findChild<QQuickItem*>("input")->mapToScene({0, 0}).y());
        QCOMPARE(open->property("hint").toString(), manual);
        QVERIFY(!open->property("runnable").toBool());
        // La dirección de un fichero, con ruta de Windows o de Linux.
        QVariant address;
        QVERIFY(QMetaObject::invokeMethod(window, "localFile", Q_RETURN_ARG(QVariant, address),
                                          Q_ARG(QVariant, QStringLiteral("C:\\tmp\\a b#1.pdf"))));
        QCOMPARE(address.toString(), QStringLiteral("file:///C:/tmp/a%20b%231.pdf"));
#ifdef Q_OS_WIN
        QCOMPARE(QUrl(address.toString()).toLocalFile(), QStringLiteral("C:/tmp/a b#1.pdf"));
#endif
        QVERIFY(QMetaObject::invokeMethod(window, "localFile", Q_RETURN_ARG(QVariant, address),
                                          Q_ARG(QVariant, QStringLiteral("/tmp/a b#1.pdf"))));
        QCOMPARE(address.toString(), QStringLiteral("file:///tmp/a%20b%231.pdf"));
#ifndef Q_OS_WIN
        QCOMPARE(QUrl(address.toString()).toLocalFile(), QStringLiteral("/tmp/a b#1.pdf"));
#endif

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_archivo.png")));
        }

        // Un fichero de este equipo que el modelo enseñó (`show_file`): se ve,
        // y no se ofrece bajarlo, que ya está aquí.
        chat.messages()->setFiles(chat.messages()->rowCount() - 1,
                                  {QVariantMap{{"name", "plano.pdf"}, {"url", QUrl::fromLocalFile(manual).toString()},
                                               {"local", true}, {"path", manual}, {"size", 2048.0}}});
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("fileName"), QStringLiteral("plano.pdf")));
        QQuickItem* look = paintedWith(window->contentItem(), QStringLiteral("viewDocument"), QStringLiteral("Ver"));
        QVERIFY(look && look->isVisible());
        QQuickItem* noSave = nullptr;
        for (QQuickItem* item : window->contentItem()->findChildren<QQuickItem*>(QStringLiteral("saveFile")))
            if (item->isVisible())
                noSave = item;
        QVERIFY(!noSave);
    }

    // La respuesta se pinta como Markdown, pero una imagen enlazada en ella no
    // hace que la ventana salga a la red.
    void elTextoDelModeloNoSaleALaRed() {
        hexui::installTranslation(QLocale("es"));
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("**hola** ![x](http://127.0.0.1:%1/a.png)\n\nUn párrafo largo para ver cómo "
                                 "parte la línea cuando no cabe en la columna de lectura y hay que seguir abajo, "
                                 "con *cursiva* y `código` y un <b>ángulo</b> que no es formato.\n\n"
                                 "**Tres cosas:**\n\n1. **Primera** cosa\n2. Segunda cosa\n3. Tercera\n\n"
                                 "Y sueltas:\n\n* **Una** con asterisco\n* Otra\n  - Dentro de otra\n\n"
                                 "```\nint x = 1;\nreturn x;\n```\n\nFin.")
                      .arg(server.serverPort()));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(painted(window->contentItem(), QStringLiteral("modelMessage")), 5000);
        QVERIFY(!server.waitForNewConnection(700));
        // Lo que va entre ángulos se ve, no se interpreta.
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("&lt;b&gt;")));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("messages"), "positionViewAtEnd"));
            QTest::qWait(200);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_markdown.png")));
        }
    }

    // Un enlace de la respuesta se abre en el navegador; uno a un fichero del
    // equipo, no.
    void losEnlacesSeAbren() {
        hexui::installTranslation(QLocale("es"));
        UrlCatcher catcher;
        QDesktopServices::setUrlHandler(QStringLiteral("http"), &catcher, "open");
        QDesktopServices::setUrlHandler(QStringLiteral("file"), &catcher, "open");
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("El [manual](http://nas.local/applei_manual)."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QQuickItem* answer = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((answer = paintedWith(window->contentItem(), QStringLiteral("modelMessage"),
                                                       QStringLiteral("applei_manual"))), 5000);
        QVERIFY(QMetaObject::invokeMethod(answer, "linkActivated",
                                          Q_ARG(QString, QStringLiteral("http://nas.local/applei_manual"))));
        QVERIFY(QMetaObject::invokeMethod(answer, "linkActivated", Q_ARG(QString, QStringLiteral("file:///C:/Windows"))));
        QDesktopServices::unsetUrlHandler(QStringLiteral("http"));
        QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
        // Lo de su red, pulsado por la persona, va al panel; un fichero, a ningún sitio.
        QVERIFY(catcher.urls.isEmpty());
        auto* tabs = window->findChild<hexui::PanelTabs*>("openTabs");
        QVERIFY(tabs);
        QCOMPARE(tabs->count(), 1);
        QVERIFY(tabs->askedByPerson(QStringLiteral("http://nas.local/applei_manual")));
    }

    // El código va en su recuadro, con el lenguaje, sus colores y para copiarlo;
    // el texto de alrededor, aparte.
    void elCodigoVaEnSuRecuadro() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("Un ejemplo:\n\n```python\n# Saluda\ndef saluda(nombre):\n    return f\"Hola, {nombre}\" * 2\n"
                                 "```\n\nY en C:\n\n```c\n#include <stdio.h>\nint main(void) {\n    printf(\"%d\\n\", 42);\n"
                                 "    return 0;\n}\n```\n\nEso es todo."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(painted(window->contentItem(), QStringLiteral("codeBlock")), 5000);
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("Un ejemplo:")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("Eso es todo.")));
        QVERIFY(!paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("saluda")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("codeLanguage"), QStringLiteral("python")));
        QQuickItem* code = paintedWith(window->contentItem(), QStringLiteral("codeText"), QStringLiteral("saluda"));
        QVERIFY(code);
        QVERIFY(code->property("text").toString().contains(QStringLiteral("color:#c3a6e0;\">def</span>")));

        QQuickItem* block = code->parentItem()->parentItem();
        QQuickItem* copy = painted(block, QStringLiteral("copyCode"));
        QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "clicked"));
        QCOMPARE(QGuiApplication::clipboard()->text(),
                 QStringLiteral("# Saluda\ndef saluda(nombre):\n    return f\"Hola, {nombre}\" * 2"));
        QVERIFY(paintsIn(block, QStringLiteral("codeNote"), QStringLiteral("Copiado")));

        // Bajo la respuesta, Copiar la lleva entera, en Markdown.
        // La lista aparece con la animación que baja la caja desde el inicio.
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("copyAnswer")));
        QQuickItem* copyAll = shown(window->contentItem(), QStringLiteral("copyAnswer"));
        QVERIFY(QMetaObject::invokeMethod(copyAll, "clicked"));
        QVERIFY(QGuiApplication::clipboard()->text().contains(QStringLiteral("```python\n# Saluda")));
        QVERIFY(QGuiApplication::clipboard()->text().contains(QStringLiteral("Eso es todo.")));
        QCOMPARE(copyAll->property("text").toString(), QStringLiteral("Copiado"));

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("messages"), "positionViewAtEnd"));
            QTest::qWait(200);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_codigo.png")));
        }
    }

    // El índice en una conversación guardada de mensajes cortos, con un clic
    // de verdad: la raya del tercer mensaje lleva a él.
    void elIndiceSaltaEnUnaConversacionGuardada() {
        hexui::installTranslation(QLocale("es"));
        hexcore::ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->resize(1100, 600);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QObject* input = window->findChild<QObject*>("input");
        QObject* send = window->findChild<QObject*>("send");
        for (int i = 0; i < 12; ++i) {
            input->setProperty("text", QStringLiteral("mensaje corto %1").arg(i));
            QVERIFY(QMetaObject::invokeMethod(send, "clicked"));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        }
        // Otra conversación y vuelta a esta: se abre desde el almacén.
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("newConversation"), "clicked"));
        QQuickItem* row = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT(row = painted(window->contentItem(), "conversationRow", QStringLiteral("mensaje corto 0")), 5000);
        QVERIFY(QMetaObject::invokeMethod(row, "clicked"));
        auto* list = qobject_cast<QQuickItem*>(window->findChild<QObject*>("messages"));
        auto* index = qobject_cast<QQuickItem*>(window->findChild<QObject*>("chatIndex"));
        QVERIFY(list && index);
        QTRY_COMPARE(index->property("marks").toInt(), 12);
        QTRY_VERIFY(index->isVisible() && index->opacity() == 1);
        QTest::qWait(500);
        const qreal before = list->property("contentY").toReal();
        QList<QQuickItem*> marks;
        for (QQuickItem* mark : index->childItems())
            for (QQuickItem* inside : mark->childItems())
                if (inside->objectName() == QStringLiteral("chatIndexMark") && mark->isVisible())
                    marks.append(inside);
        QCOMPARE(marks.size(), 12);
        std::sort(marks.begin(), marks.end(), [](QQuickItem* a, QQuickItem* b) {
            return a->parentItem()->y() < b->parentItem()->y();
        });
        const QPointF at = marks.at(2)->mapToScene({marks.at(2)->width() / 2, marks.at(2)->height() / 2});
        // Como una persona: encima, sale el principio del mensaje, y entonces el clic.
        QTest::mouseMove(window, at.toPoint());
        QTest::qWait(400);
        QTest::mouseClick(window, Qt::LeftButton, {}, at.toPoint());
        QTRY_VERIFY2(list->property("contentY").toReal() < before - 100,
                     qPrintable(QStringLiteral("%1 -> %2").arg(before).arg(list->property("contentY").toReal())));
        QTRY_VERIFY2(index->property("current").toInt() >= 4 && index->property("current").toInt() <= 5,
                     qPrintable(index->property("current").toString()));
        // Y se queda: nada la devuelve al final.
        QTest::qWait(600);
        QVERIFY(index->property("current").toInt() <= 5);
    }
};

QTEST_MAIN(MainWindowMessagesTest)
#include "test_main_window_messages.moc"
