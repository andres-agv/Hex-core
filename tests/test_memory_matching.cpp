// Los recuerdos que Hex pone él solo con el mensaje: cuáles encajan
// (`clearMatches`) y qué se le da al modelo (`MemoryService::matchingFor`).
#include <QElapsedTimer>
#include <QTest>

#include "hexcore/memory/matching.hpp"
#include "hexcore/memory/memory_service.hpp"
#include "hexcore/memory/note_rules.hpp"
#include "profile_fixture.hpp"

using namespace hexcore::memory;

namespace {

QList<Fact> profile() {
    QList<Fact> facts;
    for (const QString& sentence : inventedProfile()) {
        Fact fact;
        fact.id = facts.size() + 1;
        fact.sentence = sentence;
        fact.state = FactState::Confirmed;
        fact.confirmedAt = QDateTime(QDate(2026, 1, 1).addDays(facts.size()), QTime(12, 0));
        facts.append(fact);
    }
    return facts;
}

QStringList sentencesOf(const QList<Fact>& facts) {
    QStringList out;
    for (const Fact& fact : facts)
        out.append(fact.sentence);
    return out;
}

}

class MemoryMatchingTest : public QObject {
    Q_OBJECT
private slots:
    void encajaLoQueVieneAlCaso_data() {
        QTest::addColumn<QString>("message");
        QTest::addColumn<QStringList>("expected");
        const auto row = [](const char* message, const QStringList& expected) {
            QTest::newRow(message) << QString::fromUtf8(message) << expected;
        };
        row("¿Cada cuánto tengo que bañar a mi perro?", {"Mi perro se llama Byte"});
        row("mi hermana viene el sábado, ¿qué hacemos?", {"Mi hermana Lucía vive en Oviedo"});
        row("¿Qué le regalo a Lucía?", {"Mi hermana Lucía vive en Oviedo"});
        row("qué le regalo a lucia", {"Mi hermana Lucía vive en Oviedo"});
        row("Mi furgoneta hace un ruido al frenar", {"Mi furgoneta es una Renault Trafic de 2014"});
        row("¿Qué aceite lleva la Trafic?", {"Mi furgoneta es una Renault Trafic de 2014"});
        row("¿Cómo actualizo el servidor con Debian?", {"Estoy montando un servidor casero con Debian"});
        row("¿Qué cocino si viene mi madre a comer?", {"Mi madre es celíaca"});
        row("¿Me cabe este modelo en la RTX 5070?", {"Uso un portátil con una RTX 5070"});
        row("what should I feed my perro?", {"Mi perro se llama Byte"});
        row("Sigamos con mi novela", {"Estoy escribiendo una novela sobre un farero"});
        row("¿Qué hago este fin de semana en Teruel?", {"Vivo en Teruel, en un piso sin ascensor"});
        row("Mi rodilla me molesta otra vez", {"Me operaron de la rodilla en 2019"});
        row("¿Qué estudia mi hermano?", {"Mi hermano Pablo es electricista"});
        row("¿Me ayudas con mis canciones?", {"Me gusta el jazz de los años 50"});
        row("Mi correo no funciona", {});
        row("Mi trabajo me agobia", {"Trabajo en un taller de bicicletas"});
        row("What do I need to win at Catan?", {"My favourite board game is Catan"});
    }
    void encajaLoQueVieneAlCaso() {
        QFETCH(QString, message);
        QTEST(sentencesOf(clearMatches(message, profile(), 3)), "expected");
    }

    // Lo de siempre: que no ponga nada.
    void enLoDemasNoPoneNada_data() {
        QTest::addColumn<QString>("message");
        for (const char* message :
             {"Hola, ¿qué tal?", "Buenos días", "¿Cuál es la capital de Australia?", "gracias, perfecto",
              "¿Cuántos bits tiene un byte?", "Explícame qué es la memoria RAM", "Dame una receta de tortilla de patatas",
              "¿Qué raza de perro es la más tranquila?", "Estoy cansado, hoy no he dormido nada",
              "Tradúceme esto al inglés: el tren sale por la mañana", "¿Por qué el cielo es azul?",
              "Escribe un correo para pedir unos días libres", "¿Quién escribió El Quijote?",
              "Cuéntame algo curioso de los faros", "Mi código no compila, ¿qué puede ser?", "¿Cómo se juega al mus?",
              "what is the best way to learn a new language?", "Resume este texto en tres frases", "sigue", "",
              "¿Qué diferencia hay entre un piso y un apartamento?", "¿Me gusta o no me gusta el café?",
              "mi opinión es que no hace falta", "Hazme una tabla con los años y las horas"})
            QTest::newRow(*message ? message : "vacío") << QString::fromUtf8(message);
    }
    void enLoDemasNoPoneNada() {
        QFETCH(QString, message);
        QCOMPARE(sentencesOf(clearMatches(message, profile(), 3)), QStringList());
    }

    // Contando algo suyo, basta con el tema; preguntando en general, no.
    void contandoAlgoSuyoBastaConElTema_data() {
        QTest::addColumn<QString>("message");
        QTest::addColumn<QString>("fact");
        QTest::addColumn<bool>("comes");
        const auto row = [](const char* message, const char* fact, bool comes) {
            QTest::addRow("%s | %s", message, fact) << QString::fromUtf8(message) << QString::fromUtf8(fact) << comes;
        };
        const char* const engine = "Estoy desarrollando un motor de inferencia en CUDA que se llama FARO";
        row("hoy he programado una app para interactuar con arduino", engine, true);
        row("hoy he programado una app para interactuar con arduino", "Estoy programando FARO, un motor", true);
        row("hoy he programado una app para interactuar con arduino", "Me gusta mucho la programación", true);
        row("I'm writing some code today", engine, true);
        row("¿En qué proyecto ando metido?", engine, true);
        row("mi chucho está malo", "Mi perro se llama Byte", true);
        row("ayer estuve cocinando toda la tarde", "Hago pan de centeno los domingos", true);
        row("¿Qué es arduino?", engine, false);
        row("Escribe un script que ordene una lista", engine, false);
        row("hola socio", engine, false);
        row("como va todo?", engine, false);
        row("no sé, me aburro", engine, false);
        row("hoy he ido al médico", engine, false);
        row("mi hermana está mala", "Mi hermano Pablo es electricista", false);
        row("hoy he mandado un correo", "Suelo correr por las mañanas", false);
        row("he does not like it", engine, false);
        row("¿Qué tiempo hará mañana?", "Vivo en Teruel", true);
        row("Dime una farmacia cerca", "Vivo en Teruel", true);
        row("no tengo tiempo para nada", "Vivo en Teruel", false);
        row("como va todo?", "Vivo en Teruel", false);
        row("hoy he visto un gato por la calle", "Mi perro se llama Byte", false);
        row("hoy he visto un perro por la calle", "Mi perro se llama Byte", true);
        row("mi gato está raro", "Mi perro se llama Byte", false);
        row("estoy buscando veterinario", "Mi perro se llama Byte", true);
        row("hoy he jugado al fútbol", "Me gusta nadar", false);
        row("ayer estuve corriendo una hora", "Suelo correr por las mañanas", true);
        row("¿sabes si me gusta el café?", "Me gusta el café", true);
    }
    void contandoAlgoSuyoBastaConElTema() {
        QFETCH(QString, message);
        QFETCH(QString, fact);
        Fact known;
        known.sentence = fact;
        QFETCH(bool, comes);
        QCOMPARE(!clearMatches(message, {known}, 3).isEmpty(), comes);
    }

    // Delante solo va quién es; lo demás espera a que lo mencione.
    void delanteSoloVaQuienEs_data() {
        QTest::addColumn<QString>("sentence");
        QTest::addColumn<bool>("always");
        for (const char* sentence : {"Me llamo Marcos", "Soy celíaco", "Tengo 37 años",
                                     "Prefiero las respuestas cortas", "Tengo alergia a las nueces", "My name is Mark",
                                     "I'm allergic to nuts", "Tengo el corazón delicado",
                                     "Mi alergia al polen es fuerte", "Mi médico me prohibió el ibuprofeno",
                                     "Soy alérgico a los frutos secos y se me cierra mi garganta",
                                     "Estoy tomando anticoagulantes", "Soy electricista",
                                     "Voy en silla de ruedas", "No oigo bien del oído izquierdo"})
            QTest::newRow(sentence) << QString::fromUtf8(sentence) << true;
        for (const char* sentence :
             {"Estoy desarrollando un motor de inferencia en CUDA que se llama FARO", "Mi motor se llama FARO",
              "FARO es un motor de inferencia hecho en CUDA", "Marcos programa el motor FARO", "Programo FARO en C++",
              "Soy programador y estoy montando un motor", "He creado un motor que se llama FARO", "Mi madre es celíaca",
              "Mi perro se llama Byte", "Llevo dos años escribiendo una novela", "I'm building an engine",
              "Trabajo en un taller de bicicletas", "Vivo en Teruel",
              "Soy del Betis", "Soy malísimo cocinando", "Soy muy de playa", "Mi hermana mayor es alérgica al polen",
              "Mi hermana Lucía es médica"})
            QTest::newRow(sentence) << QString::fromUtf8(sentence) << false;
    }
    void delanteSoloVaQuienEs() {
        QFETCH(QString, sentence);
        Fact fact;
        fact.sentence = sentence;
        fact.important = true;
        QTEST(alwaysKnown(fact), "always");
        // Prioritario no es «siempre delante».
        fact.priority = true;
        QTEST(alwaysKnown(fact), "always");
    }

    void siPreguntaQueSabeSeLeDaTodo() {
        for (const char* asked : {"¿Qué sabes de mí?", "que sabes de mi", "¿Qué recuerdas sobre mí, socio?", "¿Quién soy?",
                                  "What do you know about me?"})
            QVERIFY2(asksWhatIsKnown(QString::fromUtf8(asked)), asked);
        for (const char* other : {"¿Qué sabes de mi perro?", "que sabes de mi ciudad?", "hola", "¿Qué sabes de Roma?"})
            QVERIFY2(!asksWhatIsKnown(QString::fromUtf8(other)), other);
        MemoryStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        MemoryService service(&store);
        QVERIFY(service.add(QStringLiteral("Mi perro se llama Byte")));
        QVERIFY(service.add(QStringLiteral("Hago pan de centeno los domingos")));
        const QString note = service.matchingFor(QStringLiteral("¿Qué sabes de mí?"), {});
        QVERIFY(note.contains(QStringLiteral("Byte")) && note.contains(QStringLiteral("centeno")));
    }

    // Uno importante entra con una sola palabra; el mismo sin marcar, no.
    void loImportanteEntraConUnaPalabra() {
        Fact fact;
        fact.sentence = QStringLiteral("Soy alérgico al marisco");
        const QString message = QStringLiteral("Dame una receta de sopa de marisco");
        QVERIFY(clearMatches(message, {fact}, 3).isEmpty());
        fact.important = true;
        QCOMPARE(clearMatches(message, {fact}, 3).size(), 1);
    }

    // El prioritario entra aunque solo roce el tema y haya otro que encaja mucho
    // más; sin marcar, se queda fuera. Y el que mejor encaja va siempre.
    void losPrioritariosCogenSitioAntes() {
        const auto make = [](const char* sentence, bool priority) {
            Fact fact;
            fact.sentence = QString::fromUtf8(sentence);
            fact.priority = priority;
            return fact;
        };
        const QString message = QStringLiteral("Hoy he programado una app para mi placa Arduino");
        const Fact board = make("Mi placa Arduino es de segunda mano", false);
        const char* engine = "Estoy desarrollando un motor en CUDA que se llama FARO";
        QCOMPARE(sentencesOf(clearMatches(message, {board, make(engine, false)}, 3)), QStringList{board.sentence});
        // Que el modelo lo vea importante no le da sitio: eso lo dice la persona.
        Fact judged = make(engine, false);
        judged.important = true;
        QCOMPARE(sentencesOf(clearMatches(message, {board, judged}, 3)), QStringList{board.sentence});
        QCOMPARE(sentencesOf(clearMatches(message, {board, make(engine, true)}, 3)),
                 QStringList({QString::fromUtf8(engine), board.sentence}));
        const QList<Fact> many = {make(engine, true), make("Programo en Python por las noches", true),
                                  make("Colaboro en un proyecto de software libre", true), board};
        const QStringList found = sentencesOf(clearMatches(message, many, 3));
        QCOMPARE(found.size(), 3);
        QCOMPARE(found.last(), board.sentence);
        // Si no viene al caso, ni siendo prioritario.
        QVERIFY(clearMatches(QStringLiteral("hola socio"), many, 3).isEmpty());
        QVERIFY(clearMatches(QStringLiteral("hoy estoy cansado"), many, 3).isEmpty());
    }

    void nuncaMasDeLosPedidosYLosNuevosPrimero() {
        QList<Fact> facts;
        for (int i = 0; i < 6; ++i) {
            Fact fact;
            fact.sentence = QStringLiteral("Mi gato número %1").arg(i);
            fact.confirmedAt = QDateTime(QDate(2026, 1, 1 + i), QTime(12, 0));
            facts.append(fact);
        }
        const QList<Fact> found = clearMatches(QStringLiteral("¿Qué come mi gato?"), facts, 3);
        QCOMPARE(sentencesOf(found), QStringList({"Mi gato número 5", "Mi gato número 4", "Mi gato número 3"}));
    }

    // En un texto largo pegado coincide algo siempre: del medio no se mira nada.
    void enUnTextoLargoSoloCuentaDondeSePide() {
        const QString filler = QStringLiteral("palabras y más palabras de relleno, ").repeated(20);
        QVERIFY(clearMatches(filler + QStringLiteral("mi perro ladra, ") + filler, profile(), 3).isEmpty());
        QCOMPARE(clearMatches(filler + filler + QStringLiteral("¿y mi perro?"), profile(), 3).size(), 1);
    }

    void loQueYaTieneDelanteNoSeRepite() {
        MemoryStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        MemoryService service(&store);
        for (const QString& sentence : inventedProfile())
            QVERIFY(service.add(sentence));
        const QString message = QStringLiteral("¿Qué le regalo a mi hermana?");
        const QString note = service.matchingFor(message, {});
        QVERIFY2(note.contains(QStringLiteral("\n- They wrote: \"Mi hermana Lucía vive en Oviedo\"\n")), qPrintable(note));
        QVERIFY(!note.contains(QStringLiteral("Byte")));
        QCOMPARE(service.matchingFor(message, QStringLiteral("algo\n") + note), QString());
        // Preguntarlo con sus mismas palabras lo trae; solo repetirlo, no.
        QVERIFY(service.matchingFor(QStringLiteral("¿Te dije que Mi perro se llama Byte?"), {}).contains(QStringLiteral("Byte\"")));
        QCOMPARE(service.matchingFor(QStringLiteral("Mi perro se llama Byte"), {}), QString());
        service.setEnabled(false);
        QCOMPARE(service.matchingFor(message, {}), QString());
    }

    // En un «hola» no se le dice nada, ni que se calle: no tiene qué sacar.
    void enUnHolaNoSeLeDiceNada() {
        MemoryStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        MemoryService service(&store);
        QVERIFY(service.add(QStringLiteral("Me llamo Marcos")));
        QVERIFY(service.add(QStringLiteral("Estoy desarrollando un motor en CUDA que se llama FARO")));
        for (const Fact& fact : store.facts(FactState::Confirmed))
            QVERIFY(service.setPriority(fact.id, true));
        const QString block = service.contextFor(1, 20480);
        QVERIFY(block.contains(QStringLiteral("Marcos")) && !block.contains(QStringLiteral("FARO")));
        QCOMPARE(service.matchingFor(QStringLiteral("hola socio"), block), QString());
        QVERIFY(service.matchingFor(QStringLiteral("hoy he programado una app"), block).contains(QStringLiteral("FARO")));
    }

    // Corre al pulsar Enviar: con una ficha enorme no se puede notar.
    void conMuchosRecuerdosTardaPoco() {
        QList<Fact> facts;
        while (facts.size() < 1000)
            facts += profile();
        QElapsedTimer clock;
        clock.start();
        for (int i = 0; i < 10; ++i)
            clearMatches(QStringLiteral("¿Qué le regalo a mi hermana por su cumpleaños este año?"), facts, 3);
        qInfo() << "con" << facts.size() << "recuerdos:" << double(clock.nsecsElapsed()) / 1e7 << "ms";
        QVERIFY(clock.elapsed() < 2000);
    }

    void loOlvidadoNoVuelve() {
        MemoryStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        MemoryService service(&store);
        QVERIFY(service.add(QStringLiteral("Mi perro se llama Byte")));
        const QString message = QStringLiteral("¿Qué come mi perro?");
        QVERIFY(!service.matchingFor(message, {}).isEmpty());
        QVERIFY(service.forget(store.facts(FactState::Confirmed).first().id));
        QCOMPARE(service.matchingFor(message, {}), QString());
    }
};

QTEST_GUILESS_MAIN(MemoryMatchingTest)
#include "test_memory_matching.moc"
