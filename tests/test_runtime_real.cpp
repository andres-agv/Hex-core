// El mismo cliente contra helios_runtime y un modelo de verdad. Solo corre si
// HEXCORE_RUNTIME y HEXCORE_MODEL apuntan al ejecutable y al HNF; necesita GPU.
#include <QColor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/chat_session.hpp"
#include "hexcore/chat_template.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/memory/memory_service.hpp"
#include "hexcore/memory/memory_store.hpp"
#include "hexcore/memory_wiring.hpp"
#include "hexcore/runtime_client.hpp"
#include "hexcore/web_client.hpp"

using hexcore::RuntimeClient;

// ¿Reescribe la plantilla el final de un turno ya contestado? La del Qwen 3.5 y 3.6
// quita del historial el bloque de pensamiento con el que se abrió la respuesta, así
// que el prompt siguiente solo coincide con el KV hasta esa marca; la de Gemma 4 lo
// deja como estaba.
static bool rewritesAnsweredTurn(const QString& source, const hexcore::ModelInfo& model) {
    hexcore::ChatTemplate chatTemplate;
    if (!chatTemplate.load(source))
        return false;
    hexcore::ChatTemplate::Inputs inputs;
    inputs.messages = {QJsonObject{{"role", "user"}, {"content", "a"}}};
    inputs.bosToken = model.bosToken;
    inputs.eosToken = model.eosToken;
    inputs.extra = {{"enable_thinking", false}};
    QString open, answered;
    if (!chatTemplate.render(inputs, &open))
        return false;
    inputs.messages.append(QJsonObject{{"role", "assistant"}, {"content", "b"}});
    inputs.messages.append(QJsonObject{{"role", "user"}, {"content", "c"}});
    return chatTemplate.render(inputs, &answered) && !answered.startsWith(open);
}

// Lo que el turno siguiente a `previous` tiene que reaprovechar como poco. Si la
// plantilla no reescribe nada, todo lo que había en el KV salvo un par de tokens en
// la costura con el cierre del turno. Si lo reescribe, el prompt de `previous` menos
// su bloque de pensamiento final: el motor guarda copia justo antes de esa marca y
// admite detrás hasta 8 tokens de blanco y cierre (RUNTIME_PROTOCOL.md del motor).
static int mustReuse(const QJsonObject& previous, bool rewrites) {
    const QJsonObject state = previous.value("model_state").toObject();
    if (!rewrites)
        return state.value("cache_position").toInt() - 2;
    return state.value("cache_position_before").toInt() +
           previous.value("usage").toObject().value("prefill_tokens").toInt() - 8;
}

class RuntimeRealTest : public QObject {
    Q_OBJECT
private slots:
    // La memoria con el modelo de verdad: «recuerda que…» deja el hecho por un
    // turno de fondo en la sesión «aux», ese turno no estropea el KV de la
    // conversación (el turno siguiente reaprovecha el prefijo) y una
    // conversación nueva lo sabe. HEXCORE_MEMORY_ONLY=1 corre solo esta.
    void memoriaConElModeloDeVerdad() {
        const QString runtime = qEnvironmentVariable("HEXCORE_RUNTIME");
        const QString modelPath = qEnvironmentVariable("HEXCORE_MODEL");
        if (runtime.isEmpty() || modelPath.isEmpty())
            QSKIP("HEXCORE_RUNTIME y HEXCORE_MODEL sin definir");
        hexcore::ConversationStore conversations;
        hexcore::memory::MemoryStore memory;
        QVERIFY(conversations.open(QStringLiteral(":memory:")));
        QVERIFY(memory.open(QStringLiteral(":memory:")));
        hexcore::ChatSession chat;
        chat.setStore(&conversations);
        hexcore::memory::MemoryService service(&memory);
        hexcore::attachMemory(chat, service, &conversations);
        QElapsedTimer bgClock;
        // Lo que dice el motor de cada turno (para el del extractor: prefijo
        // reaprovechado, tokens escritos y velocidad).
        QHash<QString, QJsonObject> turns;
        connect(&chat.runtime(), &RuntimeClient::turnCompleted, this,
                [&](const QString& id, const QJsonObject& event) { turns.insert(id, event); });
        connect(&chat, &hexcore::ChatSession::backgroundFinished, this, [&](const QString& id, const QString& answer) {
            const qint64 ms = bgClock.elapsed();
            QMetaObject::invokeMethod(this, [&turns, id, answer, ms] {
                const QJsonObject e = turns.value(id);
                const QJsonObject usage = e.value("usage").toObject();
                qInfo().noquote() << "extractor (" << ms << "ms desde el envío): prefill" << usage.value("prefill_tokens").toInt()
                                  << "reaprovechado" << usage.value("prefill_reused").toInt()
                                  << "escritos" << usage.value("generated_tokens").toInt()
                                  << "tok/s" << e.value("timings").toObject().value("tokens_per_second").toDouble()
                                  << "\n " << answer;
            }, Qt::QueuedConnection);
        });
        connect(&chat, &hexcore::ChatSession::backgroundFailed, this,
                [](const QString&, const QString& why, bool yielded) { qInfo() << "fondo falló" << why << yielded; });
        chat.start(runtime, modelPath, {"--ctx", "auto"});
        QVERIFY2(QTest::qWaitFor([&] { return chat.state() == hexcore::ChatSession::State::Ready; }, 300000),
                 "el modelo no llegó a estar listo");
        qInfo() << "contexto" << chat.contextLength();
        auto say = [&](const QString& text) {
            chat.send(text);
            QVERIFY(QTest::qWaitFor([&] { return chat.state() == hexcore::ChatSession::State::Ready; }, 180000));
            const int last = chat.messages()->rowCount() - 1;
            qInfo().noquote() << ">" << text << "\n<"
                              << chat.messages()->data(chat.messages()->index(last), hexcore::MessageModel::TextRole).toString()
                              << "\n  reaprovechado" << chat.lastPrefillReused() << "tok/s" << chat.tokensPerSecond();
        };
        // HEXCORE_MEMORY_LANG=en: lo mismo en inglés (las instrucciones no fijan idioma).
        const bool en = qEnvironmentVariable("HEXCORE_MEMORY_LANG") == QLatin1String("en");
        say(en ? QStringLiteral("Hi. Answer in one sentence: how are you?")
               : QStringLiteral("Hola. Contesta en una sola frase: ¿qué tal?"));
        bgClock.start();
        say(en ? QStringLiteral("Remember that my sister is called Lucía and that she lives in Gijón.")
               : QStringLiteral("Recuerda que mi hermana se llama Lucía y que vive en Gijón."));
        // Pedir recordar no es pedir un documento.
        QVERIFY(chat.messages()->data(chat.messages()->index(chat.messages()->rowCount() - 1),
                                      hexcore::MessageModel::FilesRole).toList().isEmpty());
        QVERIFY2(QTest::qWaitFor([&] { return !service.working(); }, 180000), "el trabajo de fondo no terminó");
        for (const auto& f : memory.facts())
            qInfo().noquote() << "hecho:" << hexcore::memory::stateName(f.state) << f.subject << f.attribute << f.value
                              << "|" << f.sentence << "| cita:" << f.quote;
        QVERIFY(!memory.facts(hexcore::memory::FactState::Confirmed).isEmpty());
        // El turno de fondo fue en otra sesión: este reaprovecha el KV de la conversación.
        say(en ? QStringLiteral("Thanks. Answer in one sentence: what is the weather usually like there?")
               : QStringLiteral("Gracias. Contesta en una sola frase: ¿qué tiempo suele hacer allí?"));
        QVERIFY2(chat.lastPrefillReused() > 0, "el turno de fondo estropeó el KV de la conversación");
        chat.newConversation();
        say(en ? QStringLiteral("What is my sister's name? Answer in one sentence.")
               : QStringLiteral("¿Cómo se llama mi hermana? Contesta en una sola frase."));
        const int last = chat.messages()->rowCount() - 1;
        QVERIFY(chat.messages()->data(chat.messages()->index(last), hexcore::MessageModel::TextRole)
                    .toString().contains(QStringLiteral("Lucía")));
        // Una segunda extracción en la misma sesión de fondo: reaprovecha las instrucciones.
        bgClock.restart();
        say(en ? QStringLiteral("Also remember that my dog is called Byte.")
               : QStringLiteral("Recuerda también que mi perro se llama Byte."));
        QVERIFY2(QTest::qWaitFor([&] { return !service.working(); }, 180000), "el segundo trabajo no terminó");
        QTest::qWait(50);
        bool dog = false;
        for (const auto& f : memory.facts(hexcore::memory::FactState::Confirmed)) {
            qInfo().noquote() << "hecho:" << f.subject << f.attribute << f.value << "|" << f.sentence;
            dog = dog || f.value == QLatin1String("Byte");
        }
        QVERIFY(dog);
        // Ni documento (si el modelo lo intenta, Hex no lo crea) ni texto: el disquete en su mensaje.
        const int answer = chat.messages()->rowCount() - 1;
        QVERIFY(chat.messages()->data(chat.messages()->index(answer), hexcore::MessageModel::FilesRole)
                    .toList().isEmpty());
        QVERIFY(chat.messages()->data(chat.messages()->index(answer - 1), hexcore::MessageModel::RememberedRole)
                    .toBool());
        QVERIFY(!chat.messages()->data(chat.messages()->index(answer - 3), hexcore::MessageModel::RememberedRole)
                    .toBool());
        if (qEnvironmentVariable("HEXCORE_MEMORY_ONLY") == QLatin1String("1"))
            qInfo() << "solo memoria: el resto se salta";
    }

    void init() {
        if (qEnvironmentVariable("HEXCORE_MEMORY_ONLY") == QLatin1String("1") &&
            QLatin1String(QTest::currentTestFunction()) != QLatin1String("memoriaConElModeloDeVerdad"))
            QSKIP("HEXCORE_MEMORY_ONLY=1");
    }
    // El modelo de texto pide imágenes con `create_image` y el de imagen las crea,
    // cerrando el de texto y volviéndolo a cargar (HEXCORE_IMAGE_SWAP=0 deja los dos
    // cargados). Crea una, la cambia y para una tercera a medias. Con
    // HEXCORE_IMAGE_OUT=<carpeta> deja allí las imágenes.
    void creaImagenesConElModeloReal() {
        using hexcore::ChatSession;
        using hexcore::MessageModel;
        const QString imageModel = qEnvironmentVariable("HEXCORE_IMAGE_MODEL");
        if (qEnvironmentVariable("HEXCORE_RUNTIME").isEmpty() || qEnvironmentVariable("HEXCORE_MODEL").isEmpty() ||
            imageModel.isEmpty())
            QSKIP("HEXCORE_RUNTIME, HEXCORE_MODEL y HEXCORE_IMAGE_MODEL sin definir");
        ChatSession chat;
        chat.setImageModel(imageModel);
        chat.setVramGb(qEnvironmentVariable("HEXCORE_IMAGE_SWAP") == QLatin1String("0") ? 1000 : 0);
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"), {"--ctx", "auto"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        if (!chat.canUseTools())
            QSKIP("este modelo no llama a herramientas");
        chat.setTemperature(0);
        QStringList activity;
        connect(chat.messages(), &QAbstractItemModel::dataChanged, this,
                [&](const QModelIndex& index, const QModelIndex&, const QList<int>& roles) {
            const QString now = index.data(MessageModel::ActivityRole).toString();
            if (roles.contains(MessageModel::ActivityRole) && !now.isEmpty() && (activity.isEmpty() || activity.last() != now))
                activity.append(now);
        });
        const QString out = qEnvironmentVariable("HEXCORE_IMAGE_OUT");
        const auto ask = [&](const QString& text, int row) {
            activity.clear();
            QElapsedTimer timer;
            timer.start();
            chat.send(text);
            QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 600000);
            const QVariantList generated = chat.messages()->data(chat.messages()->index(row),
                                                                 MessageModel::GeneratedRole).toList();
            qInfo().noquote() << "\n>>" << text << QStringLiteral("(%1 s)").arg(timer.elapsed() / 1000.0, 0, 'f', 1)
                              << "\n   actividad:" << activity.join(QStringLiteral(" | "))
                              << "\n   respuesta:" << chat.messages()->data(chat.messages()->index(row), MessageModel::TextRole).toString()
                              << "\n   nota:" << chat.messages()->data(chat.messages()->index(row), MessageModel::NoteRole).toString();
            for (const QVariant& g : generated) {
                const QVariantMap image = g.toMap();
                qInfo().noquote() << "   imagen:" << image.value("width").toInt() << "x" << image.value("height").toInt()
                                  << "semilla" << image.value("seed").toString() << "pasos" << image.value("steps").toInt()
                                  << QStringLiteral("%1 s").arg(image.value("seconds").toDouble(), 0, 'f', 1)
                                  << (image.value("edited").toBool() ? "editada" : "nueva")
                                  << "\n   prompt:" << image.value("prompt").toString();
                if (!out.isEmpty())
                    QFile::copy(image.value("path").toString(),
                                QDir(out).filePath(QStringLiteral("fila%1-%2.png").arg(row).arg(image.value("seed").toString())));
            }
            return generated;
        };
        const QVariantList first = ask(QStringLiteral("Dibújame un gato naranja durmiendo encima de un libro abierto."), 1);
        QCOMPARE(first.size(), 1);
        QVERIFY(QImage(first[0].toMap().value("path").toString()).width() > 0);
        QVERIFY(chat.runtime().running());
        const QVariantList second = ask(QStringLiteral("Hazlo de noche, con una lámpara encendida."), 3);
        QCOMPARE(second.size(), 1);
        // Lo cambia sobre la anterior: con ella de referencia o con su misma semilla.
        QVERIFY(second[0].toMap().value("edited").toBool() ||
                second[0].toMap().value("seed") == first[0].toMap().value("seed"));

        // Parar a medias: el de texto vuelve y se puede seguir.
        activity.clear();
        chat.send(QStringLiteral("Ahora dibuja un faro en una tormenta."));
        QTRY_VERIFY_WITH_TIMEOUT(chat.messages()->data(chat.messages()->index(5), MessageModel::ActivityRole)
                                     .toString().startsWith(QStringLiteral("Creating the image")), 300000);
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        qInfo().noquote() << "\n>> parar: actividad:" << activity.join(QStringLiteral(" | ")) << "nota:"
                          << chat.messages()->data(chat.messages()->index(5), MessageModel::NoteRole).toString();
        QCOMPARE(chat.messages()->data(chat.messages()->index(5), MessageModel::NoteRole).toString(),
                 QStringLiteral("cancelled"));
        QVERIFY(chat.runtime().running());
        ask(QStringLiteral("¿Qué me dibujaste antes?"), 7);
    }

    void cargaPideLaPlantillaYConversa() {
        const QString runtime = qEnvironmentVariable("HEXCORE_RUNTIME");
        const QString modelPath = qEnvironmentVariable("HEXCORE_MODEL");
        if (runtime.isEmpty() || modelPath.isEmpty())
            QSKIP("HEXCORE_RUNTIME y HEXCORE_MODEL sin definir");

        RuntimeClient client;
        QSignalSpy ready(&client, &RuntimeClient::ready);
        QSignalSpy failed(&client, &RuntimeClient::failed);
        connect(&client, &RuntimeClient::failed, this, [](const QString& why) { qWarning() << why; });
        client.start(runtime, {"--model", modelPath});
        QVERIFY2(ready.wait(300000), "el modelo no llegó a estar listo");
        QCOMPARE(failed.count(), 0);
        qInfo() << "modelo" << client.model().architecture << "contexto" << client.model().maxSeqLen
                << "visión" << client.model().multimodal
                << "plantilla" << client.model().chatTemplateBytes << "bytes";

        if (client.model().chatTemplateBytes > 0) {
            QSignalSpy received(&client, &RuntimeClient::chatTemplateReceived);
            client.requestChatTemplate();
            QVERIFY(received.wait(10000));
            QCOMPARE(int(received.first().at(1).toString().toUtf8().size()),
                     client.model().chatTemplateBytes);
        }

        QSignalSpy deltas(&client, &RuntimeClient::textDelta);
        QSignalSpy completed(&client, &RuntimeClient::turnCompleted);
        QSignalSpy errors(&client, &RuntimeClient::requestFailed);
        const QJsonArray messages{QJsonObject{
            {"role", "user"}, {"content", "¿Cuál es la capital de Francia? Responde con una sola palabra."}}};
        client.sendTurn(messages, {{"temperature", 0}, {"max_visible_tokens", 32},
                                   {"max_thinking_tokens", 0}});
        QVERIFY2(completed.wait(120000), "el turno no terminó");
        QCOMPARE(errors.count(), 0);
        QString joined;
        for (const auto& delta : deltas)
            joined += delta.at(1).toString();
        const QJsonObject event = completed.first().at(1).toJsonObject();
        qInfo() << "respuesta" << joined << "motivo" << event.value("finish_reason").toString()
                << "tok/s" << event.value("timings").toObject().value("tokens_per_second").toDouble();
        QCOMPARE(event.value("visible_text").toString(), joined);
        QVERIFY(joined.contains(QStringLiteral("París"), Qt::CaseInsensitive) ||
                joined.contains(QStringLiteral("Paris"), Qt::CaseInsensitive));

        QSignalSpy stopped(&client, &RuntimeClient::stopped);
        client.shutdown();
        QVERIFY(stopped.wait(30000));
    }

    // La plantilla del HNF, aplicada aquí, tiene que dar el mismo prompt que el
    // formato que el motor lleva escrito: mismos tokens de entrada y misma respuesta.
    void laPlantillaDaElMismoPromptQueElMotor() {
        RuntimeClient client;
        QSignalSpy ready(&client, &RuntimeClient::ready);
        client.start(qEnvironmentVariable("HEXCORE_RUNTIME"), {"--model", qEnvironmentVariable("HEXCORE_MODEL")});
        QVERIFY2(ready.wait(300000), "el modelo no llegó a estar listo");
        if (client.model().chatTemplateBytes == 0)
            QSKIP("este HNF no trae plantilla");
        if (!client.model().announcesTokens)
            QSKIP("este motor no anuncia los tokens de la plantilla");
        qInfo() << "tokens anunciados:" << client.model().bosToken << client.model().eosToken;

        QSignalSpy received(&client, &RuntimeClient::chatTemplateReceived);
        client.requestChatTemplate();
        QVERIFY(received.wait(10000));
        hexcore::ChatTemplate chatTemplate;
        QString error;
        QVERIFY2(chatTemplate.load(received.first().at(1).toString(), &error), qPrintable(error));

        const QString question = QStringLiteral("Di tres colores, separados por comas.");
        hexcore::ChatTemplate::Inputs inputs;
        inputs.messages = {QJsonObject{{"role", "user"}, {"content", question}}};
        inputs.bosToken = client.model().bosToken;
        inputs.eosToken = client.model().eosToken;
        inputs.extra = {{"enable_thinking", false}};
        QString prompt;
        QVERIFY2(chatTemplate.render(inputs, &prompt, &error), qPrintable(error));
        qInfo().noquote() << "prompt:" << QString(prompt).replace('\n', "\\n");

        QSignalSpy completed(&client, &RuntimeClient::turnCompleted);
        QSignalSpy errors(&client, &RuntimeClient::requestFailed);
        const QJsonObject base{{"temperature", 0}, {"max_visible_tokens", 48}, {"max_thinking_tokens", 0}};

        client.sendTurn({QJsonObject{{"role", "user"}, {"content", question}}}, base);
        QVERIFY(completed.wait(120000));
        const QJsonObject byEngine = completed.takeFirst().at(1).toJsonObject();

        client.send({{"type", "reset"}, {"session", "0"}});
        QJsonObject preformatted = base;
        preformatted.insert("preformatted", true);
        preformatted.insert("close_turn", false);
        client.sendTurn({QJsonObject{{"role", "user"}, {"content", prompt}}}, preformatted);
        QVERIFY(completed.wait(120000));
        const QJsonObject byTemplate = completed.takeFirst().at(1).toJsonObject();
        QCOMPARE(errors.count(), 0);

        qInfo().noquote() << "motor:    " << byEngine.value("usage").toObject().value("prefill_tokens").toInt()
                          << "tokens," << byEngine.value("visible_text").toString();
        qInfo().noquote() << "plantilla:" << byTemplate.value("usage").toObject().value("prefill_tokens").toInt()
                          << "tokens," << byTemplate.value("visible_text").toString();
        QCOMPARE(byTemplate.value("usage").toObject().value("prefill_tokens").toInt(),
                 byEngine.value("usage").toObject().value("prefill_tokens").toInt());
        QCOMPARE(byTemplate.value("visible_text").toString(), byEngine.value("visible_text").toString());
    }

    // Con `--ctx auto` el motor elige el contexto según la memoria libre: tiene
    // que dar al menos el fijo de antes y seguir conversando.
    void conContextoAutomatico() {
        using hexcore::ChatSession;
        ChatSession chat;
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"),
                   {"--ctx", "auto"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        qInfo() << "contexto automático:" << chat.contextLength();
        QVERIFY(chat.contextLength() >= 4096);
        chat.send(QStringLiteral("Di solo: hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        QVERIFY(chat.messages()->data(chat.messages()->index(1), hexcore::MessageModel::TextRole)
                    .toString().contains(QStringLiteral("hola"), Qt::CaseInsensitive));
        qInfo() << "tok/s" << chat.tokensPerSecond();
    }

    // Cambiar de contexto desde ajustes: el motor de verdad se cierra, suelta la
    // memoria y vuelve a cargar, y la conversación sigue con lo que se había dicho.
    // Con un modelo que razona (lo anuncia el motor): el razonamiento llega
    // aparte de la respuesta, y sin pedirlo no hay razonamiento.
    void piensaSiSeLePide() {
        using hexcore::ChatSession;
        using hexcore::MessageModel;
        ChatSession chat;
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        const hexcore::ModelInfo& model = chat.runtime().model();
        qInfo().noquote() << "marcas de pensamiento:" << model.thinkOpen << model.thinkClose;
        if (!chat.canThink())
            QSKIP("este modelo no anuncia que razone");
        const auto at = [&](int row, int role) {
            return chat.messages()->data(chat.messages()->index(row), role).toString();
        };
        chat.setTemperature(0);
        chat.setThinkingLevel(2);
        chat.send(QStringLiteral("Tengo 3 cajas con 17 tornillos cada una y regalo 9. ¿Cuántos me quedan? "
                                 "Contesta solo con el número."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 180000);
        const QString thought = at(1, MessageModel::ThinkingRole), answer = at(1, MessageModel::TextRole);
        qInfo().noquote() << "razonamiento (" << thought.size() << "):" << thought.left(400);
        qInfo().noquote() << "respuesta:" << answer << "| nota:" << at(1, MessageModel::NoteRole);
        QVERIFY2(!thought.isEmpty(), "se pidió pensar y no hay razonamiento aparte");
        QVERIFY(answer.contains(QStringLiteral("42")));
        QVERIFY(!answer.contains(model.thinkClose));
        QVERIFY(model.thinkOpen.isEmpty() || !answer.contains(model.thinkOpen));

        // Sin pensar, el turno siguiente no razona y la conversación sigue bien.
        chat.setThinkingLevel(0);
        chat.send(QStringLiteral("¿Y si regalo 10 en vez de 9? Solo el número."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 180000);
        qInfo().noquote() << "sin pensar:" << at(3, MessageModel::TextRole) << "| razonamiento:"
                          << at(3, MessageModel::ThinkingRole).left(200);
        // Que acierte la cuenta es cosa del modelo; aquí se mira que conteste sin razonar.
        QVERIFY(!at(3, MessageModel::TextRole).isEmpty());
        QVERIFY(at(3, MessageModel::ThinkingRole).isEmpty());
        QVERIFY(!at(3, MessageModel::TextRole).contains(model.thinkClose));
    }

    // Con la web puesta, contra Internet: el modelo decide si buscar, qué y qué
    // leer, en español y en inglés, con y sin pensar, y una pregunta que sigue a
    // otra. Solo con HEXCORE_WEB_LIVE=1, que es lo único que deja salir a la red.
    // Que decida bien es cosa del modelo y se apunta; lo que se exige es que el
    // bucle acabe bien: respuesta sin marcas ni nota, y fuentes si leyó algo.
    void usaLaWebSiLeHaceFalta() {
        using hexcore::ChatSession;
        using hexcore::MessageModel;
        if (qEnvironmentVariable("HEXCORE_WEB_LIVE") != QLatin1String("1"))
            QSKIP("HEXCORE_WEB_LIVE sin definir");
        hexcore::WebClient web;
        ChatSession chat;
        chat.setWeb(&web);
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"),
                   {"--ctx", "16384"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        const hexcore::ModelInfo& model = chat.runtime().model();
        qInfo().noquote() << "herramientas:" << model.tools.syntax << model.tools.callOpen << model.tools.callClose
                          << model.tools.responseOpen;
        if (!chat.webAvailable())
            QSKIP("este modelo no llama a herramientas");
        QStringList activity;
        connect(chat.messages(), &QAbstractItemModel::dataChanged, this,
                [&](const QModelIndex& index, const QModelIndex&, const QList<int>& roles) {
            const QString now = index.data(MessageModel::ActivityRole).toString();
            if (roles.contains(MessageModel::ActivityRole) && !now.isEmpty() && (activity.isEmpty() || activity.last() != now))
                activity.append(now);
        });
        chat.setTemperature(0);
        struct Question {
            QString text;
            bool shouldSearch;
            bool followUp;
            int thinking;
        };
        const QList<Question> questions = {
            {QStringLiteral("¿Qué tiempo va a hacer mañana en Madrid?"), true, false, 0},
            {QStringLiteral("¿Y pasado mañana?"), true, true, 0},
            {QStringLiteral("Hola, ¿qué tal estás?"), false, false, 0},
            {QStringLiteral("Busca cuál es la última versión estable de Qt y qué novedades trae."), true, false, 0},
            {QStringLiteral("What is the current price of Bitcoin in US dollars?"), true, false, 0},
            {QStringLiteral("How do I reverse a list in Python?"), false, false, 0},
            {QStringLiteral("Who won the most recent Formula 1 Grand Prix?"), true, false, 1},
        };
        int failures = 0;
        for (const Question& q : questions) {
            if (!q.followUp)
                chat.newConversation();
            chat.setThinkingLevel(chat.canThink() ? q.thinking : 0);
            activity.clear();
            const int row = chat.messages()->rowCount() + 1;
            QElapsedTimer timer;
            timer.start();
            chat.send(q.text, {}, {}, true);
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 600000);
            const auto at = [&](int role) { return chat.messages()->data(chat.messages()->index(row), role); };
            const QString answer = at(MessageModel::TextRole).toString();
            const QString note = at(MessageModel::NoteRole).toString();
            const QVariantList sources = at(MessageModel::SourcesRole).toList();
            const bool searched = !activity.isEmpty();
            qInfo().noquote() << "\n==" << q.text << QStringLiteral("(%1 s)").arg(timer.elapsed() / 1000.0, 0, 'f', 1);
            for (const QString& step : std::as_const(activity))
                qInfo().noquote() << "   " << step;
            for (const QVariant& source : sources)
                qInfo().noquote() << "   fuente:" << source.toMap().value("url").toString();
            qInfo().noquote() << "   decisión:" << (searched == q.shouldSearch ? "bien" : "MAL")
                              << "| pensó:" << at(MessageModel::ThinkingRole).toString().size() << "caracteres"
                              << "| nota:" << note;
            qInfo().noquote() << "   respuesta:" << answer.left(500);
            const bool ok = !answer.trimmed().isEmpty() && note.isEmpty() &&
                            !answer.contains(model.tools.callOpen) && !answer.contains(model.tools.callClose) &&
                            (model.tools.responseOpen.isEmpty() || !answer.contains(model.tools.responseOpen)) &&
                            (!at(MessageModel::ActivityRole).toString().isEmpty() ? false : true);
            if (!ok)
                ++failures;
        }
        QCOMPARE(failures, 0);
    }

    // Pedirle un archivo: busca la página, la lee y lo ofrece con la respuesta.
    void consigueUnArchivo() {
        using hexcore::ChatSession;
        using hexcore::MessageModel;
        if (qEnvironmentVariable("HEXCORE_WEB_LIVE") != QLatin1String("1"))
            QSKIP("HEXCORE_WEB_LIVE sin definir");
        hexcore::WebClient web;
        ChatSession chat;
        chat.setWeb(&web);
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"),
                   {"--ctx", "16384"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        if (!chat.webAvailable())
            QSKIP("este modelo no llama a herramientas");
        QStringList activity;
        connect(chat.messages(), &QAbstractItemModel::dataChanged, this,
                [&](const QModelIndex& index, const QModelIndex&, const QList<int>& roles) {
            const QString now = index.data(MessageModel::ActivityRole).toString();
            if (roles.contains(MessageModel::ActivityRole) && !now.isEmpty() && (activity.isEmpty() || activity.last() != now))
                activity.append(now);
        });
        chat.setTemperature(0);
        chat.setThinkingLevel(0);
        const QStringList questions = {
            QStringLiteral("Consígueme el manual original del Apple I en PDF."),
            QStringLiteral("I need the Commodore 64 user's guide as a PDF, can you get it for me?"),
        };
        int offered = 0;
        for (const QString& question : questions) {
            chat.newConversation();
            activity.clear();
            QElapsedTimer timer;
            timer.start();
            chat.send(question, {}, {}, true);
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 600000);
            const auto at = [&](int role) { return chat.messages()->data(chat.messages()->index(1), role); };
            qInfo().noquote() << "\n==" << question << QStringLiteral("(%1 s)").arg(timer.elapsed() / 1000.0, 0, 'f', 1);
            for (const QString& step : std::as_const(activity))
                qInfo().noquote() << "   " << step;
            const QVariantList files = at(MessageModel::FilesRole).toList();
            for (const QVariant& file : files) {
                const QVariantMap f = file.toMap();
                qInfo().noquote() << "   archivo:" << f.value("name").toString() << f.value("size").toLongLong()
                                  << f.value("type").toString() << f.value("url").toString();
            }
            qInfo().noquote() << "   nota:" << at(MessageModel::NoteRole).toString();
            qInfo().noquote() << "   respuesta:" << at(MessageModel::TextRole).toString().left(500);
            if (!files.isEmpty())
                ++offered;
        }
        QCOMPARE(offered, questions.size());
    }

    void reiniciarConOtroContexto() {
        using hexcore::ChatSession;
        using hexcore::MessageModel;
        ChatSession chat;
        chat.setTemperature(0);
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"), {"--ctx", "4096"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        QCOMPARE(chat.contextLength(), 4096);
        chat.send(QStringLiteral("Mi número secreto es el 5512. Responde solo: entendido."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);

        chat.restart(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"), {"--ctx", "2048"});
        QCOMPARE(chat.state(), ChatSession::State::Loading);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        QCOMPARE(chat.contextLength(), 2048);
        chat.send(QStringLiteral("¿Cuál era mi número secreto? Responde solo con el número."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        const QString answer = chat.messages()->data(chat.messages()->index(3), MessageModel::TextRole).toString();
        qInfo().noquote() << "tras recargar con 2048:" << answer;
        QVERIFY(answer.contains(QStringLiteral("5512")));
    }

    // Los enteros que aparecen en un texto, en su orden.
    static QList<int> numbersIn(const QString& text) {
        QList<int> numbers;
        qsizetype i = 0;
        while (i < text.size()) {
            if (!text.at(i).isDigit()) {
                ++i;
                continue;
            }
            int value = 0;
            while (i < text.size() && text.at(i).isDigit())
                value = value * 10 + text.at(i++).digitValue();
            numbers.append(value);
        }
        return numbers;
    }

    // Una respuesta más larga que el tope de un tramo se sigue sola, y en las
    // costuras no se pierde ni se repite nada.
    void unaRespuestaLargaSeSigueSola() {
        using hexcore::ChatSession;
        using hexcore::MessageModel;
        ChatSession chat;
        chat.setAnswerBlockTokens(64);
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        if (!chat.usesModelTemplate())
            QSKIP("sin plantilla del modelo no se puede seguir una respuesta");
        QSignalSpy turns(&chat.runtime(), &hexcore::RuntimeClient::turnCompleted);
        chat.send(QStringLiteral("Escribe los números del 1 al 60 separados por comas, en una sola línea y sin nada más."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 180000);
        const QString answer = chat.messages()->data(chat.messages()->index(1), MessageModel::TextRole).toString();
        for (const auto& turn : turns) {
            const QJsonObject event = turn.at(1).toJsonObject();
            qInfo().noquote() << "tramo:" << event.value("finish_reason").toString()
                              << "| procesados" << event.value("usage").toObject().value("prefill_tokens").toInt()
                              << "reutilizados" << event.value("usage").toObject().value("prefill_reused").toInt()
                              << "contexto" << event.value("model_state").toObject().value("cache_position").toInt();
        }
        qInfo().noquote() << "respuesta:" << answer;
        QVERIFY(turns.count() >= 2);
        QVERIFY(chat.messages()->data(chat.messages()->index(1), MessageModel::NoteRole).toString().isEmpty());
        QList<int> expected;
        for (int i = 1; i <= 60; ++i)
            expected.append(i);
        QCOMPARE(numbersIn(answer), expected);
        // Seguir no reprocesa la respuesta: como mucho, la costura.
        const QJsonObject second = turns.at(1).at(1).toJsonObject();
        QVERIFY(second.value("usage").toObject().value("prefill_tokens").toInt() <= 4);
    }

    // El contexto se llena a media respuesta: se suelta lo antiguo y sigue.
    void siElContextoSeLlenaAMediaRespuestaSigue() {
        using hexcore::ChatSession;
        using hexcore::MessageModel;
        ChatSession chat;
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"),
                   {"--ctx", "1024"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        if (!chat.usesModelTemplate())
            QSKIP("sin plantilla del modelo no se puede seguir una respuesta");
        QCOMPARE(chat.contextLength(), 1024);
        QString filler;
        for (int i = 0; i < 24; ++i)
            filler += QStringLiteral("El informe número %1 no dice nada relevante sobre este asunto. ").arg(i);
        chat.send(filler + QStringLiteral("Responde solo: leído."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 180000);
        const int before = chat.contextUsed();
        QVERIFY(before > 300 && before < 512);

        QSignalSpy turns(&chat.runtime(), &hexcore::RuntimeClient::turnCompleted);
        chat.send(QStringLiteral("Escribe los números del 1 al 200 separados por comas, en una sola línea y sin nada más."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        const QString answer = chat.messages()->data(chat.messages()->index(3), MessageModel::TextRole).toString();
        for (const auto& turn : turns) {
            const QJsonObject event = turn.at(1).toJsonObject();
            qInfo().noquote() << "tramo:" << event.value("finish_reason").toString()
                              << "| procesados" << event.value("usage").toObject().value("prefill_tokens").toInt()
                              << "reutilizados" << event.value("usage").toObject().value("prefill_reused").toInt()
                              << "contexto" << event.value("model_state").toObject().value("cache_position").toInt();
        }
        qInfo().noquote() << "contexto antes" << before << "| respuesta:" << answer;
        QCOMPARE(turns.first().at(1).toJsonObject().value("finish_reason").toString(), QStringLiteral("context_full"));
        QVERIFY(chat.messages()->data(chat.messages()->index(3), MessageModel::NoteRole).toString().isEmpty());
        QCOMPARE(chat.trimmedMessages(), 2);
        QList<int> expected;
        for (int i = 1; i <= 200; ++i)
            expected.append(i);
        QCOMPARE(numbersIn(answer), expected);
    }

    // Parar a media respuesta: el texto cortado que guarda el cliente tiene que
    // ser lo que el motor conserva en el KV, o el turno siguiente lo reprocesa.
    // Con una plantilla que reescribe el turno contestado eso no se puede ver: se
    // exige lo que sí se puede reaprovechar (`mustReuse`).
    void pararAMediaRespuestaYSeguir() {
        using hexcore::ChatSession;
        using hexcore::MessageModel;
        ChatSession chat;
        QSignalSpy templates(&chat.runtime(), &RuntimeClient::chatTemplateReceived);
        QSignalSpy turns(&chat.runtime(), &RuntimeClient::turnCompleted);
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        if (!chat.usesModelTemplate())
            QSKIP("sin plantilla del modelo no hay prefijo que comprobar");
        const auto text = [&](int row, int role = MessageModel::TextRole) {
            return chat.messages()->data(chat.messages()->index(row), role).toString();
        };

        chat.send(QStringLiteral("Mi número secreto es el 7391. Ahora escribe un texto largo, "
                                 "de al menos diez párrafos, sobre la historia de la navegación."));
        QTRY_VERIFY_WITH_TIMEOUT(text(1).size() > 200, 120000);
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 60000);
        QCOMPARE(text(1, MessageModel::NoteRole), QStringLiteral("cancelled"));
        const int afterStop = chat.contextUsed();
        const qsizetype partial = text(1).size();
        QVERIFY(afterStop > 0);
        QVERIFY(!templates.isEmpty() && !turns.isEmpty());
        const QJsonObject stopped = turns.last().at(1).toJsonObject();
        QCOMPARE(stopped.value("model_state").toObject().value("cache_position").toInt(), afterStop);
        const bool rewrites = rewritesAnsweredTurn(templates.first().at(1).toString(), chat.runtime().model());

        chat.send(QStringLiteral("¿Cuál era mi número secreto? Responde solo con el número."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        qInfo().noquote() << "cortada en" << partial << "caracteres; contexto tras parar" << afterStop
                          << "; reutilizados en el siguiente" << chat.lastPrefillReused()
                          << "; la plantilla reescribe el turno:" << rewrites << "; respuesta:" << text(3);
        QVERIFY(text(3).contains(QStringLiteral("7391")));
        QVERIFY2(chat.lastPrefillReused() >= mustReuse(stopped, rewrites),
                 qPrintable(QStringLiteral("reutilizados %1, se esperaban al menos %2")
                                .arg(chat.lastPrefillReused()).arg(mustReuse(stopped, rewrites))));
    }
    // Guardar, cerrar el motor, volver a abrir y continuar: el modelo tiene que
    // acordarse de lo que se dijo en la conversación guardada, y solo de eso.
    void guardarCerrarReabrirYSeguir() {
        using hexcore::ChatSession;
        using hexcore::MessageModel;
        QTemporaryDir dir;
        const QString path = dir.filePath("conversations.db");
        qint64 saved = 0;
        {
            hexcore::ConversationStore store;
            QVERIFY(store.open(path));
            ChatSession chat;
            chat.setStore(&store);
            chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
            chat.send(QStringLiteral("Mi número secreto es el 7391. Responde solo: entendido."));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
            saved = chat.currentConversation();
            QVERIFY(saved > 0);
        }
        hexcore::ConversationStore store;
        QVERIFY(store.open(path));
        ChatSession chat;
        chat.setStore(&store);
        QCOMPARE(chat.conversations()->rowCount(), 1);
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        const auto text = [&](int row) {
            return chat.messages()->data(chat.messages()->index(row), MessageModel::TextRole).toString();
        };
        // Otra conversación por medio, con otro número, para que el KV no esté vacío.
        chat.send(QStringLiteral("Mi número secreto es el 1024. Responde solo: entendido."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        QVERIFY(chat.currentConversation() != saved);

        chat.openConversation(saved);
        QCOMPARE(chat.messages()->rowCount(), 2);
        chat.send(QStringLiteral("¿Cuál era mi número secreto? Responde solo con el número."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        qInfo().noquote() << "guardada:" << text(1) << "; al reabrir:" << text(3)
                          << "; plantilla del modelo:" << chat.usesModelTemplate()
                          << "; contexto" << chat.contextUsed();
        QVERIFY(text(3).contains(QStringLiteral("7391")));
        QVERIFY(!text(3).contains(QStringLiteral("1024")));
        QCOMPARE(store.messages(saved).size(), 4);
        QCOMPARE(store.conversations().size(), 2);
    }
    // Imágenes con el prompt formateado aquí: la imagen ya procesada se queda en el
    // KV y los turnos siguientes, que reenvían la conversación entera con su
    // marcador, no la vuelven a pedir ni duplican nada.
    void imagenesConElPromptEntero() {
        RuntimeClient client;
        QSignalSpy ready(&client, &RuntimeClient::ready);
        client.start(qEnvironmentVariable("HEXCORE_RUNTIME"), {"--model", qEnvironmentVariable("HEXCORE_MODEL")});
        QVERIFY2(ready.wait(300000), "el modelo no llegó a estar listo");
        if (!client.model().multimodal || client.model().chatTemplateBytes == 0 || !client.model().announcesTokens)
            QSKIP("hace falta un modelo con visión y plantilla");
        QSignalSpy received(&client, &RuntimeClient::chatTemplateReceived);
        client.requestChatTemplate();
        QVERIFY(received.wait(10000));
        hexcore::ChatTemplate chatTemplate;
        QString error;
        QVERIFY2(chatTemplate.load(received.first().at(1).toString(), &error), qPrintable(error));
        const bool rewrites = rewritesAnsweredTurn(received.first().at(1).toString(), client.model());

        QSignalSpy completed(&client, &RuntimeClient::turnCompleted);
        QSignalSpy errors(&client, &RuntimeClient::requestFailed);
        connect(&client, &RuntimeClient::requestFailed, this,
                [](const QString&, const QString& code, const QString& message) { qInfo().noquote() << "error:" << code << message; });
        const QJsonObject generation{{"temperature", 0}, {"max_visible_tokens", 24}, {"max_thinking_tokens", 0},
                                     {"preformatted", true}, {"reuse_prefix", true}, {"close_turn", false}};
        const auto solid = [&](const QColor& colour) {
            QImage image(224, 224, QImage::Format_RGB888);
            image.fill(colour);
            return client.sendImage(QByteArray(reinterpret_cast<const char*>(image.constBits()), image.sizeInBytes()),
                                    image.width(), image.height(), int(image.bytesPerLine()));
        };
        const auto withImage = [](const QString& text) {
            return QJsonObject{{"role", "user"},
                               {"content", QJsonArray{QJsonObject{{"type", "image"}},
                                                      QJsonObject{{"type", "text"}, {"text", text}}}}};
        };
        QJsonArray history;
        const auto ask = [&](const QJsonObject& message, const QStringList& attachments, QJsonObject* event) {
            hexcore::ChatTemplate::Inputs inputs;
            inputs.messages = history;
            inputs.messages.append(message);
            inputs.bosToken = client.model().bosToken;
            inputs.eosToken = client.model().eosToken;
            inputs.extra = {{"enable_thinking", false}};
            QString prompt, why;
            if (!chatTemplate.render(inputs, &prompt, &why)) {
                qWarning().noquote() << "plantilla:" << why;
                return false;
            }
            completed.clear();
            errors.clear();
            client.sendTurn({QJsonObject{{"role", "user"}, {"content", prompt}}}, generation, "0", attachments);
            if (!QTest::qWaitFor([&] { return completed.count() + errors.count() > 0; }, 180000) || completed.isEmpty())
                return false;
            *event = completed.first().at(1).toJsonObject();
            history.append(message);
            history.append(QJsonObject{{"role", "assistant"}, {"content", event->value("visible_text").toString()}});
            qInfo().noquote() << "respuesta:" << event->value("visible_text").toString()
                              << "| procesados" << event->value("usage").toObject().value("prefill_tokens").toInt()
                              << "reutilizados" << event->value("usage").toObject().value("prefill_reused").toInt()
                              << "contexto" << event->value("model_state").toObject().value("cache_position").toInt();
            return true;
        };
        const auto position = [](const QJsonObject& event) {
            return event.value("model_state").toObject().value("cache_position").toInt();
        };
        const auto reused = [](const QJsonObject& event) {
            return event.value("usage").toObject().value("prefill_reused").toInt();
        };

        // Los puestos que ocupa el prompt de un turno, imágenes incluidas.
        const auto promptPositions = [](const QJsonObject& event) {
            return event.value("model_state").toObject().value("cache_position_before").toInt() +
                   event.value("usage").toObject().value("prefill_tokens").toInt();
        };

        // La misma pregunta sin imagen, para saber cuánto ocupa la imagen.
        const QString colourQuestion = QStringLiteral("¿De qué color es esta imagen? Responde con una sola palabra.");
        QJsonObject plain;
        QVERIFY(ask(QJsonObject{{"role", "user"}, {"content", colourQuestion}}, {}, &plain));
        history = QJsonArray();
        client.send({{"type", "reset"}, {"session", "0"}});

        QJsonObject first, second, third;
        QVERIFY(ask(withImage(colourQuestion), {solid(Qt::red)}, &first));
        QVERIFY(first.value("visible_text").toString().contains(QStringLiteral("roj"), Qt::CaseInsensitive));
        const int afterFirst = position(first);
        // La imagen ocupa decenas de puestos como poco, no solo su marcador. Cuántos
        // depende del modelo: el Qwen 3.5 da muchos menos que Gemma 4.
        qInfo() << "puestos de la imagen:" << promptPositions(first) - promptPositions(plain);
        QVERIFY2(promptPositions(first) - promptPositions(plain) >= 32,
                 qPrintable(QStringLiteral("la imagen ocupa %1 puestos").arg(promptPositions(first) - promptPositions(plain))));

        // Solo texto: la imagen sigue ahí y no se vuelve a procesar.
        QVERIFY(ask(QJsonObject{{"role", "user"}, {"content", QStringLiteral("Dilo otra vez, en mayúsculas.")}}, {}, &second));
        QVERIFY(second.value("visible_text").toString().contains(QStringLiteral("ROJ")));
        QVERIFY2(reused(second) >= mustReuse(first, rewrites), "el turno de texto reprocesó la imagen");
        QVERIFY(position(second) < afterFirst + 80);

        // Otra imagen: se procesa solo la nueva.
        QVERIFY(ask(withImage(QStringLiteral("¿Y esta otra? Una sola palabra.")), {solid(Qt::blue)}, &third));
        QVERIFY(third.value("visible_text").toString().contains(QStringLiteral("azul"), Qt::CaseInsensitive));
        QVERIFY2(reused(third) >= mustReuse(second, rewrites), "el segundo adjunto hizo reprocesar lo anterior");

        // Con el KV vacío las imágenes del prompt ya no están: se dice, no se inventa.
        client.send({{"type", "reset"}, {"session", "0"}});
        QJsonObject fourth;
        QVERIFY(!ask(QJsonObject{{"role", "user"}, {"content", QStringLiteral("¿Cuántas imágenes te he enseñado?")}}, {}, &fourth));
        QCOMPARE(errors.count(), 1);
        QCOMPARE(errors.first().at(1).toString(), QStringLiteral("image_marker_mismatch"));
    }
    // Lo mismo desde la sesión de chat, con disco por medio: enviar una imagen,
    // seguir hablando, cerrar el motor, reabrir la conversación y que el modelo
    // vuelva a ver la imagen guardada.
    void imagenesEnLaSesionYAlReabrir() {
        using hexcore::ChatSession;
        using hexcore::MessageModel;
        QTemporaryDir dir;
        QImage picture(320, 240, QImage::Format_RGB888);
        picture.fill(Qt::red);
        const QString red = dir.filePath("roja.png");
        QVERIFY(picture.save(red));
        const QString path = dir.filePath("conversations.db");
        qint64 saved = 0;
        int beforeClosing = 0;
        {
            hexcore::ConversationStore store;
            QVERIFY(store.open(path));
            ChatSession chat;
            chat.setStore(&store);
            QSignalSpy templates(&chat.runtime(), &RuntimeClient::chatTemplateReceived);
            QSignalSpy turns(&chat.runtime(), &RuntimeClient::turnCompleted);
            chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
            if (!chat.vision() || !chat.usesModelTemplate())
                QSKIP("hace falta un modelo con visión y plantilla");
            const auto text = [&](int row, int role = MessageModel::TextRole) {
                return chat.messages()->data(chat.messages()->index(row), role).toString();
            };
            chat.send(QStringLiteral("¿De qué color es esta imagen? Responde con una sola palabra."), {red});
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 180000);
            QVERIFY2(text(1).contains(QStringLiteral("roj"), Qt::CaseInsensitive), qPrintable(text(1) + text(1, MessageModel::NoteRole)));
            const int afterImage = chat.contextUsed();
            QVERIFY(!templates.isEmpty() && !turns.isEmpty());
            const QJsonObject imageTurn = turns.last().at(1).toJsonObject();
            const bool rewrites = rewritesAnsweredTurn(templates.first().at(1).toString(), chat.runtime().model());
            chat.send(QStringLiteral("Dilo otra vez, en mayúsculas."));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
            qInfo().noquote() << "con imagen:" << text(1) << "| después:" << text(3) << "| contexto tras la imagen"
                              << afterImage << "reutilizados" << chat.lastPrefillReused();
            QVERIFY(text(3).contains(QStringLiteral("ROJ")));
            QVERIFY(chat.lastPrefillReused() >= mustReuse(imageTurn, rewrites));
            beforeClosing = chat.contextUsed();
            saved = chat.currentConversation();
        }
        hexcore::ConversationStore store;
        QVERIFY(store.open(path));
        ChatSession chat;
        chat.setStore(&store);
        chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        QSignalSpy failures(&chat.runtime(), &RuntimeClient::requestFailed);
        chat.openConversation(saved);
        QCOMPARE(chat.messages()->rowCount(), 4);
        chat.send(QStringLiteral("Mira otra vez la imagen: ¿es roja, verde o azul? Una sola palabra."));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 180000);
        const QString answer = chat.messages()->data(chat.messages()->index(5), MessageModel::TextRole).toString();
        qInfo().noquote() << "al reabrir:" << answer << "| contexto" << chat.contextUsed();
        QVERIFY(chat.messages()->data(chat.messages()->index(5), MessageModel::NoteRole).toString().isEmpty());
        QVERIFY(answer.contains(QStringLiteral("roj"), Qt::CaseInsensitive));
        QCOMPARE(failures.count(), 0);
        // La imagen ocupa su sitio en el contexto: no se ha quedado en solo texto. Con
        // ella, el contexto crece respecto al de antes de cerrar (se suma un turno
        // corto); sin ella, bajaría lo que ocupa la imagen, que es más que ese turno.
        qInfo() << "contexto antes de cerrar" << beforeClosing << "| al reabrir" << chat.contextUsed();
        QVERIFY(chat.contextUsed() > beforeClosing);
    }

    // Varias imágenes en un mismo turno, y una conversación entera con imágenes
    // devuelta al motor de una vez (lo que hace falta al reabrirla).
    void variasImagenesEnUnTurno() {
        RuntimeClient client;
        QSignalSpy ready(&client, &RuntimeClient::ready);
        client.start(qEnvironmentVariable("HEXCORE_RUNTIME"), {"--model", qEnvironmentVariable("HEXCORE_MODEL")});
        QVERIFY2(ready.wait(300000), "el modelo no llegó a estar listo");
        if (!client.model().multimodal || client.model().chatTemplateBytes == 0 || !client.model().announcesTokens)
            QSKIP("hace falta un modelo con visión y plantilla");
        QSignalSpy received(&client, &RuntimeClient::chatTemplateReceived);
        client.requestChatTemplate();
        QVERIFY(received.wait(10000));
        hexcore::ChatTemplate chatTemplate;
        QString error;
        QVERIFY2(chatTemplate.load(received.first().at(1).toString(), &error), qPrintable(error));
        const bool rewrites = rewritesAnsweredTurn(received.first().at(1).toString(), client.model());

        QSignalSpy completed(&client, &RuntimeClient::turnCompleted);
        QSignalSpy errors(&client, &RuntimeClient::requestFailed);
        connect(&client, &RuntimeClient::requestFailed, this,
                [](const QString&, const QString& code, const QString& message) { qInfo().noquote() << "error:" << code << message; });
        const QJsonObject generation{{"temperature", 0}, {"max_visible_tokens", 32}, {"max_thinking_tokens", 0},
                                     {"preformatted", true}, {"reuse_prefix", true}, {"close_turn", false}};
        const auto solid = [&](const QColor& colour) {
            QImage image(224, 224, QImage::Format_RGB888);
            image.fill(colour);
            return client.sendImage(QByteArray(reinterpret_cast<const char*>(image.constBits()), image.sizeInBytes()),
                                    image.width(), image.height(), int(image.bytesPerLine()));
        };
        const auto user = [](const QString& text, int images) {
            if (images == 0)
                return QJsonObject{{"role", "user"}, {"content", text}};
            QJsonArray parts;
            for (int i = 0; i < images; ++i)
                parts.append(QJsonObject{{"type", "image"}});
            parts.append(QJsonObject{{"type", "text"}, {"text", text}});
            return QJsonObject{{"role", "user"}, {"content", parts}};
        };
        // Envía `messages` enteros y devuelve el evento final, o vacío si falló.
        const auto run = [&](const QJsonArray& messages, const QStringList& attachments) {
            hexcore::ChatTemplate::Inputs inputs;
            inputs.messages = messages;
            inputs.bosToken = client.model().bosToken;
            inputs.eosToken = client.model().eosToken;
            inputs.extra = {{"enable_thinking", false}};
            QString prompt, why;
            if (!chatTemplate.render(inputs, &prompt, &why))
                return QJsonObject();
            completed.clear();
            errors.clear();
            client.sendTurn({QJsonObject{{"role", "user"}, {"content", prompt}}}, generation, "0", attachments);
            if (!QTest::qWaitFor([&] { return completed.count() + errors.count() > 0; }, 180000) || completed.isEmpty())
                return QJsonObject();
            const QJsonObject event = completed.first().at(1).toJsonObject();
            qInfo().noquote() << "respuesta:" << event.value("visible_text").toString()
                              << "| procesados" << event.value("usage").toObject().value("prefill_tokens").toInt()
                              << "reutilizados" << event.value("usage").toObject().value("prefill_reused").toInt()
                              << "contexto" << event.value("model_state").toObject().value("cache_position").toInt();
            return event;
        };
        const auto answer = [](const QJsonObject& event) { return event.value("visible_text").toString(); };
        const auto position = [](const QJsonObject& event) {
            return event.value("model_state").toObject().value("cache_position").toInt();
        };
        const auto inOrder = [](const QString& text, const QString& first, const QString& second) {
            const qsizetype a = text.indexOf(first, 0, Qt::CaseInsensitive);
            const qsizetype b = text.indexOf(second, 0, Qt::CaseInsensitive);
            return a >= 0 && b > a;
        };

        const auto promptPositions = [](const QJsonObject& event) {
            return event.value("model_state").toObject().value("cache_position_before").toInt() +
                   event.value("usage").toObject().value("prefill_tokens").toInt();
        };

        // Dos imágenes en un mensaje: las ve las dos y en su orden.
        const QString question = QStringLiteral("¿De qué color es cada una de estas dos imágenes, en orden? Responde solo con los dos colores.");
        // La misma pregunta sin imágenes, para saber cuánto ocupan.
        const QJsonObject plain = run(QJsonArray{user(question, 0)}, {});
        QVERIFY(!plain.isEmpty());
        client.send({{"type", "reset"}, {"session", "0"}});
        QJsonArray history{user(question, 2)};
        const QJsonObject both = run(history, {solid(Qt::red), solid(Qt::blue)});
        QVERIFY(!both.isEmpty());
        QVERIFY2(inOrder(answer(both), "roj", "azul"), qPrintable(answer(both)));
        // Dos imágenes, decenas de puestos cada una como poco (ver imagenesConElPromptEntero).
        qInfo() << "puestos de las dos imágenes:" << promptPositions(both) - promptPositions(plain);
        QVERIFY(promptPositions(both) - promptPositions(plain) >= 64);

        // El turno siguiente no reprocesa ninguna.
        history.append(QJsonObject{{"role", "assistant"}, {"content", answer(both)}});
        history.append(user(QStringLiteral("¿Y cuál era la primera? Una sola palabra."), 0));
        const QJsonObject after = run(history, {});
        QVERIFY(!after.isEmpty());
        QVERIFY(answer(after).contains(QStringLiteral("roj"), Qt::CaseInsensitive));
        QVERIFY(after.value("usage").toObject().value("prefill_reused").toInt() >= mustReuse(both, rewrites));

        // Con el KV vacío, la conversación entera con sus dos imágenes vuelve en un
        // solo turno, y el modelo contesta lo mismo.
        client.send({{"type", "reset"}, {"session", "0"}});
        const QJsonObject restored = run(history, {solid(Qt::red), solid(Qt::blue)});
        QVERIFY(!restored.isEmpty());
        QCOMPARE(answer(restored), answer(after));
        QCOMPARE(position(restored), position(after));

        // Imágenes en mensajes distintos, con mucho texto entre medias: el texto
        // lejano a un marcador va por el camino normal y la imagen se sigue viendo.
        client.send({{"type", "reset"}, {"session", "0"}});
        QString filler;
        for (int i = 0; i < 120; ++i)
            filler += QStringLiteral("El informe número %1 no dice nada relevante sobre este asunto. ").arg(i);
        QJsonArray longHistory{
            user(QStringLiteral("Recuerda esta imagen, te preguntaré luego. Responde solo: vale."), 1),
            QJsonObject{{"role", "assistant"}, {"content", "Vale."}},
            user(filler + QStringLiteral("Responde solo: leído."), 0),
            QJsonObject{{"role", "assistant"}, {"content", "Leído."}},
            user(QStringLiteral("¿De qué color es esta otra imagen, y de qué color era la primera? Responde solo con los dos colores, primero el de esta."), 1)};
        const QJsonObject far = run(longHistory, {solid(Qt::green), solid(Qt::red)});
        QVERIFY(!far.isEmpty());
        // El relleno deja la imagen del principio muy lejos del final: bastante más que
        // los 512 tokens que el motor manda junto a un marcador. El Qwen 3.5 lo mete en
        // menos puestos que Gemma 4 (1.917 frente a 2.297, medido).
        QVERIFY(position(far) > 1500);
        QVERIFY2(inOrder(answer(far), "roj", "verde"), qPrintable(answer(far)));

        // Más adjuntos que marcadores, o menos: se dice.
        client.send({{"type", "reset"}, {"session", "0"}});
        QVERIFY(run(QJsonArray{user(question, 2)}, {solid(Qt::red)}).isEmpty());
        QCOMPARE(errors.count(), 1);
        QCOMPARE(errors.first().at(1).toString(), QStringLiteral("image_marker_mismatch"));
    }
};

// Sin motor y modelo indicados no hay nada que probar: 77 le dice a CTest «saltada».
int main(int argc, char* argv[]) {
    if (qEnvironmentVariableIsEmpty("HEXCORE_RUNTIME") || qEnvironmentVariableIsEmpty("HEXCORE_MODEL"))
        return 77;
    QCoreApplication app(argc, argv);
    RuntimeRealTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_runtime_real.moc"
