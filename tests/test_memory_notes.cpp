// La ficha de la persona: las reglas de las notas (`note_rules`) y las
// herramientas `remember` y `forget`, con una sesión de verdad y el motor de
// mentira, que escribe las llamadas que se le digan en `--calls`.
#include <QSignalSpy>
#include <QTest>

#include "desk_home.hpp"
#include "hexcore/chat_session.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/memory/memory_context.hpp"
#include "hexcore/memory/memory_service.hpp"
#include "hexcore/memory/note_rules.hpp"
#include "hexcore/memory/spelling.hpp"
#include "hexcore/memory_wiring.hpp"

using namespace hexcore;
using namespace hexcore::memory;

namespace {

Fact said(const QString& sentence, qint64 id = 1) {
    Fact fact;
    fact.id = id;
    fact.subject = QStringLiteral("nota");
    fact.sentence = sentence;
    fact.state = FactState::Confirmed;
    return fact;
}

QString remember(const QString& quote, const QString& section = QStringLiteral("about"),
                 const QString& importance = QStringLiteral("normal"), const QString& replaces = {}) {
    return QStringLiteral("{\"name\":\"remember\",\"arguments\":{\"quote\":\"%1\",\"section\":\"%2\","
                          "\"importance\":\"%3\",\"replaces\":\"%4\"}}").arg(quote, section, importance, replaces);
}

QString correct(const QString& sentence) {
    return QStringLiteral("{\"name\":\"correct\",\"arguments\":{\"sentence\":\"%1\"}}").arg(sentence);
}

QString forget(const QString& what) {
    return QStringLiteral("{\"name\":\"forget\",\"arguments\":{\"what\":\"%1\"}}").arg(what);
}

struct Rig {
    ConversationStore conversations;
    MemoryStore memory;
    ChatSession chat;
    MemoryService service{&memory};

    bool start(const QStringList& calls, int context = 30000) {
        if (!conversations.open(QStringLiteral(":memory:")) || !memory.open(QStringLiteral(":memory:")))
            return false;
        chat.setStore(&conversations);
        attachMemory(chat, service, &conversations);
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
    QList<Fact> kept() const { return memory.facts(FactState::Confirmed); }
    QString answer() const {
        const auto* messages = const_cast<ChatSession&>(chat).messages();
        return messages->index(messages->rowCount() - 1).data(MessageModel::TextRole).toString();
    }
};

}

class MemoryNotesTest : public QObject {
    Q_OBJECT
private slots:
    // --- Reglas ---

    void laFraseSonPalabrasDeLaPersona_data() {
        QTest::addColumn<QString>("quote");
        QTest::addColumn<QString>("message");
        QTest::addColumn<QString>("sentence");
        QTest::newRow("tal cual") << "soy celíaco" << "¿Qué ceno hoy, que soy celíaco?" << "soy celíaco";
        QTest::newRow("inventada") << "vive en Bilbao" << "Soy celíaco" << "";
        QTest::newRow("traducida") << "I am celiac" << "Soy celíaco" << "";
        QTest::newRow("sin el no") << "me gusta el cilantro" << "Pues no me gusta el cilantro" << "Pues no me gusta el cilantro";
        QTest::newRow("no de otro trozo") << "vivo en Oviedo" << "Ya no vivo en Gijón, vivo en Oviedo" << "vivo en Oviedo";
        QTest::newRow("una palabra") << "vegetariana" << "Hola. Soy vegetariana." << "Soy vegetariana";
        QTest::newRow("con la petición") << "Recuerda que soy zurdo" << "Recuerda que soy zurdo." << "soy zurdo";
        QTest::newRow("sin la errata") << "tengo 37 años" << "recuerda que tengo 37 alños" << "tengo 37 años";
        QTest::newRow("sin la errata, con la petición") << "recuerda que tengo 37 años" << "recuerda que tengo 37 alños"
                                                        << "tengo 37 años";
        QTest::newRow("otro número") << "tengo 38 años" << "tengo 37 alños" << "tengo 37 alños";
        QTest::newRow("otro nombre") << "mi perro se llama Bite" << "Mi perro se llama Byte" << "Mi perro se llama Byte";
        QTest::newRow("errata sin el no") << "me gusta el cilantro" << "No me gusta el clantro" << "No me gusta el clantro";
        QTest::newRow("vacía") << "" << "Soy celíaco" << "";
    }
    void laFraseSonPalabrasDeLaPersona() {
        QFETCH(QString, quote);
        QFETCH(QString, message);
        QTEST(noteSentence(quote, message), "sentence");
    }

    void soloCambianLasErratas_data() {
        QTest::addColumn<QString>("written");
        QTest::addColumn<QString>("fixed");
        QTest::addColumn<bool>("ok");
        QTest::newRow("de más") << "tengo 37 alños" << "tengo 37 años" << true;
        QTest::newRow("de menos") << "me gsta el jazz" << "Me gusta el jazz" << true;
        QTest::newRow("bailadas") << "se que soy zurdo, creo qeu si" << "sé que soy zurdo, creo que sí" << true;
        QTest::newRow("cambiada") << "bivo en un pueblo" << "vivo en un pueblo" << true;
        QTest::newRow("acentos") << "soy celiaco" << "soy celíaco" << true;
        QTest::newRow("pegadas") << "meencanta el jazz" << "me encanta el jazz" << true;
        QTest::newRow("en mayúsculas") << "TENGO 37 ALÑOS" << "tengo 37 años" << true;
        QTest::newRow("en inglés") << "I liek jazz" << "I like jazz" << true;
        QTest::newRow("número") << "tengo 37 años" << "tengo 38 años" << false;
        QTest::newRow("número en letra") << "mi padre tiene sesenta" << "mi padre tiene setenta" << false;
        QTest::newRow("nombre") << "mi perro se llama Byte" << "mi perro se llama Bite" << false;
        QTest::newRow("el no") << "no me gusta el jazz" << "me gusta el jazz" << false;
        QTest::newRow("género") << "tengo un hijo" << "tengo un hija" << false;
        QTest::newRow("plural") << "mi hijo juega" << "mi hijos juega" << false;
        QTest::newRow("otra palabra") << "vivo con mi madre" << "vivo con mi padre" << false;
        QTest::newRow("lo contrario") << "soy hipertenso" << "soy hipotenso" << false;
        QTest::newRow("de más de una") << "soy tolerante" << "soy intolerante" << false;
        QTest::newRow("algo añadido") << "soy celíaco" << "soy celíaco y zurdo" << false;
    }
    void soloCambianLasErratas() {
        QFETCH(QString, written);
        QFETCH(QString, fixed);
        QTEST(respells(fixed, written), "ok");
    }

    void cadaCosaEnSuApartado() {
        QCOMPARE(guessSection(QStringLiteral("Soy celíaco")), Section::About);
        QCOMPARE(guessSection(QStringLiteral("a mi hijo no le gusta el pescado")), Section::About);
        QCOMPARE(guessSection(QStringLiteral("suelo cenar tarde")), Section::Habits);
        QCOMPARE(guessSection(QStringLiteral("me encanta el jazz")), Section::Likes);
        QCOMPARE(guessSection(QStringLiteral("no me gusta el cilantro")), Section::Dislikes);
        QCOMPARE(guessSection(QStringLiteral("I don't like coriander")), Section::Dislikes);
        QCOMPARE(guessSection(QStringLiteral("el lunes hay médico")), Section::None);
        // El modelo confunde lo que gusta con lo que no; en lo demás manda él.
        QCOMPARE(settledSection(Section::Likes, QStringLiteral("no me gusta el cilantro")), Section::Dislikes);
        QCOMPARE(settledSection(Section::Habits, QStringLiteral("soy de cenar tarde")), Section::Habits);
        QCOMPARE(settledSection(Section::None, QStringLiteral("me encanta el jazz")), Section::Likes);
    }

    void sabeSiDosFrasesDicenLoMismo() {
        QVERIFY(sameNote(QStringLiteral("soy celíaco"), QStringLiteral("Soy celiaco.")));
        QVERIFY(!sameNote(QStringLiteral("me gusta el jazz"), QStringLiteral("no me gusta el jazz")));
        QVERIFY(!sameNote(QStringLiteral("me gusta el jazz"), QStringLiteral("a mi hermana le gusta el jazz")));
    }

    // Olvidar pide las dos cosas: hablar de ello y dejarlo atrás.
    void soloSeOlvidaLoQueLaPersonaDejaAtras() {
        const Fact dog = said(QStringLiteral("mi perro se llama Byte"));
        QVERIFY(letsGo(QStringLiteral("Lo de mi perro ya no hace falta"), dog));
        QVERIFY(letsGo(QStringLiteral("You can delete the thing about Byte"), dog));
        QVERIFY(!letsGo(QStringLiteral("Mi perro está malo"), dog));
        QVERIFY(!letsGo(QStringLiteral("Olvida lo de Python"), dog));
    }

    void elBloqueVaPorApartados() {
        Fact who = said(QStringLiteral("soy celíaco"), 1), like = said(QStringLiteral("me gusta el jazz"), 2);
        who.section = Section::About;
        who.important = true;
        like.section = Section::Likes;
        like.confirmedAt = QDateTime::currentDateTime();
        who.confirmedAt = like.confirmedAt.addDays(-30);
        const QString text = memoryBlock({like, who}, 2000).text;
        QVERIFY2(text.contains(QStringLiteral("Who they are:\n- They said on ")), qPrintable(text));
        QVERIFY(text.indexOf(QStringLiteral("celíaco")) < text.indexOf(QStringLiteral("What they like:")));
        QVERIFY(!text.contains(QStringLiteral("Their habits:")));
        // Si no caben los dos, el importante aunque sea más viejo.
        QCOMPARE(memoryBlock({like, who}, 50).used, QList<qint64>{1});
    }

    // --- La herramienta ---

    // Sin pedirlo: el modelo lo apunta, en su apartado, y sale el disquete.
    void elModeloApuntaLoQueCompensa() {
        Rig rig;
        QVERIFY(rig.start({remember(QStringLiteral("soy celíaco"), QStringLiteral("about"), QStringLiteral("important"))}));
        QVERIFY(rig.say(QStringLiteral("¿Qué puedo cenar? Es que soy celíaco.")));
        QCOMPARE(rig.kept().size(), 1);
        const Fact fact = rig.kept().first();
        QCOMPARE(fact.sentence, QStringLiteral("soy celíaco"));
        QCOMPARE(fact.section, Section::About);
        QVERIFY(fact.important);
        QVERIFY(!fact.priority);  // eso solo lo marca la persona
        QCOMPARE(fact.origin, FactOrigin::Extracted);
        QTRY_VERIFY(rig.chat.messages()->index(0).data(MessageModel::RememberedRole).toBool());
        QVERIFY2(rig.answer().contains(QStringLiteral("You keep a profile of the person")), qPrintable(rig.answer()));
        QVERIFY2(rig.answer().contains(QStringLiteral("Kept in the profile: \"soy celíaco\"")), qPrintable(rig.answer()));
    }

    // Pidiéndolo: si ya lo apuntó él, la red no lo guarda otra vez.
    void loPedidoNoSeGuardaDosVeces() {
        Rig rig;
        QVERIFY(rig.start({remember(QStringLiteral("no me gusta el cilantro"), QStringLiteral("likes"))}));
        QVERIFY(rig.say(QStringLiteral("Recuerda que no me gusta el cilantro")));
        QCOMPARE(rig.kept().size(), 1);
        QCOMPARE(rig.kept().first().section, Section::Dislikes);
        QCOMPARE(rig.kept().first().origin, FactOrigin::Explicit);
    }

    // Y si no usa la herramienta, la red lo guarda.
    void siElModeloNoLoApuntaLoGuardaHex() {
        Rig rig;
        QVERIFY(rig.start({}));
        QVERIFY(rig.say(QStringLiteral("Recuerda que no me gusta el cilantro")));
        QTRY_COMPARE(rig.kept().size(), 1);
        QCOMPARE(rig.kept().first().section, Section::Dislikes);
    }

    void loInventadoNoEntra() {
        Rig rig;
        QVERIFY(rig.start({remember(QStringLiteral("vive en Bilbao"))}));
        QVERIFY(rig.say(QStringLiteral("Soy celíaco")));
        QVERIFY(rig.kept().isEmpty());
        QVERIFY(rig.answer().contains(QStringLiteral("those are not words of the person")));
    }

    void comoMuchoDosPorMensaje() {
        Rig rig;
        QVERIFY(rig.start({remember(QStringLiteral("soy celíaco")), remember(QStringLiteral("vivo en Oviedo")),
                           remember(QStringLiteral("tengo dos gatos"))}));
        QVERIFY(rig.say(QStringLiteral("Soy celíaco. Vivo en Oviedo. Tengo dos gatos.")));
        QCOMPARE(rig.kept().size(), 2);
    }

    void loNuevoSustituyeALoViejo() {
        Rig rig;
        QVERIFY(rig.start({remember(QStringLiteral("ahora trabajo en Vigo"), QStringLiteral("about"),
                                    QStringLiteral("normal"), QStringLiteral("trabajo en Oviedo"))}));
        const qint64 old = rig.memory.addNote(QStringLiteral("trabajo en Oviedo"), Section::About, false,
                                              FactOrigin::Extracted, 0, 0, 0);
        QVERIFY(rig.service.setPriority(old, true));
        QVERIFY(rig.say(QStringLiteral("Al final ahora trabajo en Vigo")));
        QCOMPARE(rig.kept().size(), 1);
        QCOMPARE(rig.kept().first().sentence, QStringLiteral("ahora trabajo en Vigo"));
        QVERIFY(rig.kept().first().priority);
        QCOMPARE(rig.memory.fact(old).state, FactState::Superseded);
    }

    // Lo viejo del que el mensaje no habla no se toca.
    void noSustituyeLoQueNoVieneACuento() {
        Rig rig;
        QVERIFY(rig.start({remember(QStringLiteral("soy celíaco"), QStringLiteral("about"), QStringLiteral("normal"),
                                    QStringLiteral("mi perro se llama Byte"))}));
        rig.memory.addNote(QStringLiteral("mi perro se llama Byte"), Section::About, false, FactOrigin::Extracted, 0, 0, 0);
        QVERIFY(rig.say(QStringLiteral("Soy celíaco")));
        QCOMPARE(rig.kept().size(), 2);
    }

    // Al apuntar, sin la errata.
    void apuntaSinLaErrata() {
        Rig rig;
        QVERIFY(rig.start({remember(QStringLiteral("tengo 37 años"))}));
        QVERIFY(rig.say(QStringLiteral("recuerda que tengo 37 alños")));
        QCOMPARE(rig.kept().size(), 1);
        QCOMPARE(rig.kept().first().sentence, QStringLiteral("tengo 37 años"));
    }

    // Y la que ya estaba, a petición: sigue siendo la misma nota.
    void corrigeLaQueYaEstaba() {
        Rig rig;
        QVERIFY(rig.start({correct(QStringLiteral("tengo 37 años"))}));
        const qint64 id = rig.memory.addNote(QStringLiteral("tengo 37 alños"), Section::About, true,
                                             FactOrigin::Explicit, 0, 0, 0);
        QVERIFY(rig.say(QStringLiteral("¿no puedes corregirlo?")));
        QCOMPARE(rig.kept().size(), 1);
        const Fact fact = rig.kept().first();
        QCOMPARE(fact.id, id);
        QCOMPARE(fact.sentence, QStringLiteral("tengo 37 años"));
        QCOMPARE(fact.quote, QStringLiteral("tengo 37 años"));
        QCOMPARE(fact.origin, FactOrigin::Explicit);
        QVERIFY(fact.important);
        QVERIFY2(rig.answer().contains(QStringLiteral("Corrected in the profile")), qPrintable(rig.answer()));
    }

    // Un nombre solo cambia si la persona dice cuál es al pedirlo.
    void unNombreSoloSiLoDiceLaPersona() {
        for (const bool told : {false, true}) {
            Rig rig;
            QVERIFY(rig.start({correct(QStringLiteral("mi perro se llama Bite"))}));
            rig.memory.addNote(QStringLiteral("mi perro se llama Byte"), Section::About, false, FactOrigin::Explicit,
                               0, 0, 0);
            QVERIFY(rig.say(told ? QStringLiteral("Corrígelo: es Bite") : QStringLiteral("Está mal, corrígelo")));
            QCOMPARE(rig.kept().size(), 1);
            QCOMPARE(rig.kept().first().sentence, told ? QStringLiteral("mi perro se llama Bite")
                                                       : QStringLiteral("mi perro se llama Byte"));
        }
    }

    void siNoSabeCualNoCorrige() {
        Rig rig;
        QVERIFY(rig.start({correct(QStringLiteral("me gusta el jazz"))}));
        for (const QString& sentence : {QStringLiteral("me gusta el jaz"), QStringLiteral("me gsta el jazz")})
            QVERIFY(rig.memory.addNote(sentence, Section::Likes, false, FactOrigin::Explicit, 0, 0, 0));
        QVERIFY(rig.say(QStringLiteral("Corrige lo del jazz")));
        QCOMPARE(rig.kept().size(), 2);
        QVERIFY(rig.answer().contains(QStringLiteral("more than one sentence")));
    }

    void olvidaLoQueLaPersonaDejaAtras() {
        Rig rig;
        QVERIFY(rig.start({forget(QStringLiteral("mi perro se llama Byte"))}));
        rig.memory.addNote(QStringLiteral("mi perro se llama Byte"), Section::About, false, FactOrigin::Extracted, 0, 0, 0);
        QVERIFY(rig.say(QStringLiteral("Lo de mi perro ya no hace falta que lo sepas")));
        QVERIFY(rig.kept().isEmpty());
        QVERIFY(rig.answer().contains(QStringLiteral("Deleted from the profile")));
    }

    void noOlvidaPorSuCuenta() {
        Rig rig;
        QVERIFY(rig.start({forget(QStringLiteral("mi perro se llama Byte"))}));
        rig.memory.addNote(QStringLiteral("mi perro se llama Byte"), Section::About, false, FactOrigin::Extracted, 0, 0, 0);
        QVERIFY(rig.say(QStringLiteral("Mi perro está malo, ¿qué hago?")));
        QCOMPARE(rig.kept().size(), 1);
        QVERIFY(rig.answer().contains(QStringLiteral("Not deleted")));
    }

    // Apagada, o con poco contexto, el modelo no tiene la herramienta.
    void sinSitioOApagadaNoHayHerramienta() {
        Rig small;
        QVERIFY(small.start({}, 4096));
        QVERIFY(small.say(QStringLiteral("hola")));
        QVERIFY2(!small.answer().contains(QStringLiteral("You keep a profile")), qPrintable(small.answer()));
        Rig off;
        QVERIFY(off.start({}));
        off.service.setEnabled(false);
        QVERIFY(off.say(QStringLiteral("hola")));
        QVERIFY(!off.answer().contains(QStringLiteral("You keep a profile")));
    }

    // En Configuración: cambiar el apartado o la prioridad no toca sus palabras.
    void sePuedeCambiarDeApartado() {
        MemoryStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        MemoryService service(&store);
        const qint64 id = store.addNote(QStringLiteral("ceno tarde"), Section::About, false, FactOrigin::Extracted, 0, 0, 0);
        QVERIFY(service.revise(id, QStringLiteral("ceno tarde"), QStringLiteral("habits")));
        QVERIFY(!store.fact(id).priority);
        QVERIFY(service.setPriority(id, true));
        QCOMPARE(store.fact(id).section, Section::Habits);
        QVERIFY(store.fact(id).priority);
        QCOMPARE(store.fact(id).origin, FactOrigin::Extracted);
        // Con otras palabras es otro, en el mismo sitio.
        QVERIFY(service.revise(id, QStringLiteral("ceno a las once"), QStringLiteral("habits")));
        const QList<Fact> now = store.facts(FactState::Confirmed);
        QCOMPARE(now.size(), 1);
        QCOMPARE(now.first().sentence, QStringLiteral("ceno a las once"));
        QCOMPARE(now.first().section, Section::Habits);
        QVERIFY(now.first().priority);
    }
};

QTEST_MAIN(MemoryNotesTest)
#include "test_memory_notes.moc"
