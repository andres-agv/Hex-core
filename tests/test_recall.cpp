// Buscar en las conversaciones anteriores: las palabras y las citas (`recall`),
// el índice de `ConversationStore`, la herramienta con una sesión de verdad y
// el motor de mentira, y que lo olvidado no vuelva por ahí.
#include <QElapsedTimer>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

#include "desk_home.hpp"
#include "hexcore/chat_session.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/memory/memory_service.hpp"
#include "hexcore/memory/recall.hpp"
#include "hexcore/memory_wiring.hpp"

using namespace hexcore;
using namespace hexcore::memory;

namespace {

PastTalk talk(qint64 conversation, const QString& asked, const QString& answered = {}) {
    PastTalk out;
    out.conversation = conversation;
    out.question = conversation * 100 + asked.size();
    out.title = QStringLiteral("Título");
    out.when = QDateTime(QDate(2026, 12, 3), QTime(12, 0));
    out.asked = asked;
    out.answered = answered;
    return out;
}

// Una conversación guardada de una pregunta y su respuesta. Devuelve la pregunta.
qint64 past(ConversationStore& store, const QString& asked, const QString& answered,
            const QString& mode = QStringLiteral("chat"), qint64* conversation = nullptr) {
    const qint64 id = store.createConversation(asked.left(40), QStringLiteral("qwen"), mode);
    const qint64 question = store.appendMessage(id, QStringLiteral("user"), asked);
    store.appendMessage(id, QStringLiteral("assistant"), answered);
    if (conversation)
        *conversation = id;
    return question;
}

QString recallCall(const QString& query, const QString& from = {}, const QString& to = {}) {
    return QStringLiteral("{\"name\":\"recall\",\"arguments\":{\"query\":\"%1\",\"from\":\"%2\",\"to\":\"%3\"}}")
        .arg(query, from, to);
}

struct Rig {
    ConversationStore conversations;
    MemoryStore memory;
    ChatSession chat;
    MemoryService service{&memory};

    bool open() {
        if (!conversations.open(QStringLiteral(":memory:")) || !memory.open(QStringLiteral(":memory:")))
            return false;
        chat.setStore(&conversations);
        attachMemory(chat, service, &conversations);
        return true;
    }
    bool start(const QStringList& calls, int context = 30000) {
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                   {"--bos", "<bos>", "--ctx", QString::number(context), "--tools", "--calls",
                    QLatin1Char('[') + calls.join(QLatin1Char(',')) + QLatin1Char(']'), "--aux-reply",
                    "{\"facts\":[]}"});
        return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 5000);
    }
    bool say(const QString& message) {
        chat.send(message);
        return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready && !service.working(); }, 5000);
    }
    QVariant last(int role) const {
        const auto* messages = const_cast<ChatSession&>(chat).messages();
        return messages->index(messages->rowCount() - 1).data(role);
    }
    QString answer() const { return last(MessageModel::TextRole).toString(); }
    QString recall(const QString& query, const QString& from = {}, const QString& to = {}) {
        return service.recall({query, {}, from, to, 0, 20000}).text;
    }
};

}

class RecallTest : public QObject {
    Q_OBJECT
private slots:
    // --- Palabras y citas ---

    void quedanLasPalabrasQueDicenDeQueVa_data() {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QStringList>("words");
        QTest::newRow("pregunta") << "¿Qué dijimos ayer de las recetas de pan?" << QStringList{"recetas", "pan"};
        QTest::newRow("inglés") << "what did I tell you about the car?" << QStringList{"car"};
        QTest::newRow("acentos") << "Íñigo celíaco" << QStringList{"inigo", "celiaco"};
        QTest::newRow("números") << "GTX 1080 v2" << QStringList{"gtx", "1080", "v2"};
        QTest::newRow("corriente con otra") << "el nombre del gato" << QStringList{"gato"};
        QTest::newRow("solo corriente") << "¿qué nombre dijimos?" << QStringList{"nombre"};
        QTest::newRow("solo relleno") << "¿de qué hablamos la semana pasada?" << QStringList{};
        QTest::newRow("vacía") << "" << QStringList{};
    }
    void quedanLasPalabrasQueDicenDeQueVa() {
        QFETCH(QString, query);
        QTEST(recallWords(query), "words");
    }

    // «consumo» encontraba «consulta», y el modelo contestaba con esa charla.
    void noBastaConQueEmpiecenIgual_data() {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QString>("said");
        QTest::addColumn<bool>("same");
        QTest::newRow("consumo/consulta") << "consumo" << "consulta con DuckDB" << false;
        QTest::newRow("capital/capítulos") << "capital" << "tiene capítulos cortos" << false;
        QTest::newRow("casa/casado") << "casa" << "está casado" << false;
        QTest::newRow("pan/pantalla") << "pan" << "sube la pantalla" << false;
        QTest::newRow("ram/rama") << "RAM" << "una rama de git" << false;
        QTest::newRow("hermana/hermano") << "hermana" << "mi hermano" << false;
        QTest::newRow("plural") << "recetas" << "una receta" << true;
        QTest::newRow("plural con e") << "canción" << "las canciones" << true;
        QTest::newRow("verbo y nombre") << "consumo" << "para consumir menos" << true;
        QTest::newRow("multa/multado") << "multa" << "me han multado" << true;
        QTest::newRow("dos formas") << "arreglaba" << "hay que arreglar" << true;
        QTest::newRow("compra/comprar") << "compra" << "quiero comprar" << true;
        QTest::newRow("inglés") << "printer" << "my printers" << true;
        QTest::newRow("acentos") << "calefacción" << "la CALEFACCION" << true;
    }
    void noBastaConQueEmpiecenIgual() {
        QFETCH(QString, query);
        QFETCH(QString, said);
        QFETCH(bool, same);
        QCOMPARE(wordsIn(said, recallWords(query)) > 0, same);
        // Y llega hasta el índice.
        Rig rig;
        QVERIFY(rig.open());
        past(rig.conversations, said, QStringLiteral("vale"));
        QCOMPARE(rig.recall(query).contains(QStringLiteral("You: \"vale\"")), same);
    }

    void primeroLoQueLlevaMasPalabras() {
        const QStringList words = recallWords(QStringLiteral("pan centeno masa madre"));
        const QList<PastTalk> best = bestTalks({talk(1, QStringLiteral("un pan cualquiera")),
                                                talk(2, QStringLiteral("pan de centeno"), QStringLiteral("con masa madre")),
                                                talk(3, QStringLiteral("masa madre de centeno")),
                                                talk(4, QStringLiteral("la empanada"))},
                                               words, 4);
        QCOMPARE(best.size(), 2);
        QCOMPARE(best.at(0).conversation, 2);
        QCOMPARE(best.at(1).conversation, 3);
    }

    // «RAM proyecto»: la que habla de la RAM, y no las mil de proyectos.
    void pesaMasLaPalabraRara() {
        const QStringList words{QStringLiteral("ram"), QStringLiteral("proyecto")};
        const QList<PastTalk> found{talk(1, QStringLiteral("el proyecto uno")), talk(2, QStringLiteral("la ram"))};
        QCOMPARE(bestTalks(found, words, 4).size(), 2);
        const QList<PastTalk> best = bestTalks(found, words, 4, {5.0, 0.5});
        QCOMPARE(best.size(), 1);
        QCOMPARE(best.first().conversation, 2);
    }

    void noMasDeDosDeLaMismaConversacion() {
        const QList<PastTalk> best = bestTalks({talk(1, QStringLiteral("pan uno")), talk(1, QStringLiteral("pan de dos")),
                                                talk(1, QStringLiteral("pan de los tres")), talk(2, QStringLiteral("pan"))},
                                               {QStringLiteral("pan")}, 4);
        QCOMPARE(best.size(), 3);
        QCOMPARE(best.last().conversation, 2);
    }

    void elTrozoEsDondeSaleLoBuscado() {
        const QString filler = QStringLiteral("palabras que no vienen al caso ").repeated(40);
        const QString text = filler + QStringLiteral("el horno a 230 grados para el centeno ") + filler;
        const QString piece = passage(text, {QStringLiteral("horno"), QStringLiteral("centeno")}, 200);
        QVERIFY2(piece.contains(QStringLiteral("horno a 230 grados para el centeno")), qPrintable(piece));
        QVERIFY(piece.startsWith(QChar(0x2026)) && piece.endsWith(QChar(0x2026)));
        QVERIFY(piece.size() <= 202);
        QCOMPARE(passage(QStringLiteral("corto\n\ny ya"), {}, 200), QStringLiteral("corto y ya"));
    }

    void noSePasaDelSitioQueHay() {
        const QList<PastTalk> many(4, talk(1, QStringLiteral("pan ").repeated(200)));
        QVERIFY(talksText(many, {QStringLiteral("pan")}, 900).size() <= 900);
        QVERIFY(talksText(many, {QStringLiteral("pan")}, 100).isEmpty());
    }

    // --- El índice ---

    void encuentraSinAcentosEnLasDosPartes() {
        ConversationStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        const qint64 one = past(store, QStringLiteral("¿Cómo hago pan de CENTENO?"), QStringLiteral("Con el horno a 230."));
        const qint64 two = past(store, QStringLiteral("¿A qué temperatura?"), QStringLiteral("El centenó, a 210 grados."));
        past(store, QStringLiteral("centeno en el agente"), QStringLiteral("hecho"), QStringLiteral("agent"));
        const QList<PastTalk> found = store.talksAbout({QStringLiteral("centen")}, false);
        QCOMPARE(found.size(), 2);
        QSet<qint64> questions;
        for (const PastTalk& t : found)
            questions.insert(t.question);
        QCOMPARE(questions, (QSet<qint64>{one, two}));
        QVERIFY(!found.first().answered.isEmpty() && found.first().when.isValid());
        // Todas en el mismo mensaje.
        QCOMPARE(store.talksAbout({QStringLiteral("pan"), QStringLiteral("centeno")}, true).size(), 1);
        QVERIFY(store.talksAbout({QStringLiteral("horno"), QStringLiteral("centeno")}, true).isEmpty());
        // Nada de lo que se escriba rompe la búsqueda.
        QVERIFY(store.talksAbout({QStringLiteral("\"*"), QStringLiteral("AND"), QStringLiteral("a:b(")}, false).isEmpty());
    }

    void loRaroPesaMas() {
        ConversationStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        for (int i = 0; i < 20; ++i)
            past(store, QStringLiteral("mi proyecto"), i == 3 ? QStringLiteral("la caldera") : QStringLiteral("vale"));
        const QList<double> weights =
            store.rarity({QStringLiteral("proyecto"), QStringLiteral("calder"), QStringLiteral("nunca"), QStringLiteral("*")});
        QCOMPARE(weights.size(), 4);
        QVERIFY(weights.at(0) > 0 && weights.at(1) > weights.at(0) * 2 && weights.at(2) > weights.at(1));
    }

    // Renombrada: esa palabra no se dijo dentro.
    void encuentraPorElTitulo() {
        Rig rig;
        QVERIFY(rig.open());
        qint64 conversation = 0;
        past(rig.conversations, QStringLiteral("Quiero ver Saturno"), QStringLiteral("Un reflector de 130 mm"),
             QStringLiteral("chat"), &conversation);
        QVERIFY(rig.conversations.renameConversation(conversation, QStringLiteral("Primer Telescópio (casa)")));
        const QString text = rig.recall(QStringLiteral("telescopios"));
        QVERIFY2(text.contains(QStringLiteral("reflector de 130")), qPrintable(text));
        TalkFilter filter;
        filter.except = conversation;
        QVERIFY(rig.conversations.talksAbout({QStringLiteral("telescop")}, false, filter).isEmpty());
        QVERIFY(rig.conversations.talksAbout({QStringLiteral("scopio")}, false).isEmpty());
    }

    void loOlvidadoTampocoVuelvePorElTitulo() {
        Rig rig;
        QVERIFY(rig.open());
        qint64 conversation = 0;
        past(rig.conversations, QStringLiteral("¿Qué vacunas tocan?"), QStringLiteral("La rabia"), QStringLiteral("chat"),
             &conversation);
        past(rig.conversations, QStringLiteral("¿Qué moto me compro?"), QStringLiteral("Una de 125"));
        QVERIFY(rig.conversations.renameConversation(conversation, QStringLiteral("Mi perro Toby")));
        QVERIFY(rig.recall(QStringLiteral("Toby")).contains(QStringLiteral("rabia")));
        QVERIFY(rig.service.add(QStringLiteral("Mi perro se llama Toby")));
        // El título no dice «llama»: con eso no basta para saber que es lo mismo.
        QCOMPARE(rig.conversations.messagesSaying({QStringLiteral("perro"), QStringLiteral("toby")}).size(), 1);
        QVERIFY(rig.conversations.renameConversation(conversation, QStringLiteral("Mi perro se llama Toby")));
        QVERIFY(rig.service.forget(rig.memory.facts(FactState::Confirmed).first().id));
        QCOMPARE(rig.memory.hiddenMessages().size(), 1);
        QVERIFY(!rig.recall(QStringLiteral("Toby")).contains(QStringLiteral("Mi perro")));
    }

    void elIndiceSigueALosMensajes() {
        ConversationStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        qint64 conversation = 0;
        const qint64 question = past(store, QStringLiteral("hola"), QString(), QStringLiteral("chat"), &conversation);
        QVERIFY(store.updateMessage(question + 1, QStringLiteral("el invernadero"), {}, true));
        QCOMPARE(store.talksAbout({QStringLiteral("invernadero")}, false).size(), 1);
        QVERIFY(store.updateMessage(question + 1, QStringLiteral("la huerta"), {}, true));
        QVERIFY(store.talksAbout({QStringLiteral("invernadero")}, false).isEmpty());
        QCOMPARE(store.talksAbout({QStringLiteral("huerta")}, false).size(), 1);
        TalkFilter here;
        here.except = conversation;
        QVERIFY(store.talksAbout({QStringLiteral("huerta")}, false, here).isEmpty());
        store.removeConversation(conversation);
        QVERIFY(store.talksAbout({QStringLiteral("huerta")}, false).isEmpty());
        QCOMPARE(store.conversations().size(), 0);
    }

    // Un fichero de antes del índice se indexa al abrirlo, sin cambiar de versión.
    void unFicheroDeAntesSeIndexaAlAbrirlo() {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("conversations.db"));
        {
            ConversationStore store;
            QVERIFY(store.open(path));
            past(store, QStringLiteral("mi moto pierde aceite"), QStringLiteral("Mira la junta."));
        }
        int version = 0;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("antes"));
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery query(db);
            for (const char* drop : {"DROP TRIGGER messages_fts_added", "DROP TRIGGER messages_fts_removed",
                                     "DROP TRIGGER messages_fts_changed", "DROP TABLE messages_fts"})
                QVERIFY(query.exec(QString::fromLatin1(drop)));
            QVERIFY(query.exec(QStringLiteral("PRAGMA user_version")) && query.next());
            version = query.value(0).toInt();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("antes"));
        QCOMPARE(version, 8);
        ConversationStore store;
        QVERIFY(store.open(path));
        QCOMPARE(store.talksAbout({QStringLiteral("aceite")}, false).size(), 1);
    }

    void leeUnSoloMensajeDeLaPersona() {
        ConversationStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        qint64 conversation = 0;
        const qint64 question = past(store, QStringLiteral("hola"), QStringLiteral("buenas"), QStringLiteral("chat"), &conversation);
        QCOMPARE(store.messageText(conversation, question), QStringLiteral("hola"));
        QVERIFY(store.messageText(conversation, question + 1).isEmpty());
        QVERIFY(store.messageText(conversation + 1, question).isEmpty());
    }

    void buscarEntreMilesEsInmediato() {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("conversations.db"));
        ConversationStore store;
        QVERIFY(store.open(path));
        const QString filler = QStringLiteral("texto largo de una respuesta cualquiera sobre cosas varias ").repeated(20);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("muchos"));
            db.setDatabaseName(path);
            QVERIFY(db.open() && db.transaction());
            QSqlQuery query(db);
            for (int c = 1; c <= 500; ++c) {
                query.exec(QStringLiteral("INSERT INTO conversations(title, model, created_at, updated_at) VALUES "
                                          "('t', 'm', '2026-12-01T10:00:00.000Z', '2026-12-01T10:00:00.000Z')"));
                const qint64 id = query.lastInsertId().toLongLong();
                query.prepare(QStringLiteral("INSERT INTO messages(conversation_id, role, text, created_at) "
                                             "VALUES (?, ?, ?, '2026-12-01T10:00:00.000Z')"));
                for (int m = 0; m < 40; ++m) {
                    query.addBindValue(id);
                    query.addBindValue(m % 2 ? QStringLiteral("assistant") : QStringLiteral("user"));
                    query.addBindValue(filler + (c == 250 && m == 7 ? QStringLiteral("berenjena") : QString()));
                    QVERIFY(query.exec());
                }
            }
            QVERIFY(db.commit());
        }
        QSqlDatabase::removeDatabase(QStringLiteral("muchos"));
        QElapsedTimer clock;
        clock.start();
        QCOMPARE(store.talksAbout({QStringLiteral("berenj")}, false).size(), 1);
        const qint64 rare = clock.restart();
        store.talksAbout({QStringLiteral("texto"), QStringLiteral("respuesta"), QStringLiteral("berenj")}, false);
        qInfo("20000 mensajes: %lld ms; con palabras que salen en todos, %lld ms", rare, clock.elapsed());
        QVERIFY(rare < 500);
    }

    // --- La herramienta ---

    void elModeloEncuentraLoQueSeHablo() {
        Rig rig;
        QVERIFY(rig.open());
        past(rig.conversations, QStringLiteral("Dame una receta de pan de centeno"),
             QStringLiteral("Hornea a 230 grados durante 40 minutos."));
        past(rig.conversations, QStringLiteral("¿Qué moto me compro?"), QStringLiteral("Una de 125."));
        QVERIFY(rig.start({recallCall(QStringLiteral("receta pan centeno"))}));
        QVERIFY(rig.say(QStringLiteral("¿A cuánto era el horno del pan aquel?")));
        const QString prompt = rig.answer();
        QVERIFY2(prompt.contains(QStringLiteral("remember;correct;forget;recall;")), qPrintable(prompt));
        QVERIFY2(prompt.contains(QStringLiteral("You: \"Hornea a 230 grados durante 40 minutos.\"")), qPrintable(prompt));
        QVERIFY(!prompt.contains(QStringLiteral("Una de 125")));
        const QVariantList used = rig.last(MessageModel::ToolsUsedRole).toList();
        QCOMPARE(used.size(), 1);
        QCOMPARE(used.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("recall"));
    }

    void deTresBusquedasSeHacenDos() {
        Rig rig;
        QVERIFY(rig.open());
        past(rig.conversations, QStringLiteral("uvas"), QStringLiteral("doce"));
        past(rig.conversations, QStringLiteral("peras"), QStringLiteral("cuatro"));
        past(rig.conversations, QStringLiteral("higos"), QStringLiteral("nueve"));
        QVERIFY(rig.start({recallCall(QStringLiteral("uvas")), recallCall(QStringLiteral("peras")),
                           recallCall(QStringLiteral("higos"))}));
        QVERIFY(rig.say(QStringLiteral("¿cuántas eran?")));
        const QString prompt = rig.answer();
        QVERIFY(prompt.contains(QStringLiteral("You: \"cuatro\"")));
        QVERIFY(!prompt.contains(QStringLiteral("You: \"nueve\"")));
        QVERIFY(prompt.contains(QStringLiteral("2 searches per message is the most")));
    }

    // «gato nombre» sacaba el nombre de otra cosa, y el modelo lo daba por el del gato.
    void unaPalabraCorrienteNoBasta() {
        Rig rig;
        QVERIFY(rig.open());
        past(rig.conversations, QStringLiteral("¿Qué nombre le pongo al motor?"), QStringLiteral("FARO es buen nombre"));
        QVERIFY(rig.recall(QStringLiteral("gato nombre")).startsWith(QStringLiteral("Nothing was found")));
        QVERIFY(rig.recall(QStringLiteral("nombre")).contains(QStringLiteral("FARO")));
    }

    // Si no sale a la primera, el modelo da otras palabras: también en una lista.
    void conOtrasPalabrasLoEncuentra_data() {
        QTest::addColumn<QString>("others");
        QTest::newRow("texto") << "\"moto furgoneta motor\"";
        QTest::newRow("lista") << "[\"moto\",\"furgoneta\",\"motor\"]";
    }
    void conOtrasPalabrasLoEncuentra() {
        QFETCH(QString, others);
        Rig rig;
        QVERIFY(rig.open());
        past(rig.conversations, QStringLiteral("La furgoneta no arranca"), QStringLiteral("Mira los calentadores"));
        QVERIFY(rig.start({recallCall(QStringLiteral("coche")),
                           QStringLiteral("{\"name\":\"recall\",\"arguments\":{\"query\":\"coche\",\"other_words\":%1}}")
                               .arg(others)}));
        QVERIFY(rig.say(QStringLiteral("¿Qué me dijiste del coche?")));
        const QString prompt = rig.answer();
        QVERIFY2(prompt.contains(QStringLiteral("with other_words filled in")), qPrintable(prompt));
        QVERIFY2(prompt.contains(QStringLiteral("You: \"Mira los calentadores\"")), qPrintable(prompt));
        // Ya no puede buscar más: no se le vuelve a pedir.
        QVERIFY(prompt.contains(QStringLiteral("tell the person that you do not find it")));
    }

    // Repetir las mismas no gasta la segunda búsqueda; insistir, sí.
    void lasMismasPalabrasNoCuentan() {
        Rig rig;
        QVERIFY(rig.open());
        past(rig.conversations, QStringLiteral("La furgoneta no arranca"), QStringLiteral("Mira los calentadores"));
        QVERIFY(rig.start({recallCall(QStringLiteral("coche rojo")), recallCall(QStringLiteral("coche")),
                           recallCall(QStringLiteral("furgoneta"))}));
        QVERIFY(rig.say(QStringLiteral("¿Qué me dijiste del coche?")));
        const QString prompt = rig.answer();
        QVERIFY2(prompt.contains(QStringLiteral("those are the words you already used")), qPrintable(prompt));
        QVERIFY2(prompt.contains(QStringLiteral("You: \"Mira los calentadores\"")), qPrintable(prompt));
    }

    void conPocoContextoNoEsta() {
        Rig rig;
        QVERIFY(rig.open());
        QVERIFY(rig.start({}, 4096));
        QVERIFY(rig.say(QStringLiteral("hola")));
        QVERIFY(!rig.answer().contains(QStringLiteral("recall")));
    }

    void sinEncontrarNadaLoDice() {
        Rig rig;
        QVERIFY(rig.open());
        QVERIFY(rig.recall(QStringLiteral("submarino")).startsWith(QStringLiteral("Nothing was found")));
        QVERIFY(rig.recall(QStringLiteral("¿qué dijimos ayer?")).startsWith(QStringLiteral("Error: not searched")));
        past(rig.conversations, QStringLiteral("el submarino"), QStringLiteral("amarillo"));
        QVERIFY(rig.recall(QStringLiteral("submarino")).contains(QStringLiteral("amarillo")));
        rig.service.setEnabled(false);
        QVERIFY(!rig.recall(QStringLiteral("submarino")).contains(QStringLiteral("amarillo")));
    }

    void porDias() {
        Rig rig;
        QVERIFY(rig.open());
        past(rig.conversations, QStringLiteral("el submarino"), QStringLiteral("amarillo"));
        const QString today = QDate::currentDate().toString(Qt::ISODate);
        const QString yesterday = QDate::currentDate().addDays(-1).toString(Qt::ISODate);
        QVERIFY(rig.recall({}, today, today).contains(QStringLiteral("- %1: \"el submarino\"").arg(today)));
        QVERIFY(rig.recall({}, yesterday, yesterday).startsWith(QStringLiteral("There are no earlier")));
        QVERIFY(rig.recall(QStringLiteral("submarino"), today).contains(QStringLiteral("amarillo")));
        QVERIFY(rig.recall(QStringLiteral("submarino"), {}, yesterday).startsWith(QStringLiteral("Nothing was found")));
    }

    // Con otras palabras que entonces: se le enseñan los títulos, sin lo olvidado.
    void sinEncontrarNadaEnsenaLosTitulos() {
        Rig rig;
        QVERIFY(rig.open());
        past(rig.conversations, QStringLiteral("la furgoneta no arranca"), QStringLiteral("los calentadores"));
        const QString today = QDate::currentDate().toString(Qt::ISODate);
        for (const QString& from : {QString(), today}) {
            const QString text = rig.recall(QStringLiteral("coche"), from);
            QVERIFY2(text.startsWith(QStringLiteral("Nothing was found")), qPrintable(text));
            QVERIFY(text.contains(QStringLiteral("- %1: \"la furgoneta no arranca\"").arg(today)));
            QVERIFY(!text.contains(QStringLiteral("calentadores")));
        }
        for (int i = 0; i < 100; ++i)
            past(rig.conversations, QStringLiteral("otra cosa número %1 ").arg(i).repeated(3), QStringLiteral("sí"));
        QVERIFY(rig.recall(QStringLiteral("coche")).size() <= 2400);
        QVERIFY(rig.service.forgetAll());
        QVERIFY(!rig.recall(QStringLiteral("coche")).contains(QStringLiteral("furgoneta")));
    }

    // --- Olvidar ---

    void loOlvidadoNoVuelve() {
        Rig rig;
        QVERIFY(rig.open());
        qint64 conversation = 0;
        const qint64 source = past(rig.conversations, QStringLiteral("Mi perro se llama Toby"),
                                   QStringLiteral("¡Qué bonito nombre!"), QStringLiteral("chat"), &conversation);
        past(rig.conversations, QStringLiteral("¿Te acuerdas?"), QStringLiteral("Sí, tu perro se llama Toby."));
        past(rig.conversations, QStringLiteral("¿Qué pienso le doy al perro?"), QStringLiteral("Uno de adulto."));
        const qint64 fact = rig.memory.addNote(QStringLiteral("Mi perro se llama Toby"), Section::About, false,
                                               FactOrigin::Extracted, 0, conversation, source);
        QVERIFY(rig.recall(QStringLiteral("Toby")).contains(QStringLiteral("Toby\"")));
        QVERIFY(rig.service.forget(fact));
        QVERIFY(rig.recall(QStringLiteral("Toby")).startsWith(QStringLiteral("Nothing was found")));
        // El resto de lo que se habló del perro sigue, y las conversaciones también.
        const QString rest = rig.recall(QStringLiteral("perro"));
        QVERIFY(rest.contains(QStringLiteral("Uno de adulto")) && !rest.contains(QStringLiteral("Toby")));
        const QString today = QDate::currentDate().toString(Qt::ISODate);
        QVERIFY(!rig.recall({}, today).contains(QStringLiteral("Toby")));
        QCOMPARE(rig.conversations.conversations().size(), 3);
    }

    // Pedir que se olvide lo vuelve a decir: ese mensaje tampoco se enseña.
    void pedirQueSeOlvideTampocoQueda() {
        Rig rig;
        QVERIFY(rig.open());
        QVERIFY(rig.memory.addNote(QStringLiteral("Mi perro se llama Toby"), Section::About, false,
                                   FactOrigin::Extracted, 0, 0, 0));
        QVERIFY(rig.start({}));
        QVERIFY(rig.say(QStringLiteral("olvida que mi perro se llama Toby")));
        QCOMPARE(rig.memory.facts(FactState::Confirmed).size(), 0);
        QVERIFY(rig.recall(QStringLiteral("Toby")).startsWith(QStringLiteral("Nothing was found")));
    }

    void olvidarloTodoCierraLoDeAntes() {
        Rig rig;
        QVERIFY(rig.open());
        past(rig.conversations, QStringLiteral("el submarino"), QStringLiteral("amarillo"));
        QTest::qWait(5);
        QVERIFY(rig.service.forgetAll());
        QVERIFY(rig.recall(QStringLiteral("submarino")).startsWith(QStringLiteral("Nothing was found")));
        QTest::qWait(5);
        past(rig.conversations, QStringLiteral("otro submarino"), QStringLiteral("rojo"));
        const QString found = rig.recall(QStringLiteral("submarino"));
        QVERIFY(found.contains(QStringLiteral("rojo")) && !found.contains(QStringLiteral("amarillo")));
    }

    void alBorrarLaConversacionNoQuedaNada() {
        Rig rig;
        QVERIFY(rig.open());
        qint64 conversation = 0;
        const qint64 question = past(rig.conversations, QStringLiteral("el submarino"), QStringLiteral("amarillo"),
                                     QStringLiteral("chat"), &conversation);
        rig.memory.hideMessage(question, conversation);
        QCOMPARE(rig.memory.hiddenMessages().size(), 1);
        rig.conversations.removeConversation(conversation);
        rig.service.conversationRemoved(conversation);
        QVERIFY(rig.memory.hiddenMessages().isEmpty());
        QVERIFY(rig.recall(QStringLiteral("submarino")).startsWith(QStringLiteral("Nothing was found")));
    }

    // Dicho en muchos mensajes, se esconden todos: ninguno se queda por un tope.
    void loOlvidadoSeEscondeEnTodosLosMensajes() {
        Rig rig;
        QVERIFY(rig.open());
        const int times = 800;
        for (int i = 0; i < times; ++i)
            past(rig.conversations, QStringLiteral("Mi perro se llama Byte, mensaje %1").arg(i), QStringLiteral("Vale"));
        QVERIFY(rig.service.add(QStringLiteral("Mi perro se llama Byte")));
        QCOMPARE(rig.conversations.messagesSaying({QStringLiteral("perro"), QStringLiteral("byte")}).size(), times);
        QElapsedTimer clock;
        clock.start();
        QVERIFY(rig.service.forget(rig.memory.facts(FactState::Confirmed).first().id));
        qInfo() << "olvidar" << times << "mensajes:" << clock.elapsed() << "ms";
        QCOMPARE(rig.memory.hiddenMessages().size(), times);
        QVERIFY(!rig.recall(QStringLiteral("perro Byte")).contains(QStringLiteral("mensaje")));
    }

    // Una frase corta y corriente no se lleva las charlas que no tienen que ver.
    void olvidarAlgoCortoNoEscondeLoDemas_data() {
        QTest::addColumn<QString>("fact");
        QTest::addColumn<QString>("said");
        QTest::newRow("té") << "Me gusta el té" << "Pues sí, te gusta el té verde";
        QTest::newRow("sol") << "Me gusta el sol" << "Te gusta mucho el sol";
        QTest::newRow("tv") << "Me gusta la tv" << "Te gusta la TV por la noche";
        QTest::newRow("mar") << "Me gusta ir al mar" << "Como te gusta el mar, a la playa";
    }
    void olvidarAlgoCortoNoEscondeLoDemas() {
        QFETCH(QString, fact);
        QFETCH(QString, said);
        Rig rig;
        QVERIFY(rig.open());
        past(rig.conversations, QStringLiteral("¿Qué submarino elijo?"),
             QStringLiteral("¿Te gustaría uno grande? Es la solución de Marcos, y solo en marzo."));
        past(rig.conversations, QStringLiteral("¿Qué hago hoy?"), said);
        QVERIFY(rig.service.add(fact));
        QVERIFY(rig.service.forget(rig.memory.facts(FactState::Confirmed).first().id));
        QCOMPARE(rig.memory.hiddenMessages().size(), 1);
        QVERIFY(rig.recall(QStringLiteral("submarino")).contains(QStringLiteral("grande")));
    }

    // Si lo dijo la respuesta, se esconde con su pregunta.
    void loQueRepiteLaRespuestaTambienSeEsconde() {
        Rig rig;
        QVERIFY(rig.open());
        const qint64 question = past(rig.conversations, QStringLiteral("¿Te acuerdas?"), QStringLiteral("Tu perro se llama Byte"));
        const auto places = rig.conversations.messagesSaying({QStringLiteral("perro"), QStringLiteral("byte")});
        QCOMPARE(places.size(), 1);
        QCOMPARE(places.first().message, question);
    }

    // En el disco: de una vez, y no una escritura por mensaje.
    void esconderMuchosEsUnaSolaEscritura() {
        QTemporaryDir dir;
        MemoryStore store;
        QVERIFY(store.open(dir.filePath(QStringLiteral("memory.db"))));
        QList<MessagePlace> places;
        for (int i = 1; i <= 800; ++i)
            places.append({i, 1});
        QElapsedTimer clock;
        clock.start();
        for (const MessagePlace& place : std::as_const(places))
            store.hideMessage(place.message + 1000, place.conversation);
        const qint64 loose = clock.restart();
        QVERIFY(store.hideMessages(places));
        qInfo() << "800 mensajes: sueltos" << loose << "ms; de una vez" << clock.elapsed() << "ms";
        QCOMPARE(store.hiddenMessages().size(), 1600);
    }
};

QTEST_MAIN(RecallTest)
#include "test_recall.moc"
