// Lo que recibe el móvil mientras el modelo escribe (solo lo que cambia) y cómo la
// página lo junta y lo ordena: se prueba con sus propios scripts, sin navegador.
#include <QFile>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "chat_session_fixture.hpp"
#include "hexcore/message_model.hpp"
#include "hexcore/remote/remote_server.hpp"
#include "remote_peer.hpp"

using namespace hexcore;

namespace {

QString script(const char* name) {
    QFile file(QStringLiteral(HEX_SOURCE_DIR "/core/remote/") + QLatin1String(name));
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

// El trozo de un script que es la función `name` (acaba en la primera «}» sin sangrar).
QString function(const QString& code, const QString& name) {
    const qsizetype at = code.indexOf(QStringLiteral("function %1(").arg(name));
    QString text = code.mid(at);
    text.remove(QLatin1Char('\r'));
    return at < 0 ? QString() : text.left(text.indexOf(QLatin1String("\n}\n")) + 3);
}

QVariantMap command(const QString& text, int at, int seq) {
    return {{QStringLiteral("command"), text}, {QStringLiteral("output"), QString(5000, QLatin1Char('x'))},
            {QStringLiteral("at"), at}, {QStringLiteral("seq"), seq}};
}

// Todos los eventos `name` de un flujo, en orden.
QJsonArray events(const QByteArray& stream, const QByteArray& name) {
    QJsonArray all;
    for (qsizetype at = 0; (at = stream.indexOf("event: " + name + "\n", at)) >= 0; ++at) {
        const qsizetype data = stream.indexOf("data: ", at), end = stream.indexOf('\n', data);
        if (end < 0)
            break;
        all.append(QJsonDocument::fromJson(stream.mid(data + 6, end - data - 6)).object());
    }
    return all;
}

}

class RemoteStreamTest : public QObject {
    Q_OBJECT
private slots:
    // Una respuesta con comandos que sigue creciendo: a la página le llega solo el
    // texto nuevo, y al juntarlo tiene el mismo mensaje que quien lo recibe entero.
    void soloViajaLoQueCambia() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVariantList commands;
        for (int i = 0; i < 10; ++i)
            commands.append(command(QStringLiteral("orden %1").arg(i), 4, i));
        chat.messages()->setCommands(1, commands);
        RemoteServer server(&chat, nullptr);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        server.setLanEnabled(true);
        const int port = server.port();
        const QByteArray key = server.pairedDevices().join(QStringLiteral("Pixel")).toUtf8();
        Peer page(port), older(port);
        QVERIFY(page.send("GET", "/api/events?patches=1", key));
        const QByteArray first = page.read("event: snapshot");
        QVERIFY(older.send("GET", "/api/events", key));
        QVERIFY(older.read("event: snapshot").contains("event: snapshot"));
        page.drain();
        const qsizetype before = page.drain().size();

        const QStringList texts{QStringLiteral("Voy "), QStringLiteral("Voy a mirar 😀"), QStringLiteral("Voy a mirar 😁 y luego"),
                                QStringLiteral("Voy a mirar 😁 y luego sigo."), QStringLiteral("Otra")};
        for (const QString& text : texts) {
            chat.messages()->setText(1, text);
            QTest::qWait(120);
        }
        // Lo mismo otra vez: no hay nada que contar.
        chat.messages()->setText(1, texts.last());
        QTest::qWait(120);
        const QByteArray all = page.drain();
        const QJsonArray patches = events(all, "patch");
        QCOMPARE(patches.size(), texts.size());
        QVERIFY(!all.contains("event: message\n"));
        QVERIFY2(all.size() - before < 2000, qPrintable(QString::number(all.size() - before)));

        // La página, con su propia función.
        QJSEngine engine;
        QVERIFY(!engine.evaluate(function(script("phone.js"), QStringLiteral("patched"))).isError());
        const QJsonObject start = lastEvent(all, "snapshot").value(QLatin1String("messages")).toArray().at(1).toObject();
        QCOMPARE(start.value(QLatin1String("commands")).toArray().size(), 10);
        engine.globalObject().setProperty(QStringLiteral("m"), engine.toScriptValue(start));
        for (int i = 0; i < patches.size(); ++i) {
            engine.globalObject().setProperty(QStringLiteral("change"), engine.toScriptValue(patches.at(i).toObject()));
            QCOMPARE(engine.evaluate(QStringLiteral("m = patched(m, change); m.text")).toString(), texts.at(i));
        }
        const QJsonObject whole = lastEvent(older.drain(), "message").value(QLatin1String("message")).toObject();
        const QString joined = engine.evaluate(QStringLiteral("JSON.stringify(m)")).toString();
        QCOMPARE(QJsonDocument::fromJson(joined.toUtf8()).object(), whole);
        // Un cambio sobre un texto que la página no tiene no se inventa: pide todo otra vez.
        QVERIFY(engine.evaluate(QStringLiteral("patched({text: 'a'}, {grow: {text: {from: 5, add: 'b'}}})")).isNull());
    }

    // De un fichero del equipo la página sabe si puede enseñarlo, no dónde está.
    void deUnArchivoDelAgente() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const auto file = [](const QString& name, double size) {
            return QVariantMap{{"name", name}, {"url", "file:///secreta/" + name}, {"path", "/secreta/" + name},
                               {"local", true}, {"size", size}, {"said", 3}, {"seq", 1}};
        };
        chat.messages()->setFiles(1, {file(QStringLiteral("juego.py"), 100), file(QStringLiteral("plano.pdf"), 100),
                                      file(QStringLiteral("enorme.log"), 9e6)});
        RemoteServer server(&chat, nullptr);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        server.setLanEnabled(true);
        Peer page(server.port());
        QVERIFY(page.send("GET", "/api/events?patches=1", server.pairedDevices().join(QStringLiteral("Pixel")).toUtf8()));
        page.read("event: snapshot");
        const QByteArray all = page.drain();
        QVERIFY(!all.contains("secreta"));
        const QJsonArray files = lastEvent(all, "snapshot").value(QLatin1String("messages")).toArray().at(1).toObject()
                                     .value(QLatin1String("files")).toArray();
        QCOMPARE(files.size(), 3);
        const QJsonObject code = files.at(0).toObject();
        QVERIFY(code.value(QLatin1String("text")).toBool());
        QCOMPARE(code.value(QLatin1String("language")).toString(), QStringLiteral("python"));
        QCOMPARE(code.value(QLatin1String("said")).toInt(), 3);
        QVERIFY(code.value(QLatin1String("id")) != files.at(1).toObject().value(QLatin1String("id")));
        QVERIFY(!files.at(1).toObject().value(QLatin1String("text")).toBool());
        QVERIFY(!files.at(2).toObject().value(QLatin1String("text")).toBool());
    }

    // Texto, comando, texto, comando y archivo, y lo que queda por decir: como en la ventana.
    void cadaComandoTrasLoQueDijo() {
        QJSEngine engine;
        QVERIFY(!engine.evaluate(script("phone-steps.js")).isError());
        const auto layout = [&](const QString& message) {
            const QJSValue made = engine.evaluate(QStringLiteral(
                "(() => { const l = layoutOf(%1); return [l.steps.map(s => [s.text, s.commands.map(c => c.command.id).join('+'),"
                "s.files.map(f => f.file.id).join('+')].join('/')).join(' | '), l.lead, l.from, l.filesInline].join(' # '); })()")
                .arg(message));
            return made.toString();
        };
        QCOMPARE(layout(QStringLiteral("{text: 'Uno.Dos.Fin', commands: [{id: 'a', at: 4, seq: 0}, {id: 'b', at: 8, seq: 1}],"
                                       " files: [{id: 'f', said: 8, seq: 2}]}")),
                 QStringLiteral("Uno./a/ | Dos./b/f # 0 # 8 # false"));
        // Dos seguidos sin decir nada entre medias: cada uno abre su tramo.
        QCOMPARE(layout(QStringLiteral("{text: 'Uno.', commands: [{id: 'a', at: 4}, {id: 'b', at: 4}]}")),
                 QStringLiteral("Uno./a/ | /b/ # 0 # 4 # false"));
        // Los de antes, que no saben dónde iban, al principio; sin comandos, nada cambia.
        QCOMPARE(layout(QStringLiteral("{text: 'Uno.', commands: [{id: 'a'}]}")), QStringLiteral("/a/ # 0 # 0 # false"));
        QCOMPARE(layout(QStringLiteral("{text: 'Uno.Dos', files: [{id: 'f', said: 4}]}")), QStringLiteral(" # 4 # 4 # true"));
        QCOMPARE(layout(QStringLiteral("{text: 'Hola'}")), QStringLiteral(" # 0 # 0 # false"));
    }
};

QTEST_MAIN(RemoteStreamTest)
#include "test_remote_stream.moc"
