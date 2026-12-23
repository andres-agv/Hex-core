#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/runtime_client.hpp"

using hexcore::RuntimeClient;

namespace {

QJsonArray userMessage(const QString& text) {
    return {QJsonObject{{"role", "user"}, {"content", text}}};
}

// Arranca el runtime de mentira y espera a que esté listo.
bool startReady(RuntimeClient& client, const QStringList& args = {}) {
    QSignalSpy ready(&client, &RuntimeClient::ready);
    client.start(QStringLiteral(FAKE_RUNTIME), args);
    return ready.wait(5000);
}

}

class RuntimeClientTest : public QObject {
    Q_OBJECT
private slots:
    void anunciaElModelo() {
        RuntimeClient client;
        QSignalSpy diagnostics(&client, &RuntimeClient::diagnostic);
        QVERIFY(startReady(client));
        QCOMPARE(client.state(), RuntimeClient::State::Ready);
        QCOMPARE(client.model().architecture, QStringLiteral("fake"));
        QCOMPARE(client.model().maxSeqLen, 4096);
        QVERIFY(client.model().multimodal);
        QVERIFY(client.model().chatTemplateBytes > 0);
        QVERIFY(!client.model().announcesTokens);
        // stderr llega como diagnóstico, no se mezcla con el protocolo.
        QTRY_VERIFY(!diagnostics.isEmpty());
    }

    void leeLosTokensQueAnunciaElMotor() {
        RuntimeClient client;
        QVERIFY(startReady(client, {"--bos", "<bos>"}));
        QVERIFY(client.model().announcesTokens);
        QCOMPARE(client.model().bosToken, QStringLiteral("<bos>"));
        QCOMPARE(client.model().eosToken, QStringLiteral("<eos>"));
    }

    void unTokenNuloEsVacioPeroAnunciado() {
        RuntimeClient client;
        QVERIFY(startReady(client, {"--bos", "null"}));
        QVERIFY(client.model().announcesTokens);
        QVERIFY(client.model().bosToken.isEmpty());
    }

    void leeElMuestreoDelModelo() {
        RuntimeClient client;
        QVERIFY(startReady(client, {"--sampling"}));
        QVERIFY(client.model().sampling["from_model"].toBool());
        QCOMPARE(client.model().sampling["temperature"].toDouble(), 1.0);
        QCOMPARE(client.model().sampling["no_thinking"]["temperature"].toDouble(), 0.6);
        // Un motor anterior no lo anuncia.
        RuntimeClient older;
        QVERIFY(startReady(older));
        QVERIFY(older.model().sampling.isEmpty());
    }

    void noEnviaNadaAntesDeEstarListo() {
        RuntimeClient client;
        QVERIFY(client.sendTurn(userMessage("hola")).isEmpty());
        QVERIFY(client.requestChatTemplate().isEmpty());
    }

    void devuelveLaPlantillaTalCual() {
        RuntimeClient client;
        QVERIFY(startReady(client));
        QSignalSpy received(&client, &RuntimeClient::chatTemplateReceived);
        const QString id = client.requestChatTemplate();
        QVERIFY(!id.isEmpty());
        QVERIFY(received.wait(5000));
        QCOMPARE(received.first().at(0).toString(), id);
        const QString text = received.first().at(1).toString();
        // Mismos bytes que anunció `ready`, con el salto de línea y la ñ intactos.
        QCOMPARE(int(text.toUtf8().size()), client.model().chatTemplateBytes);
        QVERIFY(text.contains('\n'));
        QVERIFY(text.endsWith(QStringLiteral("ñ")));
    }

    void avisaSiElModeloNoTraePlantilla() {
        RuntimeClient client;
        QVERIFY(startReady(client, {"--no-template"}));
        QCOMPARE(client.model().chatTemplateBytes, 0);
        QSignalSpy failures(&client, &RuntimeClient::requestFailed);
        const QString id = client.requestChatTemplate();
        QVERIFY(failures.wait(5000));
        QCOMPARE(failures.first().at(0).toString(), id);
        QCOMPARE(failures.first().at(1).toString(), QStringLiteral("no_chat_template"));
    }

    void unTurnoLlegaATrozosYTermina() {
        RuntimeClient client;
        QVERIFY(startReady(client));
        QSignalSpy started(&client, &RuntimeClient::turnStarted);
        QSignalSpy deltas(&client, &RuntimeClient::textDelta);
        QSignalSpy completed(&client, &RuntimeClient::turnCompleted);
        const QString id = client.sendTurn(userMessage("año nuevo"));
        QVERIFY(completed.wait(5000));
        QCOMPARE(started.count(), 1);
        QString joined;
        for (const auto& delta : deltas) {
            QCOMPARE(delta.at(0).toString(), id);
            joined += delta.at(1).toString();
        }
        QCOMPARE(joined, QStringLiteral("eco: año nuevo"));
        const QJsonObject event = completed.first().at(1).toJsonObject();
        QCOMPARE(event.value("visible_text").toString(), joined);
        QCOMPARE(event.value("finish_reason").toString(), QStringLiteral("eos"));
    }

    void cadaPeticionLlevaSuId() {
        RuntimeClient client;
        QVERIFY(startReady(client));
        QSignalSpy completed(&client, &RuntimeClient::turnCompleted);
        const QString a = client.sendTurn(userMessage("uno"));
        const QString b = client.sendTurn(userMessage("dos"));
        QVERIFY(a != b);
        QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 2, 5000);
        QCOMPARE(completed.at(0).at(0).toString(), a);
        QCOMPARE(completed.at(1).at(0).toString(), b);
    }

    void cancelaElTurnoActivo() {
        RuntimeClient client;
        QVERIFY(startReady(client));
        QSignalSpy started(&client, &RuntimeClient::turnStarted);
        QSignalSpy completed(&client, &RuntimeClient::turnCompleted);
        const QString id = client.sendTurn(userMessage("lento"));
        QVERIFY(started.wait(5000));
        QVERIFY(!client.cancel(id).isEmpty());
        QVERIFY(completed.wait(5000));
        QCOMPARE(completed.first().at(1).toJsonObject().value("finish_reason").toString(),
                 QStringLiteral("cancelled"));
    }

    void unaLineaQueNoEsJsonNoRompeNada() {
        RuntimeClient client;
        QSignalSpy diagnostics(&client, &RuntimeClient::diagnostic);
        QVERIFY(startReady(client, {"--noise"}));
        bool reported = false;
        for (const auto& line : diagnostics)
            reported = reported || line.at(0).toString().contains(QStringLiteral("no es JSON"));
        QVERIFY(reported);
    }

    // Apagar no espera a que el motor acabe lo que tenga entre manos: la
    // despedida lleva `immediate`, tanto al pedirlo como al destruir el cliente.
    void laDespedidaEsInmediata() {
        QTemporaryDir dir;
        const auto said = [&](const QString& name) {
            QFile file(dir.filePath(name));
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        {
            RuntimeClient client;
            QVERIFY(startReady(client, {"--shutdown-log", dir.filePath("pedida")}));
            QSignalSpy stopped(&client, &RuntimeClient::stopped);
            client.shutdown();
            QVERIFY(stopped.wait(5000));
        }
        QVERIFY2(said("pedida").contains("\"immediate\":true"), said("pedida").constData());
        {
            RuntimeClient client;
            QVERIFY(startReady(client, {"--shutdown-log", dir.filePath("al-destruir")}));
        }
        QVERIFY2(said("al-destruir").contains("\"immediate\":true"), said("al-destruir").constData());
    }

    void fallaSiElProcesoNoExiste() {
        RuntimeClient client;
        QSignalSpy failed(&client, &RuntimeClient::failed);
        client.start(QStringLiteral("no-existe-este-runtime"), {});
        // En Windows el fallo llega dentro del propio start(); en Linux, después.
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 5000);
        QCOMPARE(client.state(), RuntimeClient::State::Failed);
    }

    // Un motor instalado sin permiso de ejecución (Hex 0.5.3 en Linux) arranca
    // igual: se le pone el permiso antes de lanzarlo.
    void sinPermisoDeEjecucionArrancaIgual() {
        QTemporaryDir dir;
        const QString copy = dir.filePath(QFileInfo(QStringLiteral(FAKE_RUNTIME)).fileName());
        QVERIFY(QFile::copy(QStringLiteral(FAKE_RUNTIME), copy));
        QVERIFY(QFile::setPermissions(copy, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
#if !defined(Q_OS_WIN)
        QVERIFY(!QFileInfo(copy).isExecutable());
#endif
        RuntimeClient client;
        QSignalSpy ready(&client, &RuntimeClient::ready);
        client.start(copy, {});
        QVERIFY(ready.wait(5000));
        QVERIFY(QFileInfo(copy).isExecutable());
    }

    void fallaSiMuereAntesDeEstarListo() {
        RuntimeClient client;
        QSignalSpy failed(&client, &RuntimeClient::failed);
        QSignalSpy ready(&client, &RuntimeClient::ready);
        client.start(QStringLiteral(FAKE_RUNTIME), {"--die"});
        QVERIFY(failed.wait(5000));
        QCOMPARE(ready.count(), 0);
        QCOMPARE(client.state(), RuntimeClient::State::Failed);
    }

    // Si el motor dice por qué no carga el modelo, el fallo lo cuenta. Que no
    // quepa en la tarjeta se dice con lo que se puede hacer (cerrar lo que la
    // ocupa y reintentar), no con las cifras del motor.
    void cuentaPorQueNoCargaElModelo() {
        RuntimeClient client;
        QSignalSpy failed(&client, &RuntimeClient::failed);
        client.start(QStringLiteral(FAKE_RUNTIME), {"--no-fit"});
        QVERIFY(failed.wait(5000));
        const QString why = failed.first().first().toString();
        QVERIFY2(why.startsWith(QStringLiteral("The graphics card has no room for this model.")), qPrintable(why));
        QVERIFY(why.contains(QStringLiteral("Retry")));
        // Otro arranque empieza sin el motivo del anterior.
        client.start(QStringLiteral(FAKE_RUNTIME), {"--die"});
        QVERIFY(failed.wait(5000));
        QVERIFY(failed.last().first().toString().startsWith(QStringLiteral("The engine exited before it was ready")));
    }

    // Una imagen llega como una línea que dice cuántos bytes vienen detrás. Lo
    // que dice el motor (el de otro equipo puede no ser Hex) no se cree sin
    // más: si no cuadra con la imagen que anuncia, se corta en vez de apartar
    // esa memoria y quedarse esperando.
    void noSeCreeUnaImagenDeTamanoImposible() {
        RuntimeClient client;
        QVERIFY(startReady(client, {"--model", "flux2-prueba.hnf"}));
        QSignalSpy images(&client, &RuntimeClient::imageReceived);
        QSignalSpy failed(&client, &RuntimeClient::failed);
        client.requestImage({{"prompt", "un zorro"}, {"width", 256}, {"height", 256}});
        QVERIFY(images.wait(5000));
        QCOMPARE(images.first().at(2).toByteArray().size(), 256 * 256 * 3);
        QCOMPARE(failed.count(), 0);

        client.requestImage({{"prompt", "un zorro enorme"}, {"width", 256}, {"height", 256}});
        QVERIFY(failed.wait(5000));
        QVERIFY2(failed.first().first().toString().contains(QStringLiteral("impossible size")),
                 qPrintable(failed.first().first().toString()));
        QCOMPARE(client.state(), RuntimeClient::State::Failed);
        QCOMPARE(images.count(), 1);
    }

    void rechazaOtroProtocolo() {
        RuntimeClient client;
        QSignalSpy failed(&client, &RuntimeClient::failed);
        QSignalSpy ready(&client, &RuntimeClient::ready);
        client.start(QStringLiteral(FAKE_RUNTIME), {"--protocol", "3"});
        QVERIFY(failed.wait(5000));
        QCOMPARE(ready.count(), 0);
    }

    void cierraOrdenadamente() {
        RuntimeClient client;
        QVERIFY(startReady(client));
        QSignalSpy stopped(&client, &RuntimeClient::stopped);
        client.shutdown();
        QVERIFY(stopped.wait(5000));
        QCOMPARE(client.state(), RuntimeClient::State::Stopped);
        QVERIFY(client.sendTurn(userMessage("hola")).isEmpty());
    }
};

QTEST_GUILESS_MAIN(RuntimeClientTest)
#include "test_runtime_client.moc"
