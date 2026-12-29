// Las páginas de Ajustes: modelo, idioma, buscador, interfaz, personalidad y memoria.
// La ventana de verdad sobre el runtime de mentira; lo común, en window_test_support.
#include "window_test_support.hpp"

#include <QFontInfo>
#include <functional>

class MainWindowSettingsTest : public WindowTestBase {
    Q_OBJECT

private slots:
    void init() { resetSettings(); }

    // La pantalla de ajustes: enseña lo que hay, y al guardar recarga el modelo
    // con lo nuevo sin perder la conversación.
    void losAjustesCambianElModelo() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        QCOMPARE(textOf(window, "openSettings"), QStringLiteral("Configuración"));
        auto* gear = window->findChild<QQuickItem*>("settingsGear");
        QVERIFY(gear && gear->isVisible() && gear->width() > 0);
        visitSettings(window, {0, 2});
        QObject* model = window->findChild<QObject*>("settingsModel");
        QObject* contextAuto = window->findChild<QObject*>("settingsContextAuto");
        QObject* contextFixed = window->findChild<QObject*>("settingsContextFixed");
        QObject* context = window->findChild<QObject*>("settingsContext");
        QObject* temperatureDefault = window->findChild<QObject*>("settingsTemperatureDefault");
        QObject* temperatureCustom = window->findChild<QObject*>("settingsTemperatureCustom");
        QObject* temperature = window->findChild<QObject*>("settingsTemperature");
        QObject* save = window->findChild<QObject*>("settingsSave");
        QVERIFY(model && contextAuto && contextFixed && context && temperatureDefault && temperatureCustom
                && temperature && save);
        QVERIFY(!window->property("showSettings").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("openSettings"), "clicked"));
        // Los ajustes ocupan el sitio de la conversación, con lo que hay.
        QVERIFY(window->property("showSettings").toBool());
        QVERIFY(paints(window->contentItem(), QStringLiteral("Motor y modelo")));
        QCOMPARE(textOf(window, "settingsRuntime"), m_settings.runtimePath());
        QCOMPARE(model->property("text").toString(), QStringLiteral("modelo.hnf"));
        QVERIFY(contextAuto->property("checked").toBool());
        QVERIFY(temperatureDefault->property("checked").toBool());

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(400);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_ajustes.png")));
        }

        // Sin cambios no hay nada que avisar.
        QVERIFY(!textOf(window, "settingsUnsaved").contains(QStringLiteral("sin guardar")));
        // Solo con cambiar el contexto ya se avisa de que falta guardar.
        QVERIFY(QMetaObject::invokeMethod(contextFixed, "clicked"));
        QTRY_VERIFY(textOf(window, "settingsUnsaved").startsWith(QStringLiteral("Aún sin guardar")));
        QVERIFY(QMetaObject::invokeMethod(contextAuto, "clicked"));
        QTRY_VERIFY(!textOf(window, "settingsUnsaved").contains(QStringLiteral("sin guardar")));
        model->setProperty("text", QStringLiteral("otro.hnf"));
        QVERIFY(QMetaObject::invokeMethod(contextFixed, "clicked"));
        context->setProperty("value", 2048);
        // El motor no cambia hasta pulsar su botón.
        QCOMPARE(m_settings.modelPath(), QStringLiteral("modelo.hnf"));
        QVERIFY(QMetaObject::invokeMethod(save, "clicked"));
        QTRY_VERIFY(!textOf(window, "settingsUnsaved").contains(QStringLiteral("sin guardar")));
        // La temperatura se aplica según se escribe; lo que no vale se ignora.
        QVERIFY(QMetaObject::invokeMethod(temperatureCustom, "clicked"));
        QCOMPARE(chat.temperature(), 0.7);
        temperature->setProperty("text", QStringLiteral("0,2"));
        QCOMPARE(chat.temperature(), 0.2);
        temperature->setProperty("text", QStringLiteral("abc"));
        temperature->setProperty("text", QStringLiteral("7"));
        QCOMPARE(chat.temperature(), 0.2);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("closeSettings"), "clicked"));
        QVERIFY(!window->property("showSettings").toBool());

        QCOMPARE(m_settings.modelPath(), QStringLiteral("otro.hnf"));
        QCOMPARE(m_settings.contextTokens(), 2048);
        QCOMPARE(chat.temperature(), 0.2);
        // El modelo se recarga con el contexto nuevo y la conversación sigue ahí.
        QTRY_COMPARE_WITH_TIMEOUT(chat.contextLength(), 2048, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.messages()->rowCount(), 2);
    }

    // La temperatura por defecto es la que trae el modelo, según razone o no. No se
    // manda (la pone el motor), y es la que se propone al poner una propia.
    void laTemperaturaPorDefectoEsLaDelModelo() {
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), {"--bos", "<bos>", "--think", "--sampling"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(chat.canThink());
        visitSettings(window, {2});
        QObject* byDefault = window->findChild<QObject*>("settingsTemperatureDefault");
        QObject* custom = window->findChild<QObject*>("settingsTemperatureCustom");
        QObject* field = window->findChild<QObject*>("settingsTemperature");
        QVERIFY(byDefault && custom && field);
        QCOMPARE(byDefault->property("text").toString(), QStringLiteral("La del modelo"));
        QVERIFY(byDefault->property("checked").toBool());
        QCOMPARE(field->property("text").toString(), QStringLiteral("0.6"));
        chat.setThinkingLevel(2);
        QCOMPARE(field->property("text").toString(), QStringLiteral("1"));
        // Mirarla no la fija: el turno sigue sin mandar ninguna.
        QVERIFY(chat.temperature() < 0);
        QVERIFY(QMetaObject::invokeMethod(custom, "clicked"));
        QCOMPARE(chat.temperature(), 1.0);
        // Una propia no la mueve el razonamiento.
        chat.setThinkingLevel(0);
        QCOMPARE(field->property("text").toString(), QStringLiteral("1"));
        QCOMPARE(chat.temperature(), 1.0);
        QVERIFY(QMetaObject::invokeMethod(byDefault, "clicked"));
        QVERIFY(chat.temperature() < 0);
    }

    // Cambiar el idioma se ve al momento y no recarga nada.
    void cambiarElIdiomaNoRecargaElModelo() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(textOf(window, "status"), QStringLiteral("Listo"), 5000);
        QSignalSpy states(&chat, &ChatSession::stateChanged);

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("openSettings"), "clicked"));
        QVERIFY(window->property("showSettings").toBool());
        visitSettings(window, {4});
        QObject* language = window->findChild<QObject*>("settingsLanguage");
        QVERIFY(language);
        QCOMPARE(language->property("currentIndex").toInt(), 0);
        QCOMPARE(language->property("displayText").toString(), QStringLiteral("El del sistema"));
        QVERIFY(QMetaObject::invokeMethod(language, "activated", Q_ARG(int, 1)));
        QCOMPARE(language->property("currentIndex").toInt(), 1);
        QVERIFY(paints(window->contentItem(), QStringLiteral("Engine and model")));
        QTRY_COMPARE(textOf(window, "status"), QStringLiteral("Ready"));
        QCOMPARE(textOf(window, "openSettings"), QStringLiteral("Settings"));
        QCOMPARE(m_settings.language(), QStringLiteral("en"));
        QCOMPARE(states.count(), 0);
    }

    // En Ajustes › Web se elige el buscador y se guarda su clave: la que no
    // tiene forma se rechaza diciendo por qué, la buena se enseña solo por su
    // final y se puede probar y quitar.
    void enAjustesSeEligeElBuscador() {
        hexui::installTranslation(QLocale("es"));
        hexcore::Settings settings;
        QObject::connect(&settings, &hexcore::Settings::searchTestRequested, &settings,
                         [&settings](const QString& engine) { settings.reportSearchTest(engine, 3, {}); });
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("openSettings"), "clicked"));
        window->setProperty("settingsSection", 3);
        QTRY_VERIFY(painted(window->contentItem(), QStringLiteral("settingsSearch_tavily")));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchActive"), QStringLiteral("DuckDuckGo")));
        // La web, permitida de entrada; se puede quitar del todo.
        QVERIFY(settings.webAllowed());
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("settingsWebOff")), "clicked"));
        QVERIFY(!settings.webAllowed());
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchActive"), QStringLiteral("no usa la web")));
        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("settingsWebOn")), "clicked"));
        QVERIFY(settings.webAllowed());

        QVERIFY(QMetaObject::invokeMethod(painted(window->contentItem(), QStringLiteral("settingsSearch_tavily")), "clicked"));
        QCOMPARE(settings.searchEngine(), QStringLiteral("tavily"));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchActive"), QStringLiteral("hasta que")));
        QObject* field = window->findChild<QObject*>("settingsSearchCredential");
        QVERIFY(field && field->property("visible").toBool());
        field->setProperty("text", QStringLiteral("no-es-de-tavily"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("settingsSearchSave"), "clicked"));
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchNote"), QStringLiteral("tvly-")));
        QVERIFY(!settings.hasSearchCredential("tavily"));

        field->setProperty("text", QStringLiteral("tvly-de-prueba-9876"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("settingsSearchSave"), "clicked"));
        QCOMPARE(settings.activeSearchEngine(), QStringLiteral("tavily"));
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchSaved"), QStringLiteral("…9876")));
        QVERIFY(!field->property("visible").toBool());
        QVERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchActive"), QStringLiteral("Tavily")));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("settingsSearchTest"), "clicked"));
        QTRY_VERIFY(paintsIn(window->contentItem(), QStringLiteral("settingsSearchNote"), QStringLiteral("3")));

        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath("hex-core_ajustes_web.png")));
        }

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("settingsSearchRemove"), "clicked"));
        QCOMPARE(settings.activeSearchEngine(), QStringLiteral("duckduckgo"));
        QTRY_VERIFY(field->property("visible").toBool());
    }

    // Sin motor ni modelo, la ventana lo dice y desde ajustes se arregla.
    void sinMotorNiModeloSeEligenEnAjustes() {
        hexui::installTranslation(QLocale("es"));
        hexcore::Settings empty;
        // La bienvenida ya se hizo (o se cerró): aquí se mira lo de después.
        empty.setSetupDone(true);
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, empty);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(textOf(window, "status").contains(QStringLiteral("configuración")));
        QCOMPARE(chat.state(), ChatSession::State::Idle);

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("openSettings"), "clicked"));
        QVERIFY(window->property("showSettings").toBool());
        window->findChild<QObject*>("settingsRuntime")->setProperty("text", QStringLiteral(FAKE_RUNTIME));
        window->findChild<QObject*>("settingsModel")->setProperty("text", QStringLiteral("modelo.hnf"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("settingsSave"), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(textOf(window, "status"), QStringLiteral("Listo"), 5000);
    }

    // Las tarjetas de los ajustes se ensanchan con la ventana, hasta un tope,
    // en vez de quedarse en una columna estrecha; la letra no cambia.
    void losAjustesCrecenConLaVentana() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 4);
        QObject* view = window->findChild<QObject*>("settingsView");
        QVERIFY(view);
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        auto shot = [&](const QString& name) {
            if (folder.isEmpty())
                return;
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(name)));
        };
        window->resize(1100, 760);
        QQuickItem* column = nullptr;
        QTRY_VERIFY((column = shown(window->contentItem(), QStringLiteral("settingsColumn"))));
        QTRY_VERIFY(column->width() > 600);
        const qreal small = column->width();
        const int font = view->property("fontSize").toInt();
        shot(QStringLiteral("hex-core_ajustes_1100.png"));
        window->resize(1700, 1000);
        QTRY_COMPARE(column->width(), 880.0);
        QVERIFY(column->width() > small);
        QCOMPARE(view->property("fontSize").toInt(), font);
        shot(QStringLiteral("hex-core_ajustes_1700.png"));
    }

    // Ajustes › Personalidad y › Memoria (cada una en su fichero): el tono se
    // elige con su píldora; un recuerdo se añade a mano, sale en la lista y
    // «Olvidarlo todo» lo borra tras confirmarlo.
    void personalidadYMemoriaEnAjustes() {
        hexui::installTranslation(QLocale("es"));
        hexcore::memory::MemoryStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        hexcore::memory::MemoryService memory(&store);
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings, {}, &memory);
        QObject* root = engine.rootObjects().first();
        auto* window = qobject_cast<QQuickWindow*>(root);
        QVERIFY(window);
        const QString tone = m_settings.assistantTone();
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 9);
        QQuickItem* warm = nullptr;
        QTRY_VERIFY((warm = shown(window->contentItem(), QStringLiteral("settingsTone_warm"))));
        QVERIFY(QMetaObject::invokeMethod(warm, "clicked"));
        QCOMPARE(m_settings.assistantTone(), QStringLiteral("warm"));
        m_settings.setAssistantTone(tone);

        window->setProperty("settingsSection", 10);
        QQuickItem* field = nullptr;
        QTRY_VERIFY((field = shown(window->contentItem(), QStringLiteral("settingsMemoryNew"))));
        QVERIFY(shown(window->contentItem(), QStringLiteral("settingsMemoryEmpty")));
        field->setProperty("text", QStringLiteral("Soy vegetariano"));
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("settingsMemoryAdd")), "clicked"));
        QCOMPARE(store.facts(hexcore::memory::FactState::Confirmed).size(), 1);
        const qint64 id = store.facts(hexcore::memory::FactState::Confirmed).first().id;
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("settingsFact_%1").arg(id)));
        QVERIFY(field->property("text").toString().isEmpty());
        // Es de quién es: va siempre, y no hay nada que priorizar.
        QVERIFY(!shown(window->contentItem(), QStringLiteral("settingsFactPriority")));
        // La ficha: está en «Quién eres» y se puede pasar a otro apartado.
        QCOMPARE(store.fact(id).section, hexcore::memory::Section::About);
        store.addNote(QStringLiteral("no me gusta el cilantro"), hexcore::memory::Section::Dislikes, false,
                      hexcore::memory::FactOrigin::Extracted, 0, 0, 0);
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("settingsFactEdit")), "clicked"));
        QQuickItem* section = nullptr;
        QTRY_VERIFY((section = shown(window->contentItem(), QStringLiteral("settingsFactSection"))));
        const auto shot = [&](const QString& name) {
            if (const QString dir = qEnvironmentVariable("HEXCORE_SCREENSHOT"); !dir.isEmpty()) {
                QTest::qWait(300);
                QVERIFY(window->grabWindow().save(QDir(dir).filePath(name)));
            }
        };
        window->resize(window->width(), 1050);
        shot(QStringLiteral("hex-core_memoria_editar.png"));
        QCOMPARE(section->property("currentIndex").toInt(), 0);
        section->setProperty("currentIndex", 1);
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("settingsFactSave")), "clicked"));
        QCOMPARE(store.fact(id).section, hexcore::memory::Section::Habits);
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("settingsFact_%1").arg(id)));

        // Lo prioritario sube a su apartado, y vuelve al suyo al quitarlo.
        QVERIFY(memory.add(QStringLiteral("Estoy desarrollando un motor que se llama FARO")));
        const qint64 motor = store.facts(hexcore::memory::FactState::Confirmed).first().id;
        const auto inPlace = [&](const QString& place) {
            QQuickItem* group = shown(window->contentItem(), QStringLiteral("settingsMemorySection_") + place);
            return group ? shown(group, QStringLiteral("settingsFact_%1").arg(motor)) : nullptr;
        };
        const auto press = [&](const QString& place, const QString& says) {
            QQuickItem* row = inPlace(place);
            QQuickItem* button = row ? shown(row, QStringLiteral("settingsFactPriority")) : nullptr;
            return button && button->property("text").toString() == says && QMetaObject::invokeMethod(button, "clicked");
        };
        const QString own = hexcore::memory::sectionName(store.fact(motor).section);
        QTRY_VERIFY(inPlace(own));
        QVERIFY(press(own, QStringLiteral("Priorizar")));
        QVERIFY(store.fact(motor).priority);
        QTRY_VERIFY(inPlace(QStringLiteral("priority")));
        QVERIFY(!inPlace(own));
        shot(QStringLiteral("hex-core_memoria.png"));
        QVERIFY(press(QStringLiteral("priority"), QStringLiteral("Quitar prioridad")));
        QVERIFY(!store.fact(motor).priority);
        QTRY_VERIFY(inPlace(own));

        QQuickItem* forgetAll = nullptr;
        QTRY_VERIFY((forgetAll = shown(window->contentItem(), QStringLiteral("settingsMemoryForgetAll"))));
        QVERIFY(QMetaObject::invokeMethod(forgetAll, "clicked"));
        QObject* dialog = root->findChild<QObject*>(QStringLiteral("confirmForgetAll"));
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QObject* confirm = root->findChild<QObject*>(QStringLiteral("confirmForgetAllButton"));
        QVERIFY(confirm);
        QVERIFY(QMetaObject::invokeMethod(confirm, "clicked"));
        QVERIFY(store.facts(hexcore::memory::FactState::Confirmed).isEmpty());
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("settingsMemoryEmpty")));
    }

    // Ajustes › Acceso externo: encender la red local saca el QR; un móvil
    // emparejado sale en la lista y se puede quitar; apagarla deja de escuchar.
    void accesoDesdeElMovil() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        hexcore::RemoteAccount account;
        account.setIterationsForTests(1000);
        hexcore::RemoteServer remote(&chat, nullptr);
        remote.setPreferredPort(0);
        remote.setAccount(&account);
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings, {}, nullptr, &remote);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1100, 900);
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 8);
        QQuickItem* on = nullptr;
        QTRY_VERIFY((on = shown(window->contentItem(), QStringLiteral("remoteLanOn"))));
        QVERIFY(shown(window->contentItem(), QStringLiteral("remoteNoDevices")));
        QVERIFY(!remote.listening());

        // La cuenta se crea aquí mismo: con las contraseñas distintas, no.
        QVERIFY(shown(window->contentItem(), QStringLiteral("remoteAccountForm")));
        shown(window->contentItem(), QStringLiteral("accountUser"))->setProperty("text", QStringLiteral("andres"));
        shown(window->contentItem(), QStringLiteral("accountPassword"))->setProperty("text", QStringLiteral("secreta-123"));
        shown(window->contentItem(), QStringLiteral("accountConfirm"))->setProperty("text", QStringLiteral("secreta-456"));
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("accountGo")), "clicked"));
        QVERIFY(!account.exists());
        QVERIFY(shown(window->contentItem(), QStringLiteral("accountError"))->property("text").toString().contains(QStringLiteral("no coinciden")));
        shown(window->contentItem(), QStringLiteral("accountConfirm"))->setProperty("text", QStringLiteral("secreta-123"));
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("accountGo")), "clicked"));
        QVERIFY(account.exists());
        QTRY_VERIFY(!shown(window->contentItem(), QStringLiteral("remoteAccountForm")));
        QVERIFY(shown(window->contentItem(), QStringLiteral("remoteAccountChange")));

        QVERIFY(QMetaObject::invokeMethod(on, "clicked"));
        QVERIFY(m_settings.lanAccess());
        QVERIFY(remote.listening());
        QVERIFY(shown(window->contentItem(), QStringLiteral("remoteUnencrypted")));
        // Sin red de casa (un equipo de pruebas) lo dice; con ella, el QR.
        if (remote.address().isEmpty()) {
            QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("remoteNoNetwork")));
        } else {
            QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("remoteQr")));
            // La dirección en texto, para un equipo sin cámara: sin clave.
            QQuickItem* link = shown(window->contentItem(), QStringLiteral("pairingLinkText"));
            QVERIFY(link);
            QCOMPARE(link->property("text").toString(), remote.baseUrl());
            QVERIFY(!remote.baseUrl().contains(QLatin1Char('#')));
        }
        // Un móvil entra sin código y sale en la lista.
        const QString key = remote.pairedDevices().join(QStringLiteral("Pixel 8"));
        QVERIFY(!key.isEmpty());
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("remoteDevice_") + remote.pairedDevices().devices().first().id));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(QStringLiteral("hex-core_acceso_externo.png"))));
        }
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("remoteRemoveDevice")), "clicked"));
        QVERIFY(remote.pairedDevices().check(key).isEmpty());
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("remoteNoDevices")));

        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("remoteLanOff")), "clicked"));
        QVERIFY(!remote.listening());

        // Tailscale, con su propio interruptor: si este equipo está en
        // Tailscale sale su QR; si no, lo dice y ofrece conseguirlo.
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("remoteTailscaleOn")), "clicked"));
        QVERIFY(m_settings.tailscaleAccess());
        QVERIFY(remote.listening());
        QVERIFY(!remote.lanEnabled());
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("remoteTailscaleNote")));
        QVERIFY(!shown(window->contentItem(), QStringLiteral("remoteUnencrypted")));
        if (remote.tailscaleAddress().isEmpty()) {
            QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("remoteNoTailscale")));
            QVERIFY(shown(window->contentItem(), QStringLiteral("remoteGetTailscale")));
        } else {
            QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("remoteTailscaleQr")));
            QCOMPARE(shown(window->contentItem(), QStringLiteral("remoteTailscalePairingLink"))->property("url").toString(),
                     remote.tailscaleUrl());
        }
        if (!folder.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(QStringLiteral("hex-core_acceso_tailscale.png"))));
        }
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("remoteTailscaleOff")), "clicked"));
        QVERIFY(!remote.listening());
    }

    // Soltar el modelo: se elige en Ajustes › Motor y modelo, y arriba se dice
    // cuándo está soltado.
    void soltarElModeloDesdeAjustes() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QQuickItem* root = window->contentItem();
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 0);
        QTRY_VERIFY(painted(root, QStringLiteral("unloadAfter30")));
        QVERIFY(painted(root, QStringLiteral("unloadAfter10"))->property("checked").toBool());
        QCOMPARE(painted(root, QStringLiteral("unloadAfter0"))->property("text").toString(), QStringLiteral("Nunca"));
        QVERIFY(QMetaObject::invokeMethod(painted(root, QStringLiteral("unloadAfter30")), "clicked"));
        QCOMPARE(m_settings.unloadMinutes(), 30);
        QTRY_VERIFY(painted(root, QStringLiteral("unloadAfter30"))->property("checked").toBool());
        // Soltado: la barra de arriba lo dice.
        window->setProperty("showSettings", false);
        chat.setUnloadAfterMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(chat.asleep(), 5000);
        QTRY_VERIFY(paintsIn(root, QStringLiteral("status"), QStringLiteral("liberar memoria")));
        QVERIFY(painted(root, QStringLiteral("status"))->isVisible());
    }

    // Los expertos en la CPU: el interruptor de Motor y modelo pone
    // HELIOS_EXPERTOS_CPU=auto para los motores que lanza Hex y recarga el
    // modelo cargado; apagarlo la quita. En reposo no carga nada.
    void losExpertosEnLaCpu() {
        qunsetenv("HELIOS_EXPERTOS_CPU");
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QQuickItem* root = window->contentItem();
        QVERIFY(!m_settings.expertsOnCpu());
        QVERIFY(!qEnvironmentVariableIsSet("HELIOS_EXPERTOS_CPU"));
        QVERIFY(hexui::startChat(engine, chat, m_settings));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 0);
        QQuickItem* toggle = nullptr;
        QTRY_VERIFY((toggle = painted(root, QStringLiteral("settingsExpertsOnCpu"))));
        QCOMPARE(toggle->property("text").toString(),
                 QStringLiteral("Calcular en la CPU los expertos que no caben en la gráfica (experimental)"));

        QSignalSpy loading(&chat, &ChatSession::stateChanged);
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QVERIFY(m_settings.expertsOnCpu());
        QCOMPARE(qgetenv("HELIOS_EXPERTOS_CPU"), QByteArray("auto"));
        QVERIFY(chat.state() == ChatSession::State::Loading || chat.state() == ChatSession::State::Idle);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(loading.count() >= 2);

        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QVERIFY(!m_settings.expertsOnCpu());
        QVERIFY(!qEnvironmentVariableIsSet("HELIOS_EXPERTOS_CPU"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        // En reposo cambia la variable, pero no se carga nada.
        chat.setUnloadAfterMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(chat.asleep(), 5000);
        chat.setUnloadAfterMs(0);
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QCOMPARE(qgetenv("HELIOS_EXPERTOS_CPU"), QByteArray("auto"));
        QTest::qWait(200);
        QVERIFY(chat.asleep());
        QVERIFY(!chat.runtime().running());
        m_settings.setExpertsOnCpu(false);
    }

    // El tema se elige en Ajustes › Interfaz y cambia los colores al momento,
    // también los del código.
    void losTemasCambianLosColores() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), {"--bos", "<bos>", "--think", "--ctx", "30000"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("Mira el [manual](https://example.org/m) y esto:\n\n```python\ndef hola():\n"
                                 "    return \"hola\"  # saluda\n```"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QQuickItem* code = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((code = paintedWith(window->contentItem(), QStringLiteral("codeText"), QStringLiteral("hola"))), 5000);
        // El panel de la conversación lleva el fondo del tema; alrededor, el de la barra.
        auto panelColor = [&] { return window->findChild<QObject*>("panel")->property("color").value<QColor>(); };
        QCOMPARE(panelColor(), QColor("#111215"));
        // La letra es la que va dentro de Hex, no la del sistema.
        QObject* input = window->findChild<QObject*>("input");
        QVERIFY(input);
        QCOMPARE(QFontInfo(input->property("font").value<QFont>()).family(), QStringLiteral("Lato"));
        // En Linux la ventana es transparente (sus esquinas redondas las pone Hex)
        // y ese fondo lo pinta un rectángulo.
        QObject* backdrop = window->findChild<QObject*>("frameBackdrop");
        QVERIFY(backdrop);
        QCOMPARE(window->property("frameless").toBool() ? backdrop->property("color").value<QColor>() : window->color(),
                 QColor("#191a1e"));
        QVERIFY(code->property("text").toString().contains(QStringLiteral("#c3a6e0")));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        auto shot = [&](const QString& name) {
            if (folder.isEmpty())
                return;
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(250);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(name)));
        };
        shot(QStringLiteral("hex-core_tema_grafito.png"));

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("openSettings"), "clicked"));
        window->setProperty("settingsSection", 4);
        QQuickItem* light = nullptr;
        QTRY_VERIFY((light = painted(window->contentItem(), QStringLiteral("settingsTheme_light"))));
        QVERIFY(QMetaObject::invokeMethod(light, "clicked"));
        QCOMPARE(m_settings.theme(), QStringLiteral("light"));
        QTRY_COMPARE(panelColor(), QColor("#ffffff"));
        shot(QStringLiteral("hex-core_tema_ajustes_claro.png"));
        window->setProperty("showSettings", false);
        QTRY_VERIFY((code = paintedWith(window->contentItem(), QStringLiteral("codeText"), QStringLiteral("hola"))));
        QTRY_VERIFY(code->property("text").toString().contains(QStringLiteral("#8a4fb8")));
        shot(QStringLiteral("hex-core_tema_claro.png"));

        m_settings.setTheme(QStringLiteral("black"));
        QTRY_COMPARE(panelColor(), QColor("#000000"));
        QTRY_VERIFY(code->property("text").toString().contains(QStringLiteral("#c3a6e0")));
        shot(QStringLiteral("hex-core_tema_negro.png"));

        // El acento va aparte del tema: en negro, violeta claro; en claro, el
        // violeta hondo. Los enlaces lo siguen.
        QQuickItem* message = paintedWith(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("manual"));
        QVERIFY(message);
        QVERIFY(message->property("text").toString().contains(QStringLiteral("#7fd1b9")));
        window->setProperty("showSettings", true);
        QQuickItem* violet = nullptr;
        QTRY_VERIFY((violet = painted(window->contentItem(), QStringLiteral("settingsAccent_violet"))));
        QVERIFY(QMetaObject::invokeMethod(violet, "clicked"));
        QCOMPARE(m_settings.accent(), QStringLiteral("violet"));
        shot(QStringLiteral("hex-core_acento_ajustes_negro.png"));
        window->setProperty("showSettings", false);
        QTRY_VERIFY((message = paintedWith(window->contentItem(), QStringLiteral("modelMessage"), QStringLiteral("manual"))));
        QTRY_VERIFY(message->property("text").toString().contains(QStringLiteral("#b9a3ec")));
        shot(QStringLiteral("hex-core_acento_violeta_negro.png"));
        m_settings.setTheme(QStringLiteral("light"));
        QTRY_VERIFY(message->property("text").toString().contains(QStringLiteral("#7350c8")));
        shot(QStringLiteral("hex-core_acento_violeta_claro.png"));
    }

    // El agente con el modelo cargado: lo cambiado en Conversación se guarda para
    // ese modelo y vale en la sesión; en el «+», el tema que el perfil deja fuera
    // sigue elegido y lo dice.
    void elAgenteConEsteModelo() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        visitSettings(window, {2});
        QObject* topK = window->findChild<QObject*>("agentTopK");
        QObject* reset = window->findChild<QObject*>("agentProfileReset");
        QObject* group = window->findChild<QObject*>("agentProfileGroup");
        QVERIFY(topK && reset && group);
        const auto changedHere = [&] { return group->property("overrides").toMap().size(); };
        QCOMPARE(changedHere(), 0);
        topK->setProperty("text", QStringLiteral("30"));
        QVERIFY(QMetaObject::invokeMethod(topK, "editingFinished"));
        QCOMPARE(m_settings.agentOverride(chat.modelPath()).value("top_k").toInt(), 30);
        QCOMPARE(chat.agentProfile().topK, 30);
        // Lo que no vale no se guarda; vacío vuelve a seguir al modelo.
        topK->setProperty("text", QStringLiteral("500"));
        QVERIFY(QMetaObject::invokeMethod(topK, "editingFinished"));
        QCOMPARE(chat.agentProfile().topK, 30);
        topK->setProperty("text", QString());
        QVERIFY(QMetaObject::invokeMethod(topK, "editingFinished"));
        QCOMPARE(chat.agentProfile().topK, 0);
        QVERIFY(m_settings.agentOverride(chat.modelPath()).isEmpty());

        m_settings.setAgentOverride(chat.modelPath(), QStringLiteral("tools"), QStringList{"files"});
        QVERIFY(chat.agentProfile().limitsTools);
        QTRY_COMPARE(changedHere(), 1);
        chat.setMode(QStringLiteral("agent"));
        QObject* dialog = window->findChild<QObject*>("agentToolsDialog");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>("agentToolsChoose"), "clicked"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto* content = qobject_cast<QQuickItem*>(dialog->property("contentItem").value<QObject*>());
        // Lo que hace un Repeater no sale en findChildren: se recorre lo que se pinta.
        int notOffered = 0;
        const std::function<void(QQuickItem*)> count = [&](QQuickItem* item) {
            if (item->objectName() == QLatin1String("agentToolNotOffered") && item->isVisible())
                ++notOffered;
            for (QQuickItem* child : item->childItems())
                count(child);
        };
        count(content);
        // Disco, Cambiar ficheros… todos los temas menos Ficheros.
        const QVariantList catalog = chat.agentCatalog();
        const int topics = int(std::count_if(catalog.cbegin(), catalog.cend(),
            [](const QVariant& tool) { return tool.toMap().value("within").toString().isEmpty(); }));
        QCOMPARE(notOffered, topics - 1);
        QCOMPARE(chat.agentTools(), (QStringList{"disk_explore", "open_programs", "find_programs", "system_status", "files"}));

        QVERIFY(QMetaObject::invokeMethod(reset, "clicked"));
        QVERIFY(m_settings.agentOverride(chat.modelPath()).isEmpty());
        QVERIFY(!chat.agentProfile().limitsTools);
    }
};

QTEST_MAIN(MainWindowSettingsTest)
#include "test_main_window_settings.moc"
