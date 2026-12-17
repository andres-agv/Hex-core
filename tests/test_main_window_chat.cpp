// Conversar en los dos idiomas, la barra lateral y las conversaciones guardadas.
// La ventana de verdad sobre el runtime de mentira; lo común, en window_test_support.
#include "window_test_support.hpp"
#include "hexcore/trash_tool.hpp"

class MainWindowChatTest : public WindowTestBase {
    Q_OBJECT

    void converse(const QString& language, const QString& ready, const QString& send) {
        QCOMPARE(hexui::installTranslation(QLocale(language)), language != QLatin1String("en"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);

        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(textOf(window, "status"), ready, 5000);
        QCOMPARE(textOf(window, "send"), send);
        // Fuera del catálogo, el nombre del fichero; la arquitectura del motor («fake») no se enseña.
        QVERIFY(textOf(window, "modelInfo").startsWith(QStringLiteral("modelo · ")));
        // Listo lo dice el icono. El contexto, en el rosco de la tarjeta del
        // motor: al pasar el ratón, lo usado y el máximo (sin recortes, no los nombra).
        QVERIFY(!window->findChild<QObject*>("status")->property("visible").toBool());
        QVERIFY(window->findChild<QObject*>("modelPill"));
        auto* ring = qobject_cast<QQuickItem*>(window->findChild<QObject*>("contextGauge"));
        QVERIFY(ring && ring->isVisible());
        QVERIFY(qobject_cast<QQuickItem*>(window->findChild<QObject*>("engineCard"))->isAncestorOf(ring));
        const QString tip = ring->property("tip").toString();
        const bool english = language == QLatin1String("en");
        QVERIFY2(tip.startsWith(english ? QStringLiteral("Context: 0 of ") : QStringLiteral("Contexto: 0 de ")),
                 qPrintable(tip));
        QVERIFY(!tip.contains(QLatin1Char('\n')));

        QObject* input = window->findChild<QObject*>("input");
        QObject* sendButton = window->findChild<QObject*>("send");
        QObject* list = window->findChild<QObject*>("messages");
        QVERIFY(input && sendButton && list);
        // Sin mensajes, el inicio (logo, saludo y caja) va centrado en el hueco
        // bajo la cabecera, algo por encima del centro.
        QQuickItem* intro = painted(window->contentItem(), QStringLiteral("homeIntro"));
        QQuickItem* box = painted(window->contentItem(), QStringLiteral("composerBox"));
        QVERIFY(intro && box && intro->isVisible());
        const qreal above = intro->y() - painted(window->contentItem(), QStringLiteral("modelPill"))->height();
        const qreal below = box->parentItem()->height() - box->y() - box->height();
        QVERIFY2(above > 0 && above < below && below < above * 1.5,
                 qPrintable(QStringLiteral("%1 encima, %2 debajo").arg(above).arg(below)));
        const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!shots.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_inicio_" + language + ".png")));
        }
        // Sin texto no se puede enviar.
        QVERIFY(!sendButton->property("enabled").toBool());
        input->setProperty("text", QStringLiteral("¿qué tal?"));
        QVERIFY(sendButton->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(sendButton, "clicked"));
        // Mientras contesta, la cabecera no repite «Respondiendo…»: lo dice el chat.
        QVERIFY(chat.state() != ChatSession::State::Generating || !window->findChild<QQuickItem*>("status")->isVisible());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(list->property("count").toInt(), 2);
        QCOMPARE(input->property("text").toString(), QString());
        QCOMPARE(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole).toString(),
                 QStringLiteral("eco: ¿qué tal?"));

        // La lista crea sus elementos al pintar, no en el momento de añadir la fila.
        // Lo de la persona va en su burbuja; lo del modelo, suelto.
        QTRY_VERIFY_WITH_TIMEOUT(painted(window->contentItem(), QStringLiteral("userBubble")), 5000);
        QVERIFY(paints(window->contentItem(), QStringLiteral("¿qué tal?")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("eco:")));

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_" + language + ".png")));
        }

        // La barra lateral se pliega y se despliega con su botón.
        QQuickItem* sidebar = painted(window->contentItem(), QStringLiteral("sidebar"));
        QObject* reopen = window->findChild<QObject*>("openSidebar");
        QVERIFY(sidebar && reopen && sidebar->isVisible() && !reopen->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("closeSidebar"), "clicked"));
        QVERIFY(!sidebar->isVisible() && reopen->property("visible").toBool());
        // Los ajustes la necesitan: es su menú.
        window->setProperty("showSettings", true);
        QVERIFY(sidebar->isVisible() && !reopen->property("visible").toBool());
        window->setProperty("showSettings", false);
        if (!folder.isEmpty()) {
            QTest::qWait(200);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_plegada.png")));
        }
        // Plegada, conversación nueva sigue a mano, solo con su icono.
        QVERIFY(window->findChild<QQuickItem*>("newConversationFolded")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(reopen, "clicked"));
        QVERIFY(sidebar->isVisible());
        QVERIFY(!window->findChild<QQuickItem*>("newConversationFolded")->isVisible());

        // «Conversación nueva» vacía la lista.
        QObject* fresh = window->findChild<QObject*>("newConversation");
        QVERIFY(fresh && QMetaObject::invokeMethod(fresh, "clicked"));
        QCOMPARE(list->property("count").toInt(), 0);
    }

private slots:
    void init() { resetSettings(); }

    void enIngles() { converse("en", "Ready", "Send"); }

    void enEspanol() { converse("es", "Listo", "Enviar"); }

    // La misma ventana contra el motor y un modelo de verdad. Necesita GPU.
    void conElMotorReal() {
        const QString runtime = qEnvironmentVariable("HEXCORE_RUNTIME");
        const QString model = qEnvironmentVariable("HEXCORE_MODEL");
        if (runtime.isEmpty() || model.isEmpty())
            QSKIP("HEXCORE_RUNTIME y HEXCORE_MODEL sin definir");
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        chat.start(runtime, model);
        QCOMPARE(textOf(window, "status"), QStringLiteral("Cargando el modelo…"));
        QTRY_COMPARE_WITH_TIMEOUT(textOf(window, "status"), QStringLiteral("Listo"), 300000);

        window->findChild<QObject*>("input")->setProperty(
            "text", QStringLiteral("¿Cuál es la capital de Francia? Responde en una frase corta."));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        // Mientras contesta, arriba no se dice nada: lo dice el chat.
        QVERIFY(!window->findChild<QQuickItem*>("status")->isVisible());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        const QString answer =
            chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole).toString();
        qInfo() << "respuesta" << answer << "contexto" << chat.contextUsed() << "tok/s" << chat.tokensPerSecond();
        QVERIFY(answer.contains(QStringLiteral("Par")));
        QVERIFY(chat.contextUsed() > 0);
        // La respuesta está pintada (como Markdown: su texto ya no es el literal).
        QTRY_VERIFY_WITH_TIMEOUT(
            paintsIn(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("Par")), 5000);

        // Segundo turno: solo se entiende con el primero delante, y el motor no
        // debe volver a procesar lo que ya tiene.
        qInfo() << "plantilla del modelo:" << chat.usesModelTemplate() << chat.templateNote();
        window->findChild<QObject*>("input")->setProperty(
            "text", QStringLiteral("¿Y la de Italia? Ahora en una lista con dos datos más, con negritas."));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        const QString second =
            chat.messages()->data(chat.messages()->index(3), hexcore::MessageModel::TextRole).toString();
        qInfo() << "segunda" << second << "reutilizados" << chat.lastPrefillReused()
                << "contexto" << chat.contextUsed();
        QVERIFY(second.contains(QStringLiteral("Roma")));
        if (chat.usesModelTemplate())
            QVERIFY(chat.lastPrefillReused() > 0);

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_real.png")));
        }
    }

    // El título de la barra es el modo: su desplegable pasa del chat al agente,
    // que tiene sus conversaciones y, debajo, las herramientas que carga.
    void elModoAgenteSeEligeEnLaBarra() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        QFile big(dir.filePath("grande.bin"));
        QVERIFY(big.open(QIODevice::WriteOnly) && big.write(QByteArray(2 * 1024 * 1024, 'x')) > 0);
        big.close();
        hexcore::ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        const QString calls = QStringLiteral("[{\"name\":\"folder_sizes\",\"arguments\":{\"path\":\"%1\"}}]").arg(dir.path());
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--tools", "--calls", calls});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QObject* input = window->findChild<QObject*>("input");
        QObject* sendButton = window->findChild<QObject*>("send");
        QObject* saved = window->findChild<QObject*>("conversations");
        const auto say = [&](const QString& text) {
            input->setProperty("text", text);
            QMetaObject::invokeMethod(sendButton, "clicked");
            return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 10000);
        };
        QVERIFY(say(QStringLiteral("una charla")));
        QCOMPARE(saved->property("count").toInt(), 1);
        QCOMPARE(textOf(window, "modeTitle"), QStringLiteral("HexChat"));
        QVERIFY(!window->findChild<QQuickItem*>("agentTools")->isVisible());

        // El desplegable, con el modo en curso marcado.
        QObject* modeMenu = window->findChild<QObject*>("modeMenu");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("modeButton"), "clicked"));
        QTRY_VERIFY(modeMenu->property("opened").toBool());
        auto* menuItem = qobject_cast<QQuickItem*>(modeMenu->property("contentItem").value<QObject*>());
        QVERIFY(painted(menuItem, QStringLiteral("modeChat"))->property("chosen").toBool());
        QQuickItem* agentChoice = painted(menuItem, QStringLiteral("modeAgent"));
        QVERIFY(agentChoice && !agentChoice->property("chosen").toBool());
        QVERIFY(QMetaObject::invokeMethod(agentChoice, "clicked"));
        QTRY_VERIFY(!modeMenu->property("visible").toBool());
        QCOMPARE(chat.mode(), QStringLiteral("agent"));
        QCOMPARE(textOf(window, "modeTitle"), QStringLiteral("HexAgent"));
        // Sus conversaciones (ninguna aún), su pregunta y sus herramientas.
        QCOMPARE(saved->property("count").toInt(), 0);
        QVERIFY(paints(window->contentItem(), QStringLiteral("¿Qué miro en este equipo?")));
        QTRY_VERIFY(window->findChild<QQuickItem*>("agentTools")->isVisible());
        QQuickItem* tool = paintedWith(window->contentItem(), QStringLiteral("agentTool"), QStringLiteral("Disco"));
        QVERIFY(tool);
        QCOMPARE(chat.agentTools(), (QStringList{"disk_explore", "open_programs", "find_programs", "system_status", "files"}));

        // Trabaja con ella, y su conversación queda en la lista del agente.
        QVERIFY(say(QStringLiteral("que ocupa sitio aqui")));
        QCOMPARE(saved->property("count").toInt(), 1);
        QCOMPARE(store.conversations("agent").size(), 1);
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            window->resize(1280, 800);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(400);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_agente.png")));
            QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("newConversation"), "clicked"));
            QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("modeButton"), "clicked"));
            QTRY_VERIFY(modeMenu->property("opened").toBool());
            QTest::qWait(400);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_agente_modo.png")));
            modeMenu->setProperty("visible", false);
        }
        // Una respuesta con una tabla se ve como tabla.
        if (!folder.isEmpty()) {
            QVERIFY(say(QStringLiteral("Lo que mas ocupa en C:\n\n| Que es | Tamaño | Ruta |\n|---|---|---|\n"
                                       "| Modelos | 105.8 GB | C:\\Users\\asus\\modelos\\Qwen4-35B-A3B |\n"
                                       "| Fallout 76 | 97.0 GB | C:\\Program Files (x86)\\Steam\\steamapps\\common\\Fallout76\\Data |\n"
                                       "| World of Warcraft | 74.5 GB | C:\\Program Files (x86)\\World of Warcraft\\Data\\data |\n\n"
                                       "En total explican 277 GB.")));
            QMetaObject::invokeMethod(window->findChild<QObject*>("messages"), "positionViewAtEnd");
            QTest::qWait(500);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_agente_tabla.png")));
        }
        // De vuelta al chat: la suya.
        chat.setMode(QStringLiteral("chat"));
        QTRY_COMPARE(textOf(window, "modeTitle"), QStringLiteral("HexChat"));
        QCOMPARE(saved->property("count").toInt(), 1);
        QVERIFY(paints(window->contentItem(), QStringLiteral("una charla")));
    }

    // Antes de mandar nada a la papelera sale un diálogo con la lista; cerrarlo
    // sin aceptar es que no.
    void laPapeleraPidePermisoEnUnDialogo() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        for (const char* name : {"instalador-viejo.exe", "copia.zip"}) {
            QFile out(dir.filePath(name));
            QVERIFY(out.open(QIODevice::WriteOnly) && out.write(QByteArray(1024 * 1024, 'x')) > 0);
        }
        ChatSession chat;
        QStringList moved;
        auto* tool = qobject_cast<hexcore::TrashTool*>(chat.agentTool(QStringLiteral("trash")));
        QVERIFY(tool);
        tool->setBin([](const QString&) { return hexcore::TrashTool::Bin{}; });
        tool->setMover([&](const QString& path, QString*) {
            moved.append(path);
            return true;
        });
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({"disk_explore", "trash"});
        const QString calls = QStringLiteral("[{\"name\":\"move_to_trash\",\"arguments\":{\"paths\":[\"%1\",\"%2\"]}}]")
                                  .arg(dir.filePath("instalador-viejo.exe"), dir.filePath("copia.zip"));
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", "30000", "--tools", "--calls", calls});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        // En la barra, el tema encendido con lo suyo que esté encendido.
        QQuickItem* side = window->contentItem();
        QTRY_VERIFY(paintedWith(side, QStringLiteral("agentToolExtras"), QStringLiteral("1/3")));

        // La pregunta sale en la respuesta, donde se paró, no en una ventana aparte.
        const auto card = [&] { return shown(side, QStringLiteral("permissionCard")); };
        const auto ask = [&] {
            window->findChild<QObject*>("input")->setProperty("text", QStringLiteral("borra los instaladores"));
            QMetaObject::invokeMethod(window->findChild<QObject*>("send"), "clicked");
            return QTest::qWaitFor([&] { return card() != nullptr; }, 10000);
        };
        QVERIFY(ask());
        QVERIFY(paintedWith(card(), QStringLiteral("permissionPath"), QStringLiteral("instalador-viejo.exe")));
        QTRY_VERIFY(paintedWith(card(), QStringLiteral("permissionPath"), QStringLiteral("copia.zip")));
        QVERIFY(paintedWith(card(), QStringLiteral("permissionTotal"), QStringLiteral("En total: 2.0 MB")));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            window->resize(1280, 800);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(400);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_agente_permiso.png")));
        }
        QVERIFY(paintedWith(card(), QStringLiteral("permissionWarning"), QStringLiteral("se puede recuperar")));
        // «No mover nada» es que no.
        QVERIFY(QMetaObject::invokeMethod(painted(card(), QStringLiteral("permissionDeny")), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QVERIFY(moved.isEmpty());
        QTRY_VERIFY(card() == nullptr);
        // Aceptar sí lo manda.
        QVERIFY(ask());
        QVERIFY(QMetaObject::invokeMethod(painted(card(), QStringLiteral("permissionAllow")), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(moved.size(), 2);
        QTRY_VERIFY(card() == nullptr);
    }

    // Las herramientas del agente se eligen en su diálogo, con interruptores,
    // y lo elegido se guarda en los ajustes para todas las conversaciones.
    void lasHerramientasDelAgenteSeEligenEnSuDialogo() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.setMode(QStringLiteral("agent"));
        QVERIFY(!m_settings.agentToolsChosen());
        QCOMPARE(chat.agentTools(), (QStringList{"disk_explore", "open_programs", "find_programs", "system_status", "files"}));
        QObject* dialog = window->findChild<QObject*>("agentToolsDialog");
        QVERIFY(dialog && !dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("agentToolsChoose"), "clicked"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto* content = qobject_cast<QQuickItem*>(dialog->property("contentItem").value<QObject*>());
        // En una ventana baja no se sale: lo que no cabe se desplaza, y el pie va sin franja.
        window->resize(1000, 600);
        auto* scroll = window->findChild<QQuickItem*>("agentToolsScroll");
        QVERIFY(scroll);
        QTRY_VERIFY(dialog->property("height").toReal() <= 600 - 48);
        QTRY_VERIFY2(scroll->property("scrolls").toBool(), qPrintable(QStringLiteral("%1 %2 %3").arg(scroll->height()).arg(scroll->property("contentHeight").toReal()).arg(dialog->property("height").toReal())));
        auto* footer = dialog->property("footer").value<QObject*>();
        QVERIFY(footer && !footer->property("background").value<QQuickItem*>()->isVisible());
        // El catálogo entero: el tema y lo que cuelga de él, cada cosa con su interruptor.
        for (const char* title : {"Disco", "Papelera", "Borrar del todo",
                                  "Mover y crear carpetas", "Abrir programas", "Buscar programas", "Instalar programas", "Descargar de la web",
                                  "Estado del equipo", "Ficheros"})
            QVERIFY2(paintedWith(content, QStringLiteral("agentToolTitle"), QString::fromUtf8(title)), title);
        const auto toggle = [&](const QString& title) { return paintedWith(content, QStringLiteral("agentToolSwitch"), title); };
        QQuickItem* disk = toggle(QStringLiteral("Disco"));
        QQuickItem* bin = toggle(QStringLiteral("Papelera"));
        QQuickItem* forGood = toggle(QStringLiteral("Borrar del todo"));
        QQuickItem* files = toggle(QStringLiteral("Ficheros"));
        QQuickItem* programs = toggle(QStringLiteral("Abrir programas"));
        QQuickItem* status = toggle(QStringLiteral("Estado del equipo"));
        QQuickItem* finder = toggle(QStringLiteral("Buscar programas"));
        QVERIFY(disk && bin && forGood && files && programs && status && finder);
        // Los temas que no cambian nada vienen puestos; ficheros, programas y estado se quitan aquí.
        QVERIFY(disk->property("on").toBool() && files->property("on").toBool() && programs->property("on").toBool());
        QVERIFY(QMetaObject::invokeMethod(files, "clicked"));
        QVERIFY(QMetaObject::invokeMethod(programs, "clicked"));
        QVERIFY(status->property("on").toBool());
        QVERIFY(QMetaObject::invokeMethod(status, "clicked"));
        QVERIFY(finder->property("on").toBool());
        QVERIFY(QMetaObject::invokeMethod(finder, "clicked"));
        QCOMPARE(chat.agentTools(), QStringList{"disk_explore"});
        QVERIFY(!bin->property("on").toBool() && bin->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(bin, "clicked"));
        QCOMPARE(chat.agentTools(), (QStringList{"disk_explore", "trash"}));
        QTRY_VERIFY(bin->property("on").toBool());
        // Guardado, y a la vista en la barra.
        QVERIFY(m_settings.agentToolsChosen());
        QCOMPARE(m_settings.agentTools(), (QStringList{"disk_explore", "trash"}));
        QTRY_COMPARE(paintedWith(window->contentItem(), QStringLiteral("agentTool"), QStringLiteral("Disco"))
                         ->property("extras").toString(), QStringLiteral("1 de 3 permisos activos"));
        QTRY_VERIFY(paintedWith(window->contentItem(), QStringLiteral("agentToolExtras"), QStringLiteral("1/3")));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            window->resize(1280, 800);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(400);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_agente_herramientas.png")));
        }
        // Apagar el tema apaga lo suyo, que ya no se puede encender.
        QVERIFY(QMetaObject::invokeMethod(disk, "clicked"));
        QVERIFY(chat.agentTools().isEmpty());
        QTRY_VERIFY(!bin->isEnabled() && !bin->property("on").toBool());
        QVERIFY(m_settings.agentToolsChosen() && m_settings.agentTools().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("agentToolsClose"), "clicked"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_VERIFY(window->findChild<QQuickItem*>("agentToolsNone")->isVisible());

        // Otra sesión de la aplicación, con esos ajustes: vuelve como se dejó.
        m_settings.setAgentTools({"disk_explore", "delete"});
        ChatSession later;
        QQmlApplicationEngine second;
        hexui::loadMainWindow(second, later, m_settings);
        QCOMPARE(later.agentTools(), (QStringList{"disk_explore", "delete"}));
    }

    // Guardar, reabrir y borrar desde la ventana, con un almacén en memoria.
    // Subido a leer lo de antes, una flecha lleva de vuelta al final.
    void laFlechaVuelveAlFinal() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QObject* input = window->findChild<QObject*>("input");
        QObject* sendButton = window->findChild<QObject*>("send");
        auto* messages = qobject_cast<QQuickItem*>(window->findChild<QObject*>("messages"));
        auto* arrow = qobject_cast<QQuickItem*>(window->findChild<QObject*>("toEnd"));
        QVERIFY(input && sendButton && messages && arrow);
        // Sin conversación no hay flecha.
        QVERIFY(!arrow->isVisible());
        for (int i = 0; i < 4; ++i) {
            input->setProperty("text", QStringLiteral("un párrafo largo\n\n").repeated(14));
            QVERIFY(QMetaObject::invokeMethod(sendButton, "clicked"));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        }
        // Al final, tampoco.
        QTRY_VERIFY(!arrow->isVisible());
        // Arriba sí, con su nombre; pulsarla baja y la quita.
        QVERIFY(QMetaObject::invokeMethod(messages, "positionViewAtBeginning"));
        QTRY_VERIFY(arrow->isVisible());
        QCOMPARE(arrow->property("text").toString(), QStringLiteral("Ir al último mensaje"));
        // Con sitio, en el margen, sin tapar el texto; sin él, dentro de la ventana.
        window->resize(1500, 800);
        const auto edge = [&] { return (arrow->parentItem()->width() + arrow->parentItem()->property("column").toReal()) / 2; };
        QTRY_VERIFY2(arrow->x() >= edge(), qPrintable(QStringLiteral("%1 / %2").arg(arrow->x()).arg(edge())));
        if (const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT"); !shots.isEmpty()) {
            window->show();
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(600);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_flecha.png")));
        }
        // El índice: una raya por cada mensaje de la persona, en el margen;
        // arriba se lee el primero, y pulsar la tercera lleva a ella.
        auto* index = qobject_cast<QQuickItem*>(window->findChild<QObject*>("chatIndex"));
        QVERIFY(index);
        QTRY_COMPARE(index->property("marks").toInt(), 4);
        QTRY_VERIFY(index->isVisible() && index->opacity() == 1);
        // Pegado al borde derecho, sin salirse.
        QVERIFY(index->x() + index->width() <= index->parentItem()->width());
        QVERIFY(index->x() >= index->parentItem()->width() - 60);
        QTRY_COMPARE(index->property("current").toInt(), 0);
        // Las rayas cuelgan del índice como piezas visuales, no como hijos.
        QList<QObject*> shown;
        for (QQuickItem* mark : index->childItems())
            for (QQuickItem* inside : mark->childItems())
                if (inside->objectName() == QStringLiteral("chatIndexMark") && mark->isVisible())
                    shown.append(inside);
        QCOMPARE(shown.size(), 4);
        std::sort(shown.begin(), shown.end(), [](QObject* a, QObject* b) {
            return qobject_cast<QQuickItem*>(a)->parentItem()->y() < qobject_cast<QQuickItem*>(b)->parentItem()->y();
        });
        QVERIFY(QMetaObject::invokeMethod(qobject_cast<QQuickItem*>(shown.at(2))->parentItem(), "jump"));
        QTRY_VERIFY2(index->property("current").toInt() >= 4 && index->property("current").toInt() <= 5,
                     qPrintable(index->property("current").toString()));
        if (const QString shots = qEnvironmentVariable("HEXCORE_SCREENSHOT"); !shots.isEmpty()) {
            QTest::qWait(400);
            QVERIFY(window->grabWindow().save(QDir(shots).filePath("hex-core_indice.png")));
        }
        // En una ventana estrecha sigue ahí, pegado al borde, y sin pisar la
        // columna del texto: sus rayas quedan a la derecha de ella.
        window->resize(700, 800);
        QTRY_VERIFY(index->x() + index->width() <= index->parentItem()->width());
        QTRY_VERIFY2(index->x() + index->width() - 6 - 16 >= edge() + 4,
                     qPrintable(QStringLiteral("%1 / %2").arg(index->x() + index->width() - 22).arg(edge())));
        QVERIFY(index->isVisible() && index->opacity() == 1);
        QTRY_VERIFY(arrow->x() + arrow->width() <= arrow->parentItem()->width());
        QVERIFY(QMetaObject::invokeMethod(arrow, "clicked"));
        QTRY_VERIFY(!arrow->isVisible());
        QVERIFY(!messages->property("awayFromEnd").toBool());
    }

    void conversacionesGuardadas() {
        hexui::installTranslation(QLocale("es"));
        hexcore::ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        QObject* input = window->findChild<QObject*>("input");
        QObject* sendButton = window->findChild<QObject*>("send");
        QObject* messages = window->findChild<QObject*>("messages");
        QObject* saved = window->findChild<QObject*>("conversations");
        QVERIFY(input && sendButton && messages && saved);
        QVERIFY(paints(window->contentItem(), QStringLiteral("Todavía no hay conversaciones guardadas.")));
        // Al pie, la tarjeta del motor: el modelo y su estado.
        QCOMPARE(textOf(window, "engineModel"), QStringLiteral("modelo"));
        QCOMPARE(textOf(window, "engineState"), QStringLiteral("Listo"));

        const auto say = [&](const QString& text) {
            input->setProperty("text", text);
            QMetaObject::invokeMethod(sendButton, "clicked");
            return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 5000);
        };
        QVERIFY(say(QStringLiteral("la primera")));
        QCOMPARE(saved->property("count").toInt(), 1);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("newConversation"), "clicked"));
        QVERIFY(say(QStringLiteral("la segunda")));
        QCOMPARE(saved->property("count").toInt(), 2);
        // Agrupadas por fecha: las dos son de hoy.
        QTRY_VERIFY(paints(window->contentItem(), QStringLiteral("HOY")));

        // Pulsar una conversación de la lista la pone en pantalla.
        QQuickItem* row = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT(row = painted(window->contentItem(), "conversationRow", QStringLiteral("la primera")), 5000);
        QVERIFY(!row->property("highlighted").toBool());
        QVERIFY(QMetaObject::invokeMethod(row, "clicked"));
        QCOMPARE(messages->property("count").toInt(), 2);
        QCOMPARE(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole).toString(),
                 QStringLiteral("eco: la primera"));
        QTRY_VERIFY_WITH_TIMEOUT(row = painted(window->contentItem(), "conversationRow", QStringLiteral("la primera")), 5000);
        QVERIFY(row->property("highlighted").toBool());

        // La chincheta la ancla arriba, en su grupo, aunque la otra sea más nueva.
        QCOMPARE(store.conversations().first().title, QStringLiteral("la segunda"));
        QVERIFY(QMetaObject::invokeMethod(painted(row, "pinConversation"), "clicked"));
        QCOMPARE(store.conversations().first().title, QStringLiteral("la primera"));
        QTRY_VERIFY(paints(window->contentItem(), QStringLiteral("ANCLADAS")));
        QTRY_VERIFY_WITH_TIMEOUT(row = painted(window->contentItem(), "conversationRow", QStringLiteral("la primera")), 5000);
        QVERIFY(row->property("pinned").toBool());

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_conversaciones.png")));
        }

        // Borrar pide confirmación; hasta confirmarla no se borra nada.
        QQuickItem* erase = painted(row, "deleteConversation");
        QVERIFY(erase);
        QObject* confirm = window->findChild<QObject*>("confirmDelete");
        QVERIFY(confirm);
        QVERIFY(QMetaObject::invokeMethod(erase, "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(confirm->property("opened").toBool(), 5000);
        QCOMPARE(store.conversations().size(), 2);
        QObject* yes = window->findChild<QObject*>("confirmDeleteButton");
        QVERIFY(yes);
        QCOMPARE(yes->property("text").toString(), QStringLiteral("Borrar"));
        QVERIFY(QMetaObject::invokeMethod(yes, "clicked"));
        QCOMPARE(store.conversations().size(), 1);
        QCOMPARE(store.conversations().first().title, QStringLiteral("la segunda"));
        QCOMPARE(saved->property("count").toInt(), 1);
        // Era la que estaba en pantalla: la ventana queda vacía.
        QCOMPARE(messages->property("count").toInt(), 0);
    }

    // Buscar en la lista y renombrar una conversación desde la barra lateral.
    void buscarYRenombrarEnLaLista() {
        hexui::installTranslation(QLocale("es"));
        hexcore::ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QObject* saved = window->findChild<QObject*>("conversations");
        QObject* search = window->findChild<QObject*>("conversationSearch");
        QVERIFY(saved && search);
        // Sin conversaciones no hay nada que buscar.
        QVERIFY(!search->property("visible").toBool());
        for (const char* text : {"una receta de pan", "el horario del tren a Lisboa", "dudas de cálculo"}) {
            chat.send(QString::fromUtf8(text));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            chat.newConversation();
        }
        QCOMPARE(saved->property("count").toInt(), 3);
        QVERIFY(search->property("visible").toBool());
        QCOMPARE(search->property("placeholderText").toString(), QStringLiteral("Buscar conversaciones"));

        search->setProperty("text", QStringLiteral("CALCULO"));
        QCOMPARE(saved->property("count").toInt(), 1);
        search->setProperty("text", QStringLiteral("eco: el horario"));
        QCOMPARE(saved->property("count").toInt(), 1);
        QQuickItem* snippet = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT(
            snippet = paintedWith(window->contentItem(), QStringLiteral("conversationSnippet"),
                                  QStringLiteral("eco: el horario del tren a Lisboa")),
            5000);
        QVERIFY(snippet->isVisible());
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_buscar.png")));
        }
        search->setProperty("text", QStringLiteral("nada de esto"));
        QCOMPARE(saved->property("count").toInt(), 0);
        QVERIFY(search->property("visible").toBool());
        QVERIFY(paints(window->contentItem(), QStringLiteral("No se encontró nada.")));
        search->setProperty("text", QString());
        QCOMPARE(saved->property("count").toInt(), 3);

        // Renombrar: el lápiz abre el campo con el título; Intro lo guarda.
        QQuickItem* row = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT(row = painted(window->contentItem(), "conversationRow", QStringLiteral("una receta de pan")), 5000);
        QQuickItem* pencil = painted(row, "renameConversation");
        QQuickItem* field = painted(row, "renameField");
        QVERIFY(pencil && field);
        QVERIFY(!field->isVisible());
        QVERIFY(QMetaObject::invokeMethod(pencil, "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(field->isVisible(), 5000);
        QCOMPARE(field->property("text").toString(), QStringLiteral("una receta de pan"));
        if (!folder.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_renombrar.png")));
        }
        field->setProperty("text", QStringLiteral("Pan de masa madre"));
        QVERIFY(QMetaObject::invokeMethod(field, "editingFinished"));
        QTRY_VERIFY_WITH_TIMEOUT(painted(window->contentItem(), "conversationRow", QStringLiteral("Pan de masa madre")), 5000);
        QCOMPARE(saved->property("count").toInt(), 3);
        bool renamed = false;
        for (const auto& c : store.conversations())
            renamed = renamed || c.title == QStringLiteral("Pan de masa madre");
        QVERIFY(renamed);

        // Esc deja el título como estaba: cierra el campo sin guardar, y lo que
        // luego dé el campo al perder el foco ya no cuenta.
        QTRY_VERIFY_WITH_TIMEOUT(row = painted(window->contentItem(), "conversationRow", QStringLiteral("dudas de cálculo")), 5000);
        field = painted(row, "renameField");
        QVERIFY(QMetaObject::invokeMethod(painted(row, "renameConversation"), "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(field->isVisible(), 5000);
        field->setProperty("text", QStringLiteral("otro título"));
        row->setProperty("editing", false);
        QTRY_VERIFY_WITH_TIMEOUT(!field->isVisible(), 5000);
        QVERIFY(QMetaObject::invokeMethod(field, "editingFinished"));
        QVERIFY(painted(window->contentItem(), "conversationRow", QStringLiteral("dudas de cálculo")));
    }

    void siNoSePuedeGuardarLoDice() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings, QStringLiteral("disco lleno"));
        QCOMPARE(engine.rootObjects().size(), 1);
        QCOMPARE(textOf(engine.rootObjects().first(), "storageError"),
                 QStringLiteral("Las conversaciones no se están guardando: disco lleno"));
    }

    void siElMotorFallaSeVeElMotivo() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        chat.start(QStringLiteral("no-existe-este-runtime"), QStringLiteral("modelo.hnf"));
        QTRY_VERIFY_WITH_TIMEOUT(textOf(engine.rootObjects().first(), "status").startsWith("Error: No se pudo lanzar"), 5000);
    }
};

QTEST_MAIN(MainWindowChatTest)
#include "test_main_window_chat.moc"
