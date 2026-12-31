#include <QSignalSpy>
#include <QTest>
#include <QTimeZone>

#include "desk_home.hpp"
#include "hexcore/chat_session.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/memory/memory_context.hpp"
#include "hexcore/memory/memory_service.hpp"
#include "hexcore/memory/memory_store.hpp"
#include "hexcore/memory_wiring.hpp"

// La memoria montada sobre una sesión de verdad y el motor de mentira: los
// turnos de fondo van por la sesión «aux» y lo que contesta el extractor lo
// pone `--aux-reply`.
using hexcore::ChatSession;
using hexcore::ConversationStore;
using hexcore::MessageModel;
using hexcore::memory::Fact;
using hexcore::memory::FactState;
using hexcore::memory::Job;
using hexcore::memory::MemoryService;
using hexcore::memory::MemoryStore;

namespace {

// Lo que contestaría el modelo a «recuerda que mi hermana se llama Lucía».
const char* kLucia =
    "{\"facts\":[{\"subject\":\"hermana\",\"attribute\":\"name\",\"value\":\"Lucía\","
    "\"quote\":\"mi hermana se llama Lucía\"}]}";

struct Rig {
    ConversationStore conversations;
    MemoryStore memory;
    ChatSession chat;
    MemoryService service{&memory};

    bool start(const QStringList& extra) {
        if (!conversations.open(QStringLiteral(":memory:")) || !memory.open(QStringLiteral(":memory:")))
            return false;
        chat.setStore(&conversations);
        hexcore::attachMemory(chat, service, &conversations);
        QStringList args{"--bos", "<bos>"};
        args += extra;
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), args);
        return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 5000);
    }
    bool idle() {
        return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready && !service.working(); }, 5000);
    }
};

}

class MemoryServiceTest : public QObject {
    Q_OBJECT
private slots:
    void recuerdaQueGuardaElHecho() {
        Rig rig;
        QVERIFY(rig.start({"--aux-reply", kLucia}));
        QSignalSpy remembered(&rig.service, &MemoryService::remembered);
        rig.chat.send(QStringLiteral("Recuerda que mi hermana se llama Lucía."));
        QVERIFY(rig.idle());
        QTRY_COMPARE_WITH_TIMEOUT(remembered.count(), 1, 5000);
        const QList<Fact> facts = rig.memory.facts(FactState::Confirmed);
        QCOMPARE(facts.size(), 1);
        QCOMPARE(facts.first().value, QStringLiteral("Lucía"));
        QCOMPARE(facts.first().sentence, QStringLiteral("mi hermana se llama Lucía"));  // sus palabras
        QCOMPARE(facts.first().origin, hexcore::memory::FactOrigin::Explicit);
        QVERIFY(facts.first().conversationId > 0);
        QCOMPARE(rig.service.factsForView().size(), 1);
    }

    // Dos hermanas en un mensaje: se guardan las dos y las dos llegan al modelo.
    void dosHermanasSeGuardanLasDos() {
        Rig rig;
        QVERIFY(rig.start({"--aux-reply",
                           "{\"facts\":[{\"subject\":\"hermana\",\"attribute\":\"name\",\"value\":\"Lucía\","
                           "\"quote\":\"mi hermana mayor se llama Lucía\"},"
                           "{\"subject\":\"hermana\",\"attribute\":\"name\",\"value\":\"Ana\","
                           "\"quote\":\"mi hermana pequeña se llama Ana\"}]}"}));
        QSignalSpy remembered(&rig.service, &MemoryService::remembered);
        rig.chat.send(QStringLiteral("Recuerda que mi hermana mayor se llama Lucía y que mi hermana pequeña se llama Ana."));
        QVERIFY(rig.idle());
        QTRY_COMPARE_WITH_TIMEOUT(remembered.count(), 2, 5000);
        QCOMPARE(rig.memory.facts(FactState::Confirmed).size(), 2);
        QVERIFY(rig.memory.facts(FactState::Superseded).isEmpty());
        // Delante no van: llegan al hablar de ellas.
        QVERIFY(rig.service.contextFor(99, 8192).isEmpty());
        const QString note = rig.service.matchingFor(QStringLiteral("¿Qué les regalo a mis hermanas?"), {});
        QVERIFY2(note.contains(QStringLiteral("mi hermana mayor se llama Lucía")), qPrintable(note));
        QVERIFY2(note.contains(QStringLiteral("mi hermana pequeña se llama Ana")), qPrintable(note));
    }

    // Qué mensajes se quedó la memoria (no hay que crear un documento para
    // ellos) y de cuáles guardó algo (el disquete en el chat).
    void sabeQueMensajesSeQueda() {
        Rig rig;
        QVERIFY(rig.start({"--aux-reply", kLucia}));
        QVERIFY(rig.service.keepsMessage(QStringLiteral("Recuerda que mi hermana se llama Lucía.")));
        QVERIFY(!rig.service.keepsMessage(QStringLiteral("Recuerda la lista y hazme un PDF")));
        QVERIFY(!rig.service.keepsMessage(QStringLiteral("Mi hermana se llama Lucía.")));

        rig.chat.send(QStringLiteral("hola"));
        QVERIFY(rig.idle());
        rig.chat.send(QStringLiteral("Recuerda que mi hermana se llama Lucía."));
        QVERIFY(rig.idle());
        QTRY_COMPARE_WITH_TIMEOUT(rig.memory.facts(FactState::Confirmed).size(), 1, 5000);
        const qint64 conversation = rig.chat.currentConversation();
        const QSet<qint64> remembered = rig.service.rememberedMessages(conversation);
        QCOMPARE(remembered.size(), 1);
        QCOMPARE(*remembered.cbegin(), rig.memory.facts(FactState::Confirmed).first().messageId);

        // En el chat: el disquete solo en el segundo mensaje de la persona.
        const auto marked = [&](int row) {
            return rig.chat.messages()->index(row).data(MessageModel::RememberedRole).toBool();
        };
        QTRY_VERIFY_WITH_TIMEOUT(marked(2), 5000);
        QVERIFY(!marked(0));
        QVERIFY(!marked(1));
        QVERIFY(!marked(3));

        // Olvidado, se quita; y al reabrir la conversación sale como esté.
        QVERIFY(rig.service.forget(rig.memory.facts(FactState::Confirmed).first().id));
        QVERIFY(!marked(2));
        QVERIFY(rig.service.rememberedMessages(conversation).isEmpty());

        // Apagada, no se queda con nada.
        rig.service.setEnabled(false);
        QVERIFY(!rig.service.keepsMessage(QStringLiteral("Recuerda que mi hermana se llama Lucía.")));
    }

    // Al reabrir una conversación, el disquete vuelve a su mensaje.
    void elDisqueteVuelveAlReabrir() {
        Rig rig;
        QVERIFY(rig.start({"--aux-reply", kLucia}));
        rig.chat.send(QStringLiteral("Recuerda que mi hermana se llama Lucía."));
        QVERIFY(rig.idle());
        QTRY_COMPARE_WITH_TIMEOUT(rig.memory.facts(FactState::Confirmed).size(), 1, 5000);
        const qint64 conversation = rig.chat.currentConversation();
        rig.chat.newConversation();
        QCOMPARE(rig.chat.messages()->rowCount(), 0);
        rig.chat.openConversation(conversation);
        QTRY_VERIFY_WITH_TIMEOUT(rig.chat.messages()->index(0).data(MessageModel::RememberedRole).toBool(), 5000);
        QVERIFY(!rig.chat.messages()->index(1).data(MessageModel::RememberedRole).toBool());
    }

    // La siguiente conversación empieza con lo recordado.
    void loRecordadoVaEnLaSiguienteConversacion() {
        Rig rig;
        QVERIFY(rig.start({"--aux-reply", kLucia}));
        rig.chat.send(QStringLiteral("Recuerda que mi hermana se llama Lucía."));
        QVERIFY(rig.idle());
        QTRY_COMPARE_WITH_TIMEOUT(rig.memory.facts(FactState::Confirmed).size(), 1, 5000);
        rig.chat.newConversation();
        const QString line = QStringLiteral("- They said: \"mi hermana se llama Lucía\"");
        const auto answer = [&](int row) {
            return rig.chat.messages()->index(row).data(hexcore::MessageModel::TextRole).toString();
        };
        // En un «hola» no se le enseña; al hablar de ella, sí.
        rig.chat.send(QStringLiteral("hola"));
        QVERIFY(rig.idle());
        QVERIFY2(!answer(1).contains(line), qPrintable(answer(1)));
        rig.chat.send(QStringLiteral("¿Qué le regalo a mi hermana?"));
        QVERIFY(rig.idle());
        QVERIFY2(answer(3).contains(line), qPrintable(answer(3)));
    }

    // Lo que no pide recordar no gasta ni un turno de fondo.
    void unMensajeNormalNoEncolaNada() {
        Rig rig;
        QVERIFY(rig.start({"--aux-reply", kLucia}));
        QSignalSpy finished(&rig.chat, &ChatSession::backgroundFinished);
        rig.chat.send(QStringLiteral("Mi hermana se llama Lucía."));
        QVERIFY(rig.idle());
        QTest::qWait(200);
        QCOMPARE(finished.count(), 0);
        QVERIFY(rig.memory.facts().isEmpty());
        QCOMPARE(rig.memory.nextJob().id, qint64(0));
    }

    // Si el modelo se inventa algo que la persona no dijo, no se guarda: queda
    // su frase tal cual, con la fecha (dice «mañana»), y el disquete.
    void loQueNoDijoNoSeGuarda() {
        Rig rig;
        QVERIFY(rig.start({"--aux-reply", kLucia}));
        rig.chat.send(QStringLiteral("Recuerda que mañana tengo médico."));
        QVERIFY(rig.idle());
        QTRY_COMPARE_WITH_TIMEOUT(rig.memory.facts(FactState::Confirmed).size(), 1, 5000);
        const Fact kept = rig.memory.facts().first();
        QCOMPARE(kept.sentence, QStringLiteral("mañana tengo médico"));
        QCOMPARE(kept.origin, hexcore::memory::FactOrigin::Explicit);
        QVERIFY(rig.service.rememberedMessages(rig.chat.currentConversation()).contains(kept.messageId));
        const QString block = rig.service.matchingFor(QStringLiteral("Estoy nervioso por lo del médico"), {});
        const QString line = QStringLiteral("- They said on %1: \"mañana tengo médico\"")
                                 .arg(QDate::currentDate().toString(Qt::ISODate));
        QVERIFY2(block.contains(line), qPrintable(block));
    }

    // El extractor no saca nada, o no contesta con el JSON en ningún intento.
    void siElExtractorNoSacaNadaSeGuardaLaFrase_data() {
        QTest::addColumn<QString>("reply");
        QTest::newRow("sin hechos") << "{\"facts\":[]}";
        QTest::newRow("sin JSON") << "vale, lo recordaré";
    }
    void siElExtractorNoSacaNadaSeGuardaLaFrase() {
        QFETCH(QString, reply);
        Rig rig;
        QVERIFY(rig.start({"--aux-reply", reply}));
        rig.chat.send(QStringLiteral("Recuerda que no me gusta el cilantro."));
        QTRY_COMPARE_WITH_TIMEOUT(rig.memory.facts(FactState::Confirmed).size(), 1, 10000);
        QCOMPARE(rig.memory.facts().first().sentence, QStringLiteral("no me gusta el cilantro"));
        // Pedirlo otra vez no lo repite.
        rig.chat.send(QStringLiteral("Recuerda que no me gusta el cilantro."));
        QVERIFY(rig.idle());
        QCOMPARE(rig.memory.facts().size(), 1);
    }

    // Repetir algo que ya sabe no guarda otra copia con la frase entera.
    void loYaSabidoNoSeRepite() {
        Rig rig;
        QVERIFY(rig.start({"--aux-reply", kLucia}));
        for (int i = 0; i < 2; ++i) {
            rig.chat.send(QStringLiteral("Recuerda que mi hermana se llama Lucía."));
            QVERIFY(rig.idle());
        }
        QCOMPARE(rig.memory.facts().size(), 1);
    }

    // «Olvida…» en el chat borra ese recuerdo, y el modelo sabe cuál.
    void olvidaDesdeElChat() {
        Rig rig;
        QVERIFY(rig.start({}));
        QVERIFY(rig.service.add(QStringLiteral("Mi perro se llama Byte")));
        QVERIFY(rig.service.add(QStringLiteral("Soy vegetariano")));
        const auto answer = [&](int row) {
            return rig.chat.messages()->index(row).data(MessageModel::TextRole).toString();
        };
        rig.chat.send(QStringLiteral("Olvida lo de mi perro"));
        QCOMPARE(rig.memory.facts().size(), 1);
        QCOMPARE(rig.memory.facts().first().sentence, QStringLiteral("Soy vegetariano"));
        QVERIFY(rig.idle());
        QVERIFY2(answer(1).contains(QStringLiteral("just deleted")) &&
                     answer(1).contains(QStringLiteral("\"Mi perro se llama Byte\"")), qPrintable(answer(1)));
        // La persona ve lo que escribió, sin la nota.
        QCOMPARE(answer(0), QStringLiteral("Olvida lo de mi perro"));

        // Sin nada que se le parezca, ni nota; y todo de una vez, en Configuración.
        QVERIFY(rig.service.noteFor(QStringLiteral("Olvida lo de mi coche")).isEmpty());
        QCOMPARE(rig.service.noteFor(QStringLiteral("Olvida todo lo que sabes de mí")), hexcore::memory::forgetAllNote());
        QCOMPARE(rig.memory.facts().size(), 1);

        // Apagada no borra.
        rig.service.setEnabled(false);
        QVERIFY(rig.service.noteFor(QStringLiteral("Olvida que soy vegetariano")).isEmpty());
        QCOMPARE(rig.memory.facts().size(), 1);
    }

    // Con el contexto del modelo se sabe cuáles no caben; con prioridad entra.
    void elPrioritarioEntraAunqueNoQuepan() {
        MemoryStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        MemoryService service(&store);
        const QDateTime start = QDateTime::fromSecsSinceEpoch(1000, QTimeZone::UTC);
        const auto text = [](int i) { return QStringLiteral("Soy el socio número %1 de un club con texto").arg(i); };
        for (int i = 0; i < 20; ++i)
            QVERIFY(store.addManual(QStringLiteral("nota"), QStringLiteral("n%1").arg(i), text(i), text(i), start.addSecs(i)));
        const auto oldest = [&] {
            for (const QVariant& fact : service.factsForView())
                if (fact.toMap().value("sentence").toString() == text(0))
                    return fact.toMap();
            return QVariantMap();
        };
        QVERIFY(oldest().value("fits").toBool());   // sin modelo no se sabe: no se avisa
        service.setContextTokens(4096);
        QVERIFY(!oldest().value("fits").toBool());
        QVERIFY(service.factsForView().first().toMap().value("fits").toBool());
        QVERIFY(service.setPriority(oldest().value("id").toLongLong(), true));
        QVERIFY(oldest().value("fits").toBool());
        QCOMPARE(service.factsForView().first().toMap().value("sentence").toString(), text(0));
        QVERIFY(service.contextFor(1, 4096).contains(text(0)));
        // Editarlo no lo suelta.
        QVERIFY(service.edit(oldest().value("id").toLongLong(), QStringLiteral("Otro texto")));
        QVERIFY(service.factsForView().first().toMap().value("priority").toBool());
        QCOMPARE(service.factsForView().first().toMap().value("sentence").toString(), QStringLiteral("Otro texto"));
    }

    // Si la persona escribe mientras corre un turno de fondo, este se aparta
    // sin gastar intento y el suyo sale como siempre.
    void laPersonaTienePrioridad() {
        Rig rig;
        QVERIFY(rig.start({"--aux-slow"}));
        QSignalSpy started(&rig.chat, &ChatSession::backgroundFailed);
        rig.chat.send(QStringLiteral("Recuerda que me gusta el té."));
        QTRY_VERIFY_WITH_TIMEOUT(rig.service.working() && rig.chat.state() == ChatSession::State::Ready, 5000);
        QTest::qWait(100);  // el turno de fondo ya está en el motor
        rig.chat.send(QStringLiteral("otra cosa"));
        QTRY_COMPARE_WITH_TIMEOUT(started.count(), 1, 5000);
        QVERIFY(started.first().at(2).toBool());  // apartado, no fallado
        QTRY_COMPARE_WITH_TIMEOUT(rig.chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(rig.chat.messages()->rowCount(), 4);
        const Job job = rig.memory.job(1);
        QCOMPARE(job.attempts, 0);
        QVERIFY(job.state != Job::State::Failed);
    }

    // Sin sitio para otra sesión, la memoria no corre, pero el chat sí.
    void sinSesionAuxiliarNoSeRompeNada() {
        Rig rig;
        QVERIFY(rig.start({"--no-aux", "--aux-reply", kLucia}));
        rig.chat.send(QStringLiteral("Recuerda que mi hermana se llama Lucía."));
        QTRY_COMPARE_WITH_TIMEOUT(rig.chat.state(), ChatSession::State::Ready, 5000);
        QTest::qWait(300);
        QVERIFY(rig.memory.facts().isEmpty());
        QVERIFY(!rig.chat.backgroundReady());
        rig.chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(rig.chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(rig.chat.messages()->rowCount(), 4);
    }

    // Apagada, ni da bloque ni encola.
    void apagadaNoHaceNada() {
        Rig rig;
        QVERIFY(rig.start({"--aux-reply", kLucia}));
        QVERIFY(rig.service.add(QStringLiteral("Soy vegetariano")));
        rig.service.setEnabled(false);
        rig.chat.send(QStringLiteral("Recuerda que mi hermana se llama Lucía."));
        QVERIFY(rig.idle());
        QTRY_COMPARE_WITH_TIMEOUT(rig.memory.facts().size(), 1, 5000);
        const QString answer = rig.chat.messages()->data(rig.chat.messages()->index(1), hexcore::MessageModel::TextRole).toString();
        QVERIFY2(!answer.contains(QStringLiteral("vegetariano")), qPrintable(answer));
        QVERIFY2(!answer.contains(hexcore::memory::rememberNote()), qPrintable(answer));
        QVERIFY(rig.service.closingNote(false).isEmpty());
    }

    // Lo que se escribe en Configuración: añadir, editar, olvidar.
    void configuracionAnadeEditaYOlvida() {
        MemoryStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        MemoryService service(&store);
        QSignalSpy changed(&service, &MemoryService::factsChanged);
        QVERIFY(!service.add(QStringLiteral("   ")));
        QVERIFY(service.add(QStringLiteral("Soy vegetariano")));
        QCOMPARE(changed.count(), 1);
        const qint64 first = service.factsForView().first().toMap().value("id").toLongLong();
        QVERIFY(service.edit(first, QStringLiteral("Soy vegano")));
        // Editar deja uno nuevo que sustituye al anterior: sigue habiendo uno.
        QCOMPARE(service.factsForView().size(), 1);
        QCOMPARE(service.factsForView().first().toMap().value("sentence").toString(), QStringLiteral("Soy vegano"));
        const qint64 id = service.factsForView().first().toMap().value("id").toLongLong();
        QVERIFY(id != first);
        const QString block = service.contextFor(1, 8192);
        QVERIFY2(block.contains(QStringLiteral("Soy vegano")), qPrintable(block));
        QVERIFY(service.forget(id));
        QVERIFY(service.factsForView().isEmpty());
        QVERIFY(store.facts().isEmpty());  // olvidar se lleva también la versión vieja
        QVERIFY(service.add(QStringLiteral("Vivo en Oviedo")));
        QVERIFY(service.forgetAll());
        QVERIFY(service.factsForView().isEmpty());
        QVERIFY(service.contextFor(1, 8192).isEmpty());
        // Sin recuerdos queda la nota del final, para que «recuerda…» no acabe en un documento.
        QCOMPARE(service.closingNote(false), hexcore::memory::rememberNote());
    }

    // Con más recuerdos de los que caben, uno nuevo entra en el bloque aunque
    // los de antes ya se le hayan dado al modelo en muchas conversaciones.
    void unRecuerdoNuevoEntraConLaMemoriaLlena() {
        MemoryStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        MemoryService service(&store);
        const QDateTime start = QDateTime::fromSecsSinceEpoch(1000, QTimeZone::UTC);
        for (int i = 0; i < 60; ++i) {
            const QString text = QStringLiteral("Soy el socio número %1 de un club con texto para ocupar").arg(i);
            QVERIFY(store.addManual(QStringLiteral("nota"), QStringLiteral("n%1").arg(i), text, text, start.addSecs(i)));
        }
        for (int conversation = 1; conversation <= 5; ++conversation) {
            const QString block = service.contextFor(conversation, 61440);
            QVERIFY(!block.isEmpty());
            QVERIFY2(!block.contains(QStringLiteral("número 0 ")), "tienen que sobrar recuerdos para que la prueba valga");
        }
        // Más largo que los demás: no cabe en lo que sobre detrás de ellos.
        const QString fresh = QStringLiteral("Soy vecino de Gijón desde enero y le dejo el piso de Oviedo a una hermana, Lucía");
        QVERIFY(store.addManual(QStringLiteral("nota"), QStringLiteral("nueva"), fresh, fresh, start.addSecs(1000)));
        QVERIFY2(service.contextFor(6, 61440).contains(fresh), "el recuerdo nuevo no llega al modelo");
    }

    // Borrar una conversación no borra lo que se recordó en ella.
    void borrarLaConversacionNoBorraElRecuerdo() {
        Rig rig;
        QVERIFY(rig.start({"--aux-reply", kLucia}));
        rig.chat.send(QStringLiteral("Recuerda que mi hermana se llama Lucía."));
        QVERIFY(rig.idle());
        QTRY_COMPARE_WITH_TIMEOUT(rig.memory.facts(FactState::Confirmed).size(), 1, 5000);
        const qint64 conversation = rig.memory.facts().first().conversationId;
        rig.chat.deleteConversation(conversation);
        QTRY_COMPARE_WITH_TIMEOUT(rig.memory.facts().first().conversationId, qint64(0), 5000);
        QCOMPARE(rig.memory.facts(FactState::Confirmed).size(), 1);
    }
};

QTEST_MAIN(MemoryServiceTest)
#include "test_memory_service.moc"
