#include <QSignalSpy>
#include <QTest>

#include "hexcore/engine_host.hpp"

using hexcore::EngineHost;

namespace {

const QString kRuntime = QStringLiteral(FAKE_RUNTIME);

// Lanza el runtime de mentira y espera a que esté listo.
bool launchReady(EngineHost& engine, const QStringList& args = {}, const QString& model = QStringLiteral("uno.hnf")) {
    QSignalSpy ready(&engine, &EngineHost::ready);
    engine.launch(kRuntime, model, args);
    return ready.wait(5000);
}

}

class EngineHostTest : public QObject {
    Q_OBJECT
private slots:
    void alLanzarAvisaYQuedaListo() {
        EngineHost engine;
        QSignalSpy launching(&engine, &EngineHost::launching);
        QVERIFY(launchReady(engine, {"--bos", "<bos>"}));
        QCOMPARE(launching.size(), 1);
        QVERIFY(engine.running());
        QCOMPARE(engine.modelPath(), QStringLiteral("uno.hnf"));
        QCOMPARE(engine.runtimePath(), kRuntime);
        QVERIFY2(engine.usesTemplate(), qPrintable(engine.templateNote()));
        QVERIFY(engine.chatTemplate().isValid());
    }

    // Sin los tokens de la plantilla (un motor anterior) o sin plantilla en el
    // HNF, queda listo igual y dice por qué no se formatea aquí.
    void sinPlantillaQuedaListoYDicePorQue() {
        EngineHost engine;
        QVERIFY(launchReady(engine));
        QVERIFY(!engine.usesTemplate());
        QVERIFY(!engine.templateNote().isEmpty());
        EngineHost other;
        QVERIFY(launchReady(other, {"--bos", "<bos>", "--no-template"}));
        QVERIFY(!other.usesTemplate());
        QVERIFY(other.templateNote().contains(QStringLiteral("no trae plantilla")));
    }

    void soltarLoDuermeYDespertarLoVuelveACargar() {
        EngineHost engine;
        QVERIFY(launchReady(engine, {"--bos", "<bos>"}));
        QSignalSpy failed(&engine, &EngineHost::failed);
        QSignalSpy stopped(&engine, &EngineHost::stopped);
        QSignalSpy asleep(&engine, &EngineHost::asleepChanged);
        QVERIFY(engine.canUnload());
        engine.unload();
        QVERIFY(engine.unloading());
        QVERIFY(!engine.canUnload());
        QVERIFY(asleep.wait(5000));
        QVERIFY(engine.asleep());
        QVERIFY(!engine.unloading());
        QVERIFY(!engine.running());
        // Cerrarlo a propósito no es un fallo ni una parada inesperada.
        QCOMPARE(failed.size(), 0);
        QCOMPARE(stopped.size(), 0);

        QSignalSpy ready(&engine, &EngineHost::ready);
        engine.wake();
        QVERIFY(!engine.asleep());
        QVERIFY(ready.wait(5000));
        QVERIFY(engine.usesTemplate());
        QCOMPARE(engine.modelPath(), QStringLiteral("uno.hnf"));
        QCOMPARE(engine.arguments(), (QStringList{"--bos", "<bos>"}));
    }

    // Hace falta otra vez mientras aún se cierra: no llega a dormirse.
    void despertarMientrasSeCierraLoVuelveACargarAlTerminar() {
        EngineHost engine;
        QVERIFY(launchReady(engine, {"--bos", "<bos>"}));
        QSignalSpy asleep(&engine, &EngineHost::asleepChanged);
        QSignalSpy ready(&engine, &EngineHost::ready);
        engine.unload();
        engine.wake();
        QVERIFY(ready.wait(5000));
        QCOMPARE(asleep.size(), 0);
        QVERIFY(!engine.asleep());
        QVERIFY(engine.running());
    }

    void reiniciarLanzaElNuevoCuandoElAnteriorSeHaCerrado() {
        EngineHost engine;
        QVERIFY(launchReady(engine, {"--bos", "<bos>"}));
        QSignalSpy launching(&engine, &EngineHost::launching);
        QSignalSpy ready(&engine, &EngineHost::ready);
        QSignalSpy failed(&engine, &EngineHost::failed);
        QSignalSpy stopped(&engine, &EngineHost::stopped);
        engine.restart(kRuntime, QStringLiteral("dos.hnf"), {"--bos", "<s>"});
        // Aún no: el anterior sigue cerrándose.
        QCOMPARE(launching.size(), 0);
        QCOMPARE(engine.modelPath(), QStringLiteral("uno.hnf"));
        QVERIFY(ready.wait(5000));
        QCOMPARE(launching.size(), 1);
        QCOMPARE(engine.modelPath(), QStringLiteral("dos.hnf"));
        QCOMPARE(engine.model().bosToken, QStringLiteral("<s>"));
        QCOMPARE(failed.size(), 0);
        QCOMPARE(stopped.size(), 0);
    }

    void reiniciarDormidoLanzaYa() {
        EngineHost engine;
        QVERIFY(launchReady(engine, {"--bos", "<bos>"}));
        QSignalSpy asleep(&engine, &EngineHost::asleepChanged);
        engine.unload();
        QVERIFY(asleep.wait(5000));
        QSignalSpy launching(&engine, &EngineHost::launching);
        QSignalSpy ready(&engine, &EngineHost::ready);
        engine.restart(kRuntime, QStringLiteral("dos.hnf"), {"--bos", "<bos>"});
        QCOMPARE(launching.size(), 1);
        QVERIFY(!engine.asleep());
        QVERIFY(ready.wait(5000));
        QCOMPARE(engine.modelPath(), QStringLiteral("dos.hnf"));
    }

    // Dejar sitio a otro modelo: avisa cuando lo ha dejado y no vuelve solo.
    void dejarSitioAvisaCuandoLoHaDejado() {
        EngineHost engine;
        QVERIFY(launchReady(engine, {"--bos", "<bos>"}));
        QSignalSpy released(&engine, &EngineHost::released);
        QSignalSpy failed(&engine, &EngineHost::failed);
        QSignalSpy stopped(&engine, &EngineHost::stopped);
        QSignalSpy asleep(&engine, &EngineHost::asleepChanged);
        engine.release();
        QCOMPARE(released.size(), 0);
        QVERIFY(released.wait(5000));
        QVERIFY(!engine.running());
        QCOMPARE(failed.size(), 0);
        QCOMPARE(stopped.size(), 0);
        QCOMPARE(asleep.size(), 0);
        // Sin motor en marcha, el sitio ya está.
        engine.release();
        QCOMPARE(released.size(), 2);

        QSignalSpy ready(&engine, &EngineHost::ready);
        engine.relaunch();
        QVERIFY(ready.wait(5000));
        QCOMPARE(engine.modelPath(), QStringLiteral("uno.hnf"));
    }

    void unMotorQueNoArrancaEsUnFallo() {
        EngineHost engine;
        QSignalSpy failed(&engine, &EngineHost::failed);
        QSignalSpy ready(&engine, &EngineHost::ready);
        engine.launch(kRuntime, QStringLiteral("uno.hnf"), {"--die"});
        QVERIFY(failed.wait(5000));
        QCOMPARE(ready.size(), 0);
        QVERIFY(!failed.first().first().toString().isEmpty());
    }
};

QTEST_GUILESS_MAIN(EngineHostTest)
#include "test_engine_host.moc"
