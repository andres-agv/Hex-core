// La bienvenida del primer arranque: cuándo sale, sus pasos y volver a verla.
// La ventana de verdad; lo común, en window_test_support.
#include "window_test_support.hpp"

#include <QCryptographicHash>
#include <QSettings>

class MainWindowWelcomeTest : public WindowTestBase {
    Q_OBJECT

    // Deja una captura si se pide con HEXCORE_SCREENSHOT.
    void shot(QQuickWindow* window, const QString& name) {
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (folder.isEmpty())
            return;
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(700);
        QVERIFY(window->grabWindow().save(QDir(folder).filePath(name + QStringLiteral(".png"))));
    }
    void click(QQuickWindow* window, const char* name) {
        // Los de un Repeater no cuelgan de la ventana como objetos: se buscan entre lo que se pinta.
        QObject* button = window->findChild<QObject*>(QLatin1String(name));
        if (!button)
            button = painted(window->contentItem(), QLatin1String(name));
        QVERIFY2(button, name);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
    }

private slots:
    void init() { resetSettings(); }

    void laBienvenidaSaleUnaVezYGuardaLoElegido_data() {
        QTest::addColumn<QString>("language");
        QTest::newRow("es") << QStringLiteral("es");
        QTest::newRow("en") << QStringLiteral("en");
    }
    // Sin motor ni modelo y sin haberla hecho, sale al abrir. Lo que se elige se
    // guarda al momento (también en qué paso va) y al entrar queda hecha: no
    // vuelve a salir.
    void laBienvenidaSaleUnaVezYGuardaLoElegido() {
        QFETCH(QString, language);
        hexui::installTranslation(QLocale(language));
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("settings.ini"));
        {
            hexcore::Settings settings;
            settings.open(file);
            QVERIFY(!settings.setupDone());
            // Sin red: ni manifiesto del motor ni catálogo.
            settings.setEngineManifest(QString());
            settings.setCatalogUrl(QString());
            settings.setLanguage(language);
            ChatSession chat;
            QQmlApplicationEngine engine;
            hexui::loadMainWindow(engine, chat, settings);
            QCOMPARE(engine.rootObjects().size(), 1);
            auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
            QObject* welcome = window->findChild<QObject*>(QStringLiteral("welcome"));
            QVERIFY(welcome);
            QVERIFY(welcome->property("visible").toBool());
            QObject* intro = window->findChild<QObject*>(QStringLiteral("welcomeIntro"));
            // La intro avanza sola; para las capturas se para en momentos fijos.
            QTRY_VERIFY(intro->property("time").toDouble() > 0.2);
            const std::pair<double, const char*> moments[] = {{1.6, "caballo"}, {3.2, "coz"}, {6.0, "ojos"}, {8.0, "hnf"}};
            for (const auto& [at, name] : moments) {
                QVERIFY(QMetaObject::invokeMethod(intro, "skip"));
                intro->setProperty("time", at);
                shot(window, QStringLiteral("bienvenida_intro_%1_%2").arg(QLatin1String(name), language));
            }
            // Saltar lleva al saludo.
            QVERIFY(QMetaObject::invokeMethod(intro, "skip"));
            QVERIFY(intro->property("done").toBool());
            QCOMPARE(textOf(window, "welcomeHello"), language == "es" ? QStringLiteral("Hola, soy Hex") : QStringLiteral("Hi, I'm Hex"));
            shot(window, QStringLiteral("bienvenida_hola_") + language);
            click(window, "welcomeStart");
            QTRY_COMPARE(welcome->property("stage").toString(), QStringLiteral("steps"));

            // 1: idioma. La historia lleva a los repositorios del motor y de Hex.
            QQuickItem* hector = painted(window->contentItem(), QStringLiteral("welcomeRepoHector"));
            QVERIFY(hector);
            QVERIFY(hector->property("text").toString().contains(QStringLiteral("GitHub")));
            QVERIFY(painted(window->contentItem(), QStringLiteral("welcomeRepoHex")));
            shot(window, QStringLiteral("bienvenida_paso1_") + language);
            click(window, "welcomeNext");
            QCOMPARE(settings.setupStep(), 1);
            // 2: aspecto.
            click(window, "welcomeTheme_light");
            QCOMPARE(settings.theme(), QStringLiteral("light"));
            click(window, "welcomeAccent_violet");
            QCOMPARE(settings.accent(), QStringLiteral("violet"));
            shot(window, QStringLiteral("bienvenida_paso2_") + language);
            click(window, "welcomeTheme_graphite");
            click(window, "welcomeNext");
            QCOMPARE(settings.setupStep(), 2);
            // 3: modelo. Sin catálogo se puede seguir y elegirlo después.
            QVERIFY(window->findChild<QObject*>(QStringLiteral("welcomeCatalogNote"))->property("visible").toBool());
            shot(window, QStringLiteral("bienvenida_paso3_") + language);
            click(window, "welcomeNext");
            QCOMPARE(settings.setupStep(), 3);
            // 4: el nombre, que es el de Personalidad.
            QObject* name = window->findChild<QObject*>(QStringLiteral("welcomeName"));
            name->setProperty("text", QStringLiteral("Ana"));
            QVERIFY(QMetaObject::invokeMethod(name, "textEdited"));
            QCOMPARE(settings.userName(), QStringLiteral("Ana"));
            shot(window, QStringLiteral("bienvenida_paso4_") + language);
            click(window, "welcomeNext");
            QTRY_VERIFY(!welcome->property("visible").toBool());
            QVERIFY(settings.setupDone());
        }
        // En el fichero queda hecha: al abrir otra vez no sale.
        hexcore::Settings again;
        again.open(file);
        QVERIFY(again.setupDone());
        QCOMPARE(again.userName(), QStringLiteral("Ana"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, again);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(!window->findChild<QObject*>(QStringLiteral("welcome"))->property("visible").toBool());
    }

    // Cerrada a medias, vuelve en el paso donde se quedó.
    void cerradaAMediasVuelveEnSuPaso() {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("settings.ini"));
        {
            hexcore::Settings settings;
            settings.open(file);
            settings.setSetupStep(2);
        }
        hexcore::Settings settings;
        settings.open(file);
        settings.setEngineManifest(QString());
        settings.setCatalogUrl(QString());
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QObject* welcome = window->findChild<QObject*>(QStringLiteral("welcome"));
        QVERIFY(welcome->property("visible").toBool());
        QCOMPARE(welcome->property("step").toInt(), 2);
    }

    // Quien ya usaba Hex (motor y modelo en los ajustes) no la ve: al abrir el
    // fichero cuenta como hecha. Una actualización no la saca.
    void quienYaTeniaHexNoLaVe() {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("settings.ini"));
        {
            QSettings ini(file, QSettings::IniFormat);
            ini.setValue(QStringLiteral("engine/runtime"), QStringLiteral(FAKE_RUNTIME));
            ini.setValue(QStringLiteral("engine/model"), QStringLiteral("modelo.hnf"));
        }
        hexcore::Settings settings;
        settings.open(file);
        QVERIFY(settings.setupDone());
        QVERIFY(QSettings(file, QSettings::IniFormat).value(QStringLiteral("setup/done")).toBool());
        // Y con motor y modelo, aunque no conste, la ventana tampoco la abre.
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(!m_settings.setupDone());
        QVERIFY(!window->findChild<QObject*>(QStringLiteral("welcome"))->property("visible").toBool());
    }

    // Desde Ajustes › Actualizaciones se vuelve a ver, y al acabar se vuelve a
    // los ajustes sin haber cambiado nada.
    void seVuelveAVerDesdeAjustes() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        window->setProperty("settingsSection", 6);
        window->setProperty("showSettings", true);
        QObject* welcome = window->findChild<QObject*>(QStringLiteral("welcome"));
        QVERIFY(!welcome->property("visible").toBool());
        click(window, "welcomeAgain");
        QVERIFY(welcome->property("visible").toBool());
        QVERIFY(welcome->property("replay").toBool());
        QCOMPARE(welcome->property("step").toInt(), 0);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject*>(QStringLiteral("welcomeIntro")), "skip"));
        click(window, "welcomeStart");
        QTRY_COMPARE(welcome->property("stage").toString(), QStringLiteral("steps"));
        for (int i = 0; i < 4; ++i)
            click(window, "welcomeNext");
        QTRY_VERIFY(!welcome->property("visible").toBool());
        QVERIFY(window->property("showSettings").toBool());
        QCOMPARE(m_settings.modelPath(), QStringLiteral("modelo.hnf"));
        QCOMPARE(m_settings.theme(), QStringLiteral("graphite"));
        QVERIFY(!m_settings.setupDone());
        QCOMPARE(m_settings.setupStep(), 0);
    }

    // Si el modelo no cabe en la tarjeta (otro programa la ocupa), la ventana
    // lo dice con lo que se puede hacer y «Reintentar» lanza el motor otra vez.
    void siLaTarjetaEstaOcupadaSeReintenta() {
        hexui::installTranslation(QLocale("es"));
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {QStringLiteral("--no-fit")});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Failed, 5000);
        QVERIFY2(textOf(window, "status").contains(QStringLiteral("tarjeta gráfica")), qPrintable(textOf(window, "status")));
        QObject* retry = window->findChild<QObject*>(QStringLiteral("retryEngine"));
        QVERIFY(retry && retry->property("visible").toBool());
        shot(window, QStringLiteral("tarjeta_ocupada"));
        // Ya libre: los ajustes no llevan --no-fit, y carga.
        QVERIFY(QMetaObject::invokeMethod(retry, "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(!retry->property("visible").toBool());
    }

    // Si Hex se cerró con el primer modelo a medias (la bienvenida ya hecha),
    // al abrirlo se retoma solo y, al acabar, pasa a ser el modelo de chat.
    void elPrimerModeloAMediasSeRetomaAlAbrir() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir dir;
        const QByteArray model(300000, 'q');
        ModelSite site;
        site.files.insert("/c/catalog.json",
                          "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"mini\", "
                          "\"name\": \"Mini 1B\", \"file\": \"mini.hnf\", \"size\": " + QByteArray::number(model.size()) +
                          ", \"sha256\": \"" + QCryptographicHash::hash(model, QCryptographicHash::Sha256).toHex() + "\"}]}");
        site.files.insert("/c/mini.hnf", model);
        const QString folder = dir.filePath(QStringLiteral("modelos"));
        QVERIFY(QDir().mkpath(folder));
        {
            QFile part(QDir(folder).filePath(QStringLiteral("mini.hnf.part")));
            QVERIFY(part.open(QIODevice::WriteOnly));
            part.write(model.left(100000));
        }
        m_settings.setModelsFolder(folder);
        m_settings.setCatalogUrl(site.url(QStringLiteral("/c/catalog.json")));
        m_settings.setEngine(m_settings.runtimePath(), QString(), 0);
        m_settings.setSetupDone(true);
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(!window->findChild<QObject*>(QStringLiteral("welcome"))->property("visible").toBool());
        QTRY_COMPARE_WITH_TIMEOUT(m_settings.modelPath(), QDir(folder).filePath(QStringLiteral("mini.hnf")), 10000);
        QVERIFY(!QFile::exists(QDir(folder).filePath(QStringLiteral("mini.hnf.part"))));
    }
};

QTEST_MAIN(MainWindowWelcomeTest)
#include "test_main_window_welcome.moc"
