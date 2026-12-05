// Los ajustes: qué se guarda, qué no, y qué avisa de un cambio.
#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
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
            QVERIFY(settings.tavilyKey().isEmpty());
            settings.setTavilyKey("  clave-de-prueba ");
        }
        Settings again;
        again.open(file);
        // Las rutas se guardan sin espacios sobrantes y con una sola forma de barra.
        QCOMPARE(again.runtimePath(), absolute("motor/helios_runtime.exe"));
        QCOMPARE(again.modelPath(), absolute("modelos/uno.hnf"));
        QCOMPARE(again.contextTokens(), 8192);
        QCOMPARE(again.tavilyKey(), QStringLiteral("clave-de-prueba"));
        QCOMPARE(again.temperature(), 0.3);
        QCOMPARE(again.thinking(), 2);
        QCOMPARE(again.language(), QStringLiteral("es"));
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
