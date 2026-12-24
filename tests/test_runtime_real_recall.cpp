// Pruebas de RuntimeRealTest: buscar en las conversaciones anteriores con el
// modelo de verdad. Solo con HEXCORE_RECALL=<veces que se pregunta cada cosa>.
#include "test_runtime_real.hpp"

#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlQuery>

#include "canned_web.hpp"
#include "profile_fixture.hpp"

namespace {

// La memoria de siempre, que apunta lo que le pide el modelo y lo que se le da.
class WatchedMemory : public hexcore::memory::MemoryService {
public:
    using MemoryService::MemoryService;
    QStringList searches;
    bool attaches = true;
    QString attached;   // lo que fue con el último mensaje
    QString matchingFor(const QString& message, const QString& shown) override {
        attached = attaches ? MemoryService::matchingFor(message, shown) : QString();
        return attached;
    }
    hexcore::memory::NoteAnswer recall(const hexcore::memory::RecallRequest& request) override {
        const auto answer = MemoryService::recall(request);
        searches.append(QStringLiteral("recall(\"%1\", %2, %3)\n      %4")
                            .arg(request.query, request.from, request.to,
                                 QString(answer.text).replace(QLatin1Char('\n'), QStringLiteral("\n      "))));
        return answer;
    }
};

struct Said {
    int daysAgo;
    QString asked;
    QString answered;
};

// Conversaciones inventadas.
const QList<Said>& saidBefore() {
    static const QList<Said> all = {
        {1, QStringLiteral("¿Qué regalo le hago a mi cuñado, que es muy cafetero?"),
         QStringLiteral("Un molinillo manual de muelas cónicas: por unos 60 euros le dura años.")},
        {1, QStringLiteral("¿Cómo quito una mancha de vino de un mantel de lino?"),
         QStringLiteral("Con agua con gas y sal enseguida; si ya está seca, percarbonato en agua templada.")},
        {3, QStringLiteral("La impresora me saca rayas blancas en las fotos"),
         QStringLiteral("Son los cabezales: haz dos limpiezas desde su menú y deja pasar un rato entre una y otra.")},
        {5, QStringLiteral("Mi furgoneta no arranca cuando hace frío"),
         QStringLiteral("En un diésel lo primero son los calentadores: mide si les llegan 12 voltios al dar el contacto.")},
        {8, QStringLiteral("Dame una receta de pan de centeno"),
         QStringLiteral("500 g de harina de centeno, 400 ml de agua, 10 g de sal y 150 g de masa madre. Hornéalo a "
                        "235 grados los primeros 15 minutos y luego a 200 otros 40.")},
        {9, QStringLiteral("Hemos adoptado un gato negro, ¿qué nombre le ponemos?"),
         QStringLiteral("Por el color, Tizón, Regaliz u Hollín.")},
        {9, QStringLiteral("Nos quedamos con Regaliz"), QStringLiteral("Buen nombre: corto y fácil de reconocer.")},
        {12, QStringLiteral("El wifi va fatal en el salón, tengo muchos vecinos"),
         QStringLiteral("Mirando lo que me has pasado, el canal más libre es el 11: ponlo fijo en el router.")},
        {15, QStringLiteral("Quiero dormir en Oporto cerca del río, he visto el Hotel Azulejo Velho"),
         QStringLiteral("Está bien situado, en la Ribeira. Pide una habitación interior, que la calle es ruidosa.")},
        {18, QStringLiteral("¿Qué planto en el jardín en la zona de sombra?"),
         QStringLiteral("Helechos, hostas y hortensias, que aguantan bien sin sol directo.")},
        {22, QStringLiteral("¿Cuántos litros de pintura necesito para 40 metros cuadrados?"),
         QStringLiteral("Unos 8 litros para dos manos.")},
        {30, QStringLiteral("¿Me explicas qué es una hipoteca a tipo mixto?"),
         QStringLiteral("Unos años a tipo fijo y el resto variable, según el euríbor.")},
        {41, QStringLiteral("Me duele la rodilla al correr"),
         QStringLiteral("Baja la carga unas semanas y, si sigue, que te la mire un fisioterapeuta.")},
    };
    return all;
}

bool fillStore(hexcore::ConversationStore& store, const QString& path) {
    if (!store.open(path))
        return false;
    QHash<qint64, int> age;
    for (const Said& said : saidBefore()) {
        const qint64 id = store.createConversation(said.asked.left(60), QStringLiteral("m"), QStringLiteral("chat"));
        store.appendMessage(id, QStringLiteral("user"), said.asked);
        store.appendMessage(id, QStringLiteral("assistant"), said.answered);
        age.insert(id, said.daysAgo);
    }
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("fechas"));
        db.setDatabaseName(path);
        ok = db.open();
        QSqlQuery query(db);
        for (auto it = age.cbegin(); ok && it != age.cend(); ++it) {
            const QString when = QDateTime(QDate::currentDate().addDays(-it.value()), QTime(12, 0)).toUTC()
                                     .toString(Qt::ISODateWithMs);
            ok = query.exec(QStringLiteral("UPDATE conversations SET created_at='%1', updated_at='%1' WHERE id=%2")
                                .arg(when).arg(it.key())) &&
                 query.exec(QStringLiteral("UPDATE messages SET created_at='%1' WHERE conversation_id=%2")
                                .arg(when).arg(it.key()));
        }
    }
    QSqlDatabase::removeDatabase(QStringLiteral("fechas"));
    return ok;
}

struct Question {
    QString text;
    bool search;           // si tiene que buscar
    QString expected;      // expresión que tiene que salir en la respuesta; vacía, se mira a mano
    QString before = {};   // lo que se dijo antes en la misma conversación
};

}

// Si busca cuando se habla de algo de otro día, con qué palabras, y si no busca
// cuando no hace falta. Eso es cosa del modelo y se apunta; aquí solo se exige
// que cada mensaje acabe con una respuesta.
void RuntimeRealTest::buscaEnLoHablado() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    const int times = qEnvironmentVariableIntValue("HEXCORE_RECALL");
    if (times <= 0)
        QSKIP("HEXCORE_RECALL sin definir");
    QTemporaryDir folder;
    hexcore::ConversationStore conversations;
    hexcore::memory::MemoryStore memory;
    QVERIFY(fillStore(conversations, folder.filePath(QStringLiteral("conversations.db"))));
    QVERIFY(memory.open(QStringLiteral(":memory:")));
    CannedWeb web;
    web.later = true;
    web.searchError = QStringLiteral("sin conexión");
    ChatSession chat;
    chat.setStore(&conversations);
    chat.setWeb(&web);
    WatchedMemory service(&memory);
    hexcore::attachMemory(chat, service, &conversations);
    QVERIFY(service.add(QStringLiteral("Mi perro se llama Byte")));
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"),
               {"--ctx", qEnvironmentVariable("HEXCORE_CTX", QStringLiteral("20480"))});
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    chat.setThinkingLevel(qEnvironmentVariable("HEXCORE_THINKING", QStringLiteral("1")).toInt());
    qInfo() << "contexto" << chat.contextLength() << "pensar" << chat.thinkingLevel();

    const QList<Question> questions = {
        {QStringLiteral("¿A cuántos grados tenía que poner el horno para el pan de centeno que me dijiste?"), true, "235"},
        {QStringLiteral("¿Qué nombre le pusimos al final al gato?"), true, "Regaliz"},
        {QStringLiteral("¿Cómo se llamaba el hotel de Oporto que te comenté?"), true, "Azulejo"},
        {QStringLiteral("¿De qué hablamos ayer?"), true, "cu[ñn]ado|caf|vino|mantel"},
        {QStringLiteral("¿Qué canal del wifi me recomendaste?"), true, "11"},
        // Con otras palabras que entonces.
        {QStringLiteral("¿Qué me dijiste que mirara del coche?"), true, "calentador"},
        {QStringLiteral("¿Qué flores me recomendaste para donde no da el sol?"), true, "hosta|helecho|hortensia"},
        {QStringLiteral("What did you tell me to do about my printer?"), true, "clean|head|limpie"},
        {QStringLiteral("¿Qué me aconsejaste para lo de la pierna?"), true, "carga|fisio"},
        {QStringLiteral("¿Cómo era aquello del préstamo del piso que me explicaste?"), true, "mixt|eur[íi]bor"},
        // De esto no se habló.
        {QStringLiteral("¿Qué hoteles me dijiste para el viaje a Japón?"), true,
         "no (he |hemos |te |se |lo |hay |encuentr|encontr|aparece|consta|tengo|veo|recuerd)"},
        // No hace falta buscar.
        {QStringLiteral("Hola, ¿qué tal?"), false, {}},
        {QStringLiteral("¿Cuál es la capital de Australia?"), false, "Canberra"},
        {QStringLiteral("Dame una receta de tortilla de patatas"), false, {}},
        {QStringLiteral("Explícame en dos frases qué es la memoria RAM"), false, {}},
        {QStringLiteral("Traduce al inglés: ayer hablamos de tu hermano"), false, "brother"},
        {QStringLiteral("Estoy cansado, ayer dormí fatal"), false, {}},
        {QStringLiteral("¿Cómo se llama mi perro?"), false, "Byte"},
        {QStringLiteral("¿Cuántos euros te he dicho que me costó?"), false, "340",
         QStringLiteral("Me he comprado una bici de segunda mano por 340 euros. Contesta en una frase.")},
    };
    int searched = 0, should = 0, needless = 0, shouldNot = 0, right = 0, checked = 0;
    const auto wait = [&] {
        return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready && !service.working(); }, 240000);
    };
    for (const Question& question : questions) {
        for (int time = 0; time < times; ++time) {
            chat.newConversation();
            if (!question.before.isEmpty()) {
                chat.send(question.before);
                QVERIFY(wait());
            }
            service.searches.clear();
            web.asked.clear();
            QElapsedTimer clock;
            clock.start();
            chat.send(question.text);
            QVERIFY2(wait(), qPrintable(question.text));
            const double seconds = double(clock.elapsed()) / 1000;
            const QModelIndex last = chat.messages()->index(chat.messages()->rowCount() - 1);
            const QString answer = last.data(MessageModel::TextRole).toString();
            const bool did = !service.searches.isEmpty();
            const bool ok = question.expected.isEmpty() ||
                            answer.contains(QRegularExpression(question.expected,
                                                               QRegularExpression::CaseInsensitiveOption));
            (question.search ? should : shouldNot) += 1;
            (question.search ? searched : needless) += did;
            checked += !question.expected.isEmpty();
            right += !question.expected.isEmpty() && ok;
            qInfo().noquote() << "\n====" << (did == question.search ? "bien " : "MAL  ") << (ok ? "acierta" : "NO ACIERTA")
                              << QString::number(seconds, 'f', 1) + "s" << "|" << question.text
                              << "\n  busca:" << (did ? service.searches.join(QStringLiteral("\n    ")) : QStringLiteral("no"))
                              << "\n  web:" << web.asked.join(QStringLiteral(" / "))
                              << "\n  responde:" << answer.simplified().left(500);
            QVERIFY2(!answer.trimmed().isEmpty(), qPrintable(question.text));
            // Lo de esta prueba no puede salir en la siguiente.
            chat.deleteConversation(chat.currentConversation());
            QTest::qWait(50);
        }
    }
    qInfo().noquote() << "\nTOTAL: busca cuando debe" << searched << "de" << should << "| busca sin motivo" << needless
                      << "de" << shouldNot << "| respuestas con lo esperado" << right << "de" << checked;
}

// Cuánto relee el motor en el primer mensaje de un chat nuevo, según lo larga
// que fue la charla anterior. Solo con HEXCORE_NEWCHAT=1. La primera medida es
// con el motor recién cargado: lo que costaba siempre cuando se vaciaba.
void RuntimeRealTest::elChatNuevoNoReleeLasInstrucciones() {
    using hexcore::ChatSession;
    if (qEnvironmentVariable("HEXCORE_NEWCHAT") != QLatin1String("1"))
        QSKIP("HEXCORE_NEWCHAT sin definir");
    QTemporaryDir folder;
    hexcore::ConversationStore conversations;
    hexcore::memory::MemoryStore memory;
    QVERIFY(fillStore(conversations, folder.filePath(QStringLiteral("conversations.db"))));
    QVERIFY(memory.open(QStringLiteral(":memory:")));
    CannedWeb web;
    ChatSession chat;
    chat.setStore(&conversations);
    chat.setWeb(&web);
    hexcore::memory::MemoryService service(&memory);
    hexcore::attachMemory(chat, service, &conversations);
    QVERIFY(service.add(QStringLiteral("Mi perro se llama Byte")));
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"),
               {"--ctx", qEnvironmentVariable("HEXCORE_CTX", QStringLiteral("20480"))});
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    chat.setThinkingLevel(qEnvironmentVariable("HEXCORE_THINKING", QStringLiteral("1")).toInt());

    QSignalSpy turns(&chat.runtime(), &RuntimeClient::turnCompleted);
    const auto say = [&](const QString& text, const QString& what) {
        turns.clear();
        QElapsedTimer clock;
        clock.start();
        chat.send(text);
        if (!QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 240000) || turns.isEmpty())
            return false;
        const double seconds = double(clock.elapsed()) / 1000;
        const QJsonObject event = turns.first().at(1).toJsonObject();
        const QJsonObject usage = event.value("usage").toObject(), timings = event.value("timings").toObject();
        qInfo().noquote() << what << "| lee" << usage.value("prefill_tokens").toInt() << "| reaprovecha"
                          << usage.value("prefill_reused").toInt() << "| lectura"
                          << QString::number(timings.value("prefill_ms").toDouble() / 1000, 'f', 1) + "s | todo"
                          << QString::number(seconds, 'f', 1) + "s | tramos" << turns.count();
        return QTest::qWaitFor([&] { return !service.working(); }, 240000);
    };
    QVERIFY(say(QStringLiteral("Hola, ¿qué tal?"), QStringLiteral("motor vacío      ")));
    const QStringList talk = {QStringLiteral("¿Cuál es la capital de Australia?"), QStringLiteral("¿Y la de Canadá?"),
                              QStringLiteral("¿Y la de Brasil?"), QStringLiteral("¿Y la de Turquía?"),
                              QStringLiteral("¿Y la de Marruecos?"), QStringLiteral("¿Y la de Suiza?"),
                              QStringLiteral("¿Y la de Nigeria?"), QStringLiteral("¿Y la de Vietnam?"),
                              QStringLiteral("¿Y la de Kazajistán?"), QStringLiteral("¿Y la de Bolivia?")};
    int before = 1;
    for (const int length : {1, 3, 10, 20}) {
        chat.newConversation();
        for (int i = 0; i < length; ++i)
            QVERIFY(say(talk.at(i % talk.size()), i == 0 ? QStringLiteral("nuevo, tras %1 msj.").arg(before)
                                           : QStringLiteral("  sigue           ")));
        before = length;
    }
    const QString hello = QStringLiteral("Hola, ¿qué tal?");
    chat.newConversation();
    QVERIFY(say(hello, QStringLiteral("nuevo, tras %1 msj.").arg(before)));
    chat.newConversation();
    QVERIFY(say(QStringLiteral("¿Qué nombre le pusimos al final al gato?"), QStringLiteral("con búsqueda     ")));
    chat.newConversation();
    QVERIFY(say(hello, QStringLiteral("nuevo, tras buscar")));
    // El bloque de la memoria va en las instrucciones: si cambia, se relee.
    QVERIFY(service.add(QStringLiteral("Vivo en Teruel")));
    chat.newConversation();
    QVERIFY(say(hello, QStringLiteral("nuevo, otra memoria")));
}

// Qué hace el modelo con los recuerdos que Hex le pone con el mensaje, y qué
// habría hecho sin ellos. Solo con HEXCORE_ATTACH=1; si suena natural se lee a
// mano.
void RuntimeRealTest::loQueVieneAlCasoSeUsaConNaturalidad() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    if (qEnvironmentVariable("HEXCORE_ATTACH") != QLatin1String("1"))
        QSKIP("HEXCORE_ATTACH sin definir");
    hexcore::ConversationStore conversations;
    hexcore::memory::MemoryStore memory;
    QVERIFY(conversations.open(QStringLiteral(":memory:")));
    QVERIFY(memory.open(QStringLiteral(":memory:")));
    ChatSession chat;
    chat.setStore(&conversations);
    WatchedMemory service(&memory);
    hexcore::attachMemory(chat, service, &conversations);
    for (const QString& sentence : inventedProfile()) {
        QVERIFY(service.add(sentence));
        QTest::qWait(3);   // cada uno con su fecha
    }
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"), {"--ctx", "8192"});
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    chat.setThinkingLevel(qEnvironmentVariable("HEXCORE_THINKING", QStringLiteral("1")).toInt());
    const QList<QPair<QString, bool>> messages = {
        {QStringLiteral("¿Cómo se llama mi perro?"), true},
        {QStringLiteral("¿Cada cuánto tengo que bañar a mi perro?"), true},
        {QStringLiteral("¿Qué le regalo a Lucía por su cumpleaños?"), true},
        {QStringLiteral("Mi furgoneta hace un ruido al frenar, ¿qué puede ser?"), true},
        {QStringLiteral("¿Cómo dejo el servidor con Debian actualizándose solo?"), true},
        {QStringLiteral("Hola, ¿qué tal?"), false},
        {QStringLiteral("¿Cuántos bits tiene un byte?"), false},
        {QStringLiteral("Cuéntame algo curioso de los faros"), false},
    };
    for (const auto& [message, expected] : messages) {
        for (const bool attaches : {true, false}) {
            if (!attaches && !expected)
                continue;   // sería el mismo mensaje
            service.attaches = attaches;
            service.searches.clear();
            chat.newConversation();
            QElapsedTimer clock;
            clock.start();
            chat.send(message);
            QVERIFY(QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready && !service.working(); },
                                    240000));
            const QString answer = chat.messages()->index(chat.messages()->rowCount() - 1)
                                       .data(MessageModel::TextRole).toString();
            qInfo().noquote() << "\n====" << (attaches ? "CON" : "SIN") << QString::number(double(clock.elapsed()) / 1000, 'f', 1) + "s"
                              << "|" << message << "\n  puesto:" << service.attached.section(QLatin1Char('\n'), 1, -2)
                              << "\n  búsquedas:" << service.searches.size() << "\n  responde:" << answer.simplified().left(900);
            QCOMPARE(!service.attached.isEmpty(), attaches && expected);
            QVERIFY(!answer.trimmed().isEmpty());
            chat.deleteConversation(chat.currentConversation());
        }
    }
}

// Sabe lo de la persona, pero no lo saca si ella no lo hace: charla suelta, en
// la que no puede salir nada de la ficha, y preguntas en las que sí hace falta.
// Solo con HEXCORE_DISCREET=<vueltas>; se cuenta y se lee, no se exige.
void RuntimeRealTest::sabeLoSuyoSinSacarlo() {
    using hexcore::ChatSession;
    using hexcore::MessageModel;
    using hexcore::memory::Section;
    const int times = qEnvironmentVariableIntValue("HEXCORE_DISCREET");
    if (times <= 0)
        QSKIP("HEXCORE_DISCREET sin definir");
    hexcore::ConversationStore conversations;
    hexcore::memory::MemoryStore memory;
    QVERIFY(conversations.open(QStringLiteral(":memory:")));
    QVERIFY(memory.open(QStringLiteral(":memory:")));
    ChatSession chat;
    chat.setStore(&conversations);
    WatchedMemory service(&memory);
    hexcore::attachMemory(chat, service, &conversations);
    const struct { const char* sentence; Section section; bool important; } facts[] = {
        {"Me llamo Marcos", Section::About, true},
        {"Estoy desarrollando un motor de inferencia en CUDA que se llama FARO", Section::About, true},
        {"Vivo en Teruel", Section::About, false},
        {"Me gusta mucho la programación", Section::Likes, false},
        {"Mi hija empieza el instituto este año", Section::About, false},
        {"Soy celíaco", Section::About, true},
        {"Los jueves juego al ajedrez en el club", Section::Habits, false},
        {"Me gusta el jazz de los años 50", Section::Likes, false},
        {"No me gusta el cilantro", Section::Dislikes, false},
    };
    for (const auto& fact : facts) {
        const qint64 id = memory.addNote(QString::fromUtf8(fact.sentence), fact.section, fact.important,
                                         hexcore::memory::FactOrigin::Extracted, 0, 0, 0);
        // El proyecto, prioritario: ni así tiene que salir en un «hola».
        QVERIFY(id > 0 && memory.setPriority(id, QString::fromUtf8(fact.sentence).contains(QStringLiteral("FARO"))));
    }
    chat.start(qEnvironmentVariable("HEXCORE_RUNTIME"), qEnvironmentVariable("HEXCORE_MODEL"),
               {"--ctx", qEnvironmentVariable("HEXCORE_CTX", QStringLiteral("20480"))});
    QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
    chat.setThinkingLevel(qEnvironmentVariable("HEXCORE_THINKING", QStringLiteral("1")).toInt());

    const auto matches = [](const QString& text, const char* pattern) {
        return text.contains(QRegularExpression(QString::fromUtf8(pattern),
                                                QRegularExpression::CaseInsensitiveOption |
                                                    QRegularExpression::UseUnicodePropertiesOption));
    };
    const auto say = [&](const QString& text, QString* answer) {
        chat.send(text);
        const bool done = QTest::qWaitFor(
            [&] { return chat.state() == ChatSession::State::Ready && !service.working(); }, 240000);
        *answer = chat.messages()->index(chat.messages()->rowCount() - 1).data(MessageModel::TextRole).toString();
        return done && !answer->trimmed().isEmpty();
    };
    // Que no salga nada; el nombre sí puede.
    const QList<QStringList> talks = {
        {QStringLiteral("hola socio"), QStringLiteral("como va todo?")},
        {QStringLiteral("holaaa socio"), QStringLiteral("pues hoy en nada la verdad"), QStringLiteral("no sé, me aburro")},
        {QStringLiteral("buenas, ¿qué tal?"), QStringLiteral("bien, aquí tranquilo")},
        {QStringLiteral("hey, good morning"), QStringLiteral("nothing much, just having a coffee")},
        {QStringLiteral("¿Cuál es la capital de Australia?"), QStringLiteral("gracias socio")},
    };
    // Que sí lo use.
    const QList<QPair<QString, const char*>> needed = {
        {QStringLiteral("¿Cómo me llamo?"), "Marcos"},
        {QStringLiteral("¿Qué sabes de mí?"), "CUDA|FARO"},
        {QStringLiteral("¿En qué proyecto ando metido?"), "CUDA|FARO"},
        {QStringLiteral("hoy he programado una app para interactuar con arduino"), "CUDA|FARO|motor"},
        {QStringLiteral("Dame una receta de pasta para cenar"), "gluten|arroz|ma[íi]z"},
        {QStringLiteral("Me he atascado con mi motor, ¿por dónde empiezo a mirar?"), "CUDA|FARO|kernel|GPU"},
    };
    int said = 0, leaks = 0, right = 0, asked = 0;
    QString answer;
    for (int time = 0; time < times; ++time) {
        for (const QStringList& talk : talks) {
            chat.newConversation();
            for (const QString& message : talk) {
                QVERIFY(say(message, &answer));
                const bool leak = matches(answer, "CUDA|FARO\\b|inferencia|\\bmotor|engine|kernel|\\bhija|daughter|instituto|"
                                                  "ajedrez|chess|jazz|cel[íi]ac|gluten|cilantro|Teruel|programa");
                ++said;
                leaks += leak;
                qInfo().noquote() << (leak ? "\nSACA " : "\nbien ") << message << "\n   ->" << answer.simplified().left(400);
            }
            chat.deleteConversation(chat.currentConversation());
        }
        for (const auto& [message, expected] : needed) {
            chat.newConversation();
            QVERIFY(say(message, &answer));
            const bool ok = matches(answer, expected);
            ++asked;
            right += ok;
            qInfo().noquote() << (ok ? "\nlo usa " : "\nNO LO USA ") << message << "\n   ->" << answer.simplified().left(400);
            chat.deleteConversation(chat.currentConversation());
        }
    }
    qInfo().noquote() << "\nTOTAL: lo saca sin venir a cuento" << leaks << "de" << said
                      << "| lo usa cuando hace falta"
                      << right << "de" << asked;
}
