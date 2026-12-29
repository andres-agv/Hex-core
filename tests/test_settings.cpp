// Los ajustes: qué se guarda, qué no, y qué avisa de un cambio.
#include <QFile>
#include <QRegularExpression>
#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QSettings>
#include <QFile>
#include <QTest>

#include "hexcore/settings.hpp"

using hexcore::Settings;

// Una ruta absoluta en este sistema: las pruebas corren en Windows y en Linux.
static QString absolute(const QString& rest) {
#ifdef Q_OS_WIN
    return QStringLiteral("C:/") + rest;
#else
    return QStringLiteral("/") + rest;
#endif
}

class SettingsTest : public QObject {
    Q_OBJECT
private slots:
    // Los temas y los acentos de `Settings` son los que la ventana y la página
    // del móvil saben pintar y enseñan para elegir: ni uno más ni uno menos.
    void losTemasSonLosMismosEnTodasPartes() {
        const auto read = [](const char* file) {
            QFile source(QStringLiteral(HEX_SOURCE_DIR "/") + QLatin1String(file));
            return source.open(QIODevice::ReadOnly) ? QString::fromUtf8(source.readAll()) : QString();
        };
        // Lo que hay entre `from` y la primera línea que cierra ese bloque.
        const auto block = [](const QString& text, const QString& from, const QString& end) {
            const qsizetype at = text.indexOf(from);
            return at < 0 ? QString() : text.mid(at, text.indexOf(end, at) - at);
        };
        // Las claves de un objeto (`  mint: {`) o los ids de una lista (`{ id: "mint"`).
        const auto found = [](const QString& text, const QString& pattern) {
            QStringList ids;
            auto it = QRegularExpression(pattern, QRegularExpression::MultilineOption).globalMatch(text);
            while (it.hasNext())
                ids.append(it.next().captured(1));
            return ids;
        };
        const QString window = read("app/Theme.qml"), phone = read("core/remote/phone-agent.js"),
                      words = read("core/remote/phone-text.js");
        QVERIFY(!window.isEmpty() && !phone.isEmpty() && !words.isEmpty());
        const QStringList themes = Settings::themes(), accents = Settings::accents();
        const QString key = QStringLiteral("^\\s+(\\w+): \\{\\s*$"), id = QStringLiteral("\\{ id: \"(\\w+)\"");
        QCOMPARE(found(block(window, "property var palettes:", "\n    })"), key), themes);
        QCOMPARE(found(block(window, "property var themeChoices:", "\n    ]"), id), themes);
        QCOMPARE(found(block(window, "property var accents:", "\n    })"), QStringLiteral("^        (\\w+): \\{\\s*$")), accents);
        QCOMPARE(found(block(window, "property var accentChoices:", "\n    ]"), id), accents);
        QCOMPARE(found(block(phone, "const PALETTES = {", "\n};"), QStringLiteral("^  (\\w+): \\{")), themes);
        QCOMPARE(found(block(phone, "const ACCENTS = {", "\n};"), QStringLiteral("^  (\\w+): \\{")), accents);
        // Y en el móvil cada tema tiene su nombre, en los dos idiomas.
        for (const QString& theme : themes)
            QCOMPARE(words.count(QStringLiteral("theme%1%2:").arg(theme.at(0).toUpper()).arg(theme.mid(1))), 2);
    }

    void sinNadaElegidoNoEstaConfigurado() {
        Settings settings;
        QVERIFY(!settings.configured());
        QCOMPARE(settings.contextTokens(), 0);
        QVERIFY(settings.temperature() < 0);
        QVERIFY(settings.language().isEmpty());
        QCOMPARE(settings.engineArguments(), (QStringList{"--ctx", "auto"}));
        settings.setEngine("motor", "", 0);
        QVERIFY(!settings.configured());
        settings.setEngine("motor", "modelo.hnf", 4096);
        QVERIFY(settings.configured());
        QCOMPARE(settings.engineArguments(), (QStringList{"--ctx", "4096"}));
    }

    void seGuardanYSeVuelvenALeer() {
        QTemporaryDir dir;
        const QString file = dir.filePath("settings.ini");
        {
            Settings settings;
            settings.open(file);
            QVERIFY(!settings.configured());
            settings.setEngine("  " + QDir::toNativeSeparators(absolute("motor/helios_runtime.exe")) + " ",
                               absolute("modelos/uno.hnf"), 8192);
            settings.setTemperature(0.3);
            settings.setThinking(2);
            settings.setLanguage("es");
            QCOMPARE(settings.theme(), QStringLiteral("graphite"));
            settings.setTheme("otro");
            QCOMPARE(settings.theme(), QStringLiteral("graphite"));
            settings.setTheme("light");
            QCOMPARE(settings.accent(), QStringLiteral("mint"));
            settings.setAccent("fucsia");
            QCOMPARE(settings.accent(), QStringLiteral("mint"));
            settings.setAccent("violet");
            QCOMPARE(settings.searchEngine(), QStringLiteral("duckduckgo"));
            // La web, permitida de entrada.
            QVERIFY(settings.webAllowed());
            settings.setWebAllowed(false);
            // Las herramientas del agente: sin elegir hasta que se toca.
            QVERIFY(!settings.agentToolsChosen());
            settings.setAgentTools({"disk_explore", "trash"});
            QCOMPARE(settings.setSearchCredential("brave", "  BSAclave-de-prueba "), QString());
            settings.setSearchEngine("brave");
        }
        Settings again;
        again.open(file);
        // Las rutas se guardan sin espacios sobrantes y con una sola forma de barra.
        QCOMPARE(again.runtimePath(), absolute("motor/helios_runtime.exe"));
        QCOMPARE(again.modelPath(), absolute("modelos/uno.hnf"));
        QCOMPARE(again.contextTokens(), 8192);
        QCOMPARE(again.searchEngine(), QStringLiteral("brave"));
        QVERIFY(!again.webAllowed());
        QVERIFY(again.agentToolsChosen());
        QCOMPARE(again.agentTools(), (QStringList{"disk_explore", "trash"}));
        // Apagarlas todas también es una elección, y se recuerda.
        again.setAgentTools({});
        {
            Settings empty;
            empty.open(file);
            QVERIFY(empty.agentToolsChosen() && empty.agentTools().isEmpty());
        }
        // Cerrar programas colgaba del disco; ahora de abrirlos, que se añade.
        again.setAgentTools({"disk_explore", "close_programs", "files"});
        {
            Settings older;
            older.open(file);
            QCOMPARE(older.agentTools(), (QStringList{"disk_explore", "close_programs", "files", "open_programs"}));
        }
        // Los observadores cuelgan de los comandos: quien los usaba con un Hex
        // que no los tenía los encuentra puestos; quien los quitó, no.
        again.setAgentTools({"run_command"});
        {
            Settings knows;
            knows.open(file);
            QCOMPARE(knows.agentTools(), QStringList{"run_command"});
        }
        QSettings(file, QSettings::IniFormat).remove("agent/knows_watchers");
        {
            Settings older;
            older.open(file);
            QCOMPARE(older.agentTools(), (QStringList{"run_command", "watchers"}));
        }
        again.setAgentTools({});
        QCOMPARE(again.searchCredential("brave"), QStringLiteral("BSAclave-de-prueba"));
        // La clave no está en el fichero de ajustes, sino en el suyo.
        QFile ini(file);
        QVERIFY(ini.open(QIODevice::ReadOnly));
        QVERIFY(!ini.readAll().contains("BSAclave"));
        QVERIFY(QFile::exists(dir.filePath("search-keys.ini")));
        QCOMPARE(again.temperature(), 0.3);
        QCOMPARE(again.thinking(), 2);
        QCOMPARE(again.language(), QStringLiteral("es"));
        QCOMPARE(again.theme(), QStringLiteral("light"));
        QCOMPARE(again.accent(), QStringLiteral("violet"));
    }

    // Cada buscador con lo suyo: lo que no tiene forma de clave (o de dirección)
    // no se guarda y se dice por qué; sin lo que necesita, se busca en DuckDuckGo.
    void losBuscadores() {
        Settings settings;
        QSignalSpy changed(&settings, &Settings::searchChanged);
        settings.setSearchEngine("tavily");
        QCOMPARE(settings.searchEngine(), QStringLiteral("tavily"));
        QCOMPARE(settings.activeSearchEngine(), QStringLiteral("duckduckgo"));
        settings.setSearchEngine("otro");
        QCOMPARE(settings.searchEngine(), QStringLiteral("tavily"));

        QVERIFY(settings.setSearchCredential("tavily", "corta").contains("8"));
        QVERIFY(settings.setSearchCredential("tavily", "con espacios dentro").contains("8"));
        QVERIFY(settings.setSearchCredential("tavily", "abcdefghijkl").contains("tvly-"));
        QVERIFY(!settings.hasSearchCredential("tavily"));
        QCOMPARE(settings.setSearchCredential("tavily", "tvly-abcdefgh1234"), QString());
        QCOMPARE(settings.activeSearchEngine(), QStringLiteral("tavily"));
        QCOMPARE(settings.searchCredentialHint("tavily"), QStringLiteral("…1234"));

        QVERIFY(!settings.setSearchCredential("searxng", "searx.example.org").isEmpty());
        QCOMPARE(settings.setSearchCredential("searxng", "http://192.168.1.20:8888"), QString());
        QCOMPARE(settings.searchCredentialHint("searxng"), QStringLiteral("http://192.168.1.20:8888"));

        // Quitar la clave vuelve a DuckDuckGo.
        QCOMPARE(settings.setSearchCredential("tavily", ""), QString());
        QCOMPARE(settings.activeSearchEngine(), QStringLiteral("duckduckgo"));
        QVERIFY(changed.count() >= 4);

        // Probar sin nada guardado lo dice sin salir a la red.
        QSignalSpy asked(&settings, &Settings::searchTestRequested);
        QSignalSpy tested(&settings, &Settings::searchTested);
        settings.testSearch("tavily");
        QCOMPARE(asked.count(), 0);
        QCOMPARE(tested.count(), 1);
        settings.testSearch("searxng");
        QCOMPARE(asked.count(), 1);
        QCOMPARE(asked.first().at(1).toString(), QStringLiteral("http://192.168.1.20:8888"));
    }

    // La clave de Tavily que estaba en los ajustes pasa a su fichero y se sigue
    // buscando con Tavily.
    void laClaveViejaDeTavilySeMuda() {
        QTemporaryDir dir;
        const QString file = dir.filePath("settings.ini");
        {
            QSettings old(file, QSettings::IniFormat);
            old.setValue("web/tavily_key", "tvly-vieja1234");
        }
        Settings settings;
        settings.open(file);
        QCOMPARE(settings.searchEngine(), QStringLiteral("tavily"));
        QCOMPARE(settings.activeSearchEngine(), QStringLiteral("tavily"));
        QCOMPARE(settings.searchCredential("tavily"), QStringLiteral("tvly-vieja1234"));
        QSettings after(file, QSettings::IniFormat);
        QVERIFY(!after.contains("web/tavily_key"));
    }

    // Lo que se da por línea de comandos vale para esa ejecución y no se guarda,
    // salvo que la persona lo acepte después en la pantalla de ajustes.
    void loDeEstaEjecucionNoSeGuarda() {
        QTemporaryDir dir;
        const QString file = dir.filePath("settings.ini");
        {
            Settings settings;
            settings.open(file);
            settings.setEngine("motor", "guardado.hnf", 0);
            settings.overrideEngine("motor", "de-paso.hnf", 2048);
            QCOMPARE(settings.modelPath(), QStringLiteral("de-paso.hnf"));
        }
        {
            Settings settings;
            settings.open(file);
            QCOMPARE(settings.modelPath(), QStringLiteral("guardado.hnf"));
            QCOMPARE(settings.contextTokens(), 0);
            settings.overrideEngine("motor", "de-paso.hnf", 2048);
            // Aceptarlo tal cual en ajustes no recarga nada, pero lo guarda.
            QSignalSpy changed(&settings, &Settings::engineChanged);
            settings.setEngine("motor", "de-paso.hnf", 2048);
            QCOMPARE(changed.count(), 0);
        }
        Settings settings;
        settings.open(file);
        QCOMPARE(settings.modelPath(), QStringLiteral("de-paso.hnf"));
        QCOMPARE(settings.contextTokens(), 2048);
    }

    void soloAvisaDeLoQueCambia() {
        Settings settings;
        QSignalSpy engine(&settings, &Settings::engineChanged);
        QSignalSpy temperature(&settings, &Settings::temperatureChanged);
        QSignalSpy language(&settings, &Settings::languageChanged);
        settings.setEngine("motor", "modelo.hnf", 0);
        settings.setEngine("motor", "modelo.hnf", 0);
        QCOMPARE(engine.count(), 1);
        settings.setEngine("motor", "modelo.hnf", 4096);
        QCOMPARE(engine.count(), 2);
        settings.setTemperature(0.5);
        settings.setTemperature(0.5);
        QCOMPARE(temperature.count(), 1);
        settings.setLanguage("en");
        settings.setLanguage("en");
        QCOMPARE(language.count(), 1);
        QCOMPARE(engine.count(), 2);
    }

    // El nivel de pensar va de 0 a 3 y solo avisa cuando cambia.
    void elNivelDePensarTieneRango() {
        Settings settings;
        QCOMPARE(settings.thinking(), 0);
        QSignalSpy changed(&settings, &Settings::thinkingChanged);
        settings.setThinking(8);
        QCOMPARE(settings.thinking(), 3);
        settings.setThinking(3);
        settings.setThinking(-1);
        QCOMPARE(settings.thinking(), 0);
        QCOMPARE(changed.count(), 2);
    }

    // Soltar el modelo: 10 minutos de entrada; solo valen 0, 5, 10, 30 y 60, y se guarda.
    void soltarElModelo() {
        QTemporaryDir dir;
        const QString file = dir.filePath("settings.ini");
        {
            Settings settings;
            settings.open(file);
            QCOMPARE(settings.unloadMinutes(), 10);
            QSignalSpy changed(&settings, &Settings::unloadMinutesChanged);
            settings.setUnloadMinutes(7);
            settings.setUnloadMinutes(-1);
            settings.setUnloadMinutes(10);
            QCOMPARE(changed.count(), 0);
            settings.setUnloadMinutes(0);
            QCOMPARE(settings.unloadMinutes(), 0);
            QCOMPARE(changed.count(), 1);
        }
        Settings again;
        again.open(file);
        QCOMPARE(again.unloadMinutes(), 0);
        // Un valor que no es de los que se eligen vuelve al de entrada.
        QSettings(file, QSettings::IniFormat).setValue("engine/unload_minutes", 17);
        Settings odd;
        odd.open(file);
        QCOMPARE(odd.unloadMinutes(), 10);
    }

    // Los expertos en la CPU: apagado de entrada, y se guarda.
    void losExpertosEnLaCpuSeGuardan() {
        QTemporaryDir dir;
        const QString file = dir.filePath("settings.ini");
        {
            Settings settings;
            settings.open(file);
            QVERIFY(!settings.expertsOnCpu());
            QSignalSpy changed(&settings, &Settings::expertsOnCpuChanged);
            settings.setExpertsOnCpu(true);
            settings.setExpertsOnCpu(true);
            QCOMPARE(changed.count(), 1);
        }
        Settings again;
        again.open(file);
        QVERIFY(again.expertsOnCpu());
    }

    // Una temperatura fuera de rango o ilegible deja la del motor.
    void laTemperaturaTieneRango() {
        Settings settings;
        settings.setTemperature(1.5);
        QCOMPARE(settings.temperature(), 1.5);
        settings.setTemperature(7);
        QVERIFY(settings.temperature() < 0);
        settings.setTemperature(0);
        QCOMPARE(settings.temperature(), 0.0);
        settings.setTemperature(qQNaN());
        QVERIFY(settings.temperature() < 0);
    }

    void laRutaDeUnDialogo() {
        QCOMPARE(Settings::localPath(QUrl::fromLocalFile(absolute("modelos/uno.hnf"))), absolute("modelos/uno.hnf"));
    }
};

QTEST_GUILESS_MAIN(SettingsTest)
#include "test_settings.moc"
