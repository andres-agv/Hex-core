// Pruebas de RuntimeRealTest: la memoria con el modelo de verdad. La lanza sola
// un script de fuera (`test_runtime_real memoriaConElModeloDeVerdad`) que lee sus
// líneas de qInfo, así que el texto de esas líneas no se toca.
#include "test_runtime_real.hpp"

// La memoria con el modelo de verdad: «recuerda que…» deja el hecho por un
// turno de fondo en la sesión «aux», ese turno no estropea el KV de la
// conversación (el turno siguiente reaprovecha el prefijo) y una
// conversación nueva lo sabe. HEXCORE_MEMORY_ONLY=1 corre solo esta.
void RuntimeRealTest::memoriaConElModeloDeVerdad() {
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
