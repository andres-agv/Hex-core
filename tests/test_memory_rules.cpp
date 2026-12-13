#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

#include "hexcore/memory/extraction.hpp"
#include "hexcore/memory/fact_rules.hpp"
#include "hexcore/memory/memory_context.hpp"
#include "hexcore/personality.hpp"

using namespace hexcore::memory;

namespace {

Proposal proposal(const QString& subject, const QString& attribute, const QString& value, const QString& sentence,
                  const QString& quote) {
    Proposal p;
    p.subject = subject;
    p.attribute = attribute;
    p.value = value;
    p.sentence = sentence;
    p.quote = quote;
    return p;
}

Fact fact(qint64 id, const QString& sentence, FactState state = FactState::Confirmed, int uses = 0,
          const QDateTime& confirmedAt = QDateTime::fromSecsSinceEpoch(1000)) {
    Fact f;
    f.id = id;
    f.sentence = sentence;
    f.state = state;
    f.uses = uses;
    f.confirmedAt = confirmedAt;
    return f;
}

}

// Las reglas que deciden si un hecho propuesto se sostiene con lo que dijo la
// persona. Muchos casos vienen de hexos-core/hera/tools/hera_store_test.c; otros,
// de los fallos del experimento de memoria dentro del motor.
class MemoryRulesTest : public QObject {
    Q_OBJECT
private slots:
    void normalizaSinAcentosNiSignos() {
        QCOMPARE(normalize(QStringLiteral("¡Mi PERRO se llama Byté!")), QStringLiteral("mi perro se llama byte"));
        QCOMPARE(normalize(QStringLiteral("  I don't   know.  ")), QStringLiteral("i dont know"));
        QCOMPARE(normalize(QString()), QString());
    }

    void parteEnFrases() {
        const QStringList s = sentences(QStringLiteral("Ana es mi hermana. Luis vive en Girona!\n¿Y tú? Mide 3.5 metros"));
        QCOMPARE(s, (QStringList{QStringLiteral("Ana es mi hermana"), QStringLiteral("Luis vive en Girona"),
                                 QStringLiteral("Y tú"), QStringLiteral("Mide 3.5 metros")}));
    }

    void claves() {
        QCOMPARE(normalizeKeyPart(QStringLiteral("Proyecto Hex")), QStringLiteral("proyecto_hex"));
        QCOMPARE(normalizeKeyPart(QStringLiteral("Ciudad")), QStringLiteral("ciudad"));
        QVERIFY(normalizeKeyPart(QString()).isEmpty());
        QVERIFY(normalizeKeyPart(QString(31, QLatin1Char('a'))).isEmpty());
    }

    // --- Literalidad ---

    void laCitaTieneQueEstarTalCual() {
        const QString said = QStringLiteral("Ana es mi hermana y trabaja de enfermera");
        QCOMPARE(checkAgainstMessage(proposal("ana", "ciudad", "Bilbao", "Ana vive en Bilbao", "Ana vive en Bilbao"), said),
                 Verdict::NotLiteral);
        QCOMPARE(checkAgainstMessage(proposal("ana", "oficio", "enfermera", "Ana trabaja de enfermera",
                                              "Ana es mi hermana y trabaja de enfermera"),
                                     said),
                 Verdict::Accepted);
    }

    void elValorDebeEstarEnLaFraseCitada() {
        const QString said = QStringLiteral("Ana es mi hermana y trabaja de enfermera");
        QCOMPARE(checkAgainstMessage(proposal("ana", "ciudad", "Bilbao", "Ana vive en Bilbao", "Ana es mi hermana"), said),
                 Verdict::ValueMissing);
    }

    void palabraEnteraNoTrozo() {
        // «Ana» no cuela dentro de «manzana».
        QCOMPARE(checkAgainstMessage(proposal("yo", "nombre", "Ana", "Se llama Ana", "me comí una manzana"),
                                     QStringLiteral("me comí una manzana en el parque")),
                 Verdict::ValueMissing);
        QCOMPARE(checkAgainstMessage(proposal("yo", "nombre", "Ana", "Se llama Ana", "me llamo Ana"),
                                     QStringLiteral("me llamo Ana")),
                 Verdict::Accepted);
    }

    // --- Sujeto ---

    void loDeOtroNoEsDeEsteSujeto() {
        const QString said = QStringLiteral("Luis vive en Bilbao");
        QCOMPARE(checkAgainstMessage(proposal("ana", "ciudad", "Bilbao", "Ana vive en Bilbao", "Luis vive en Bilbao"), said),
                 Verdict::ForeignSubject);
        QCOMPARE(checkAgainstMessage(proposal("luis", "ciudad", "Bilbao", "Luis vive en Bilbao", "Luis vive en Bilbao"), said),
                 Verdict::Accepted);
    }

    void todoEnLaMismaFrase() {
        // Las dos palabras están en el mensaje, pero hablando de personas distintas.
        const QString said = QStringLiteral("Ana es mi hermana. Luis vive en Girona");
        QCOMPARE(checkAgainstMessage(proposal("ana", "ciudad", "Girona", "Ana vive en Girona", "Luis vive en Girona"), said),
                 Verdict::ForeignSubject);
    }

    void yoNoNecesitaNombrarse() {
        QCOMPARE(checkAgainstMessage(proposal("yo", "ciudad", "Sevilla", "Vive en Sevilla", "vivo en Sevilla"),
                                     QStringLiteral("vivo en Sevilla desde hace años")),
                 Verdict::Accepted);
    }

    // --- Polaridad ---

    void laNegacionNoSePierde() {
        QCOMPARE(checkAgainstMessage(proposal("yo", "gusto", "café", "No le gusta el café", "me gusta el café"),
                                     QStringLiteral("me gusta el café")),
                 Verdict::Polarity);
        QCOMPARE(checkAgainstMessage(proposal("yo", "gusto", "café", "Le gusta el café", "me gusta el café"),
                                     QStringLiteral("me gusta el café")),
                 Verdict::Accepted);
        QCOMPARE(checkAgainstMessage(proposal("yo", "gusto", "té", "Le gusta el té", "no me gusta el té"),
                                     QStringLiteral("no me gusta el té")),
                 Verdict::Polarity);
        QCOMPARE(checkAgainstMessage(proposal("yo", "gusto", "té", "No le gusta el té", "no me gusta el té"),
                                     QStringLiteral("no me gusta el té")),
                 Verdict::Accepted);
    }

    void unaCorreccionNoEsUnaNegacion() {
        // HERA miraba la frase entera y esto no se podía guardar.
        const QString said = QStringLiteral("Ya no soy fontanero, ahora soy electricista");
        QCOMPARE(checkAgainstMessage(proposal("yo", "trabajo", "electricista", "Trabaja de electricista",
                                              "ahora soy electricista"),
                                     said),
                 Verdict::Accepted);
        // También con la frase entera como lo que se guarda (el sujeto no iba
        // en la cita): se mira el trozo del valor, no el «ya no» del otro.
        const QString sister = QStringLiteral("mi hermana Ana ya no vive en Oviedo, ahora vive en Vigo");
        QCOMPARE(checkAgainstMessage(proposal("hermana", "ciudad", "Vigo", sister, "ahora vive en Vigo"), sister),
                 Verdict::Accepted);
        QCOMPARE(checkAgainstMessage(proposal("hermana", "ciudad", "Oviedo", sister, "ya no vive en Oviedo"), sister),
                 Verdict::Accepted);   // negado en los dos lados: es lo que dijo
        QCOMPARE(checkAgainstMessage(proposal("hermana", "ciudad", "Oviedo", "Su hermana vive en Oviedo",
                                              "ya no vive en Oviedo"), sister),
                 Verdict::Polarity);
        // Pero «fontanero» sigue negado en su trozo.
        QCOMPARE(checkAgainstMessage(proposal("yo", "trabajo", "fontanero", "Trabaja de fontanero", "Ya no soy fontanero"),
                                     said),
                 Verdict::Polarity);
    }

    void elPeroSeparaLoNegado() {
        QCOMPARE(checkAgainstMessage(proposal("yo", "gusto", "café", "Le gusta el café", "me gusta el café"),
                                     QStringLiteral("no tengo perro pero me gusta el café")),
                 Verdict::Accepted);
    }

    void negacionEnIngles() {
        QCOMPARE(checkAgainstMessage(proposal("yo", "drink", "coffee", "They like coffee", "I don't like coffee"),
                                     QStringLiteral("I don't like coffee")),
                 Verdict::Polarity);
    }

    // --- Fallos del experimento antiguo ---

    void datosInventadosConElPerfilVacio() {
        // «Se llama Ana y vive en Bilbao», con un saludo de la persona.
        QCOMPARE(checkAgainstMessage(proposal("yo", "nombre", "Ana", "Se llama Ana", "hola"), QStringLiteral("hola")),
                 Verdict::ValueMissing);
        QCOMPARE(checkAgainstMessage(proposal("yo", "nombre", "Ana", "Se llama Ana", "Se llama Ana"), QStringLiteral("hola")),
                 Verdict::NotLiteral);
    }

    void unRelatoNoCabeComoHecho() {
        // El destilador copió un capítulo entero: un valor así no pasa la forma.
        const QString chapter = QString(300, QLatin1Char('x'));
        QCOMPARE(checkAgainstMessage(proposal("yo", "historia", chapter, "Escribe una historia", "escribe"),
                                     QStringLiteral("escribe")),
                 Verdict::Invalid);
    }

    void camposVacios() {
        QCOMPARE(checkAgainstMessage(proposal("", "nombre", "Byte", "Se llama Byte", "Byte"), QStringLiteral("Byte")),
                 Verdict::Invalid);
        QCOMPARE(checkAgainstMessage(proposal("perro", "nombre", "Byte", "", "Byte"), QStringLiteral("Byte")),
                 Verdict::Invalid);
    }

    // --- Lo que ya hay ---

    void duplicadoYCorreccion() {
        Fact current;
        current.id = 7;
        current.subject = QStringLiteral("perro");
        current.attribute = QStringLiteral("nombre");
        current.value = QStringLiteral("Byteazul");
        current.state = FactState::Confirmed;
        const QString said = QStringLiteral("mi perro se llama Byteazul");
        qint64 id = -1;
        QCOMPARE(judge(proposal("perro", "nombre", "byteazul", "Su perro se llama Byteazul", "mi perro se llama Byteazul"),
                       said, {current}, &id),
                 Verdict::Duplicate);

        Proposal fix = proposal("perro", "nombre", "Rufo", "Su perro se llama Rufo", "el perro se llama Rufo");
        fix.correction = true;
        QCOMPARE(judge(fix, QStringLiteral("me equivoqué, el perro se llama Rufo"), {current}, &id), Verdict::Accepted);
        QCOMPARE(id, qint64(7));
        // Corregir sin nada vigente no vale.
        QCOMPARE(judge(fix, QStringLiteral("me equivoqué, el perro se llama Rufo"), {}, &id), Verdict::NoCurrent);
        // Uno ya sustituido no cuenta como duplicado.
        current.state = FactState::Superseded;
        QCOMPARE(judge(proposal("perro", "nombre", "Byteazul", "Su perro se llama Byteazul", "mi perro se llama Byteazul"),
                       said, {current}, &id),
                 Verdict::Accepted);
    }

    // Un valor distinto en la misma clave no sustituye a nada: «hermana» no
    // es una persona, y quien tiene dos guarda el nombre de cada una.
    void unValorDistintoConvive() {
        Fact ana;
        ana.id = 3;
        ana.subject = QStringLiteral("hermana");
        ana.attribute = QStringLiteral("nombre");
        ana.value = QStringLiteral("Ana");
        ana.sentence = QStringLiteral("mi hermana se llama Ana");
        ana.state = FactState::Confirmed;
        qint64 id = -1;
        QCOMPARE(judge(proposal("hermana", "nombre", "Lucía", "mi hermana se llama Lucía", "mi hermana se llama Lucía"),
                       QStringLiteral("recuerda que mi hermana se llama Lucía"), {ana}, &id),
                 Verdict::Accepted);
        QCOMPARE(id, qint64(0));
    }

    // Con varios vigentes en la clave, una corrección sustituye al que el
    // mensaje señala (por el nombre, o por lo que deja de ser); si no señala
    // a ninguno, a ninguno.
    void laCorreccionEligeACualCorrige() {
        const auto city = [](qint64 id, const QString& value, const QString& sentence) {
            Fact f;
            f.id = id;
            f.subject = QStringLiteral("hermana");
            f.attribute = QStringLiteral("ciudad");
            f.value = value;
            f.sentence = sentence;
            f.state = FactState::Confirmed;
            return f;
        };
        const QList<Fact> both{city(1, "Oviedo", "mi hermana Ana vive en Oviedo"),
                               city(2, "Gijón", "mi hermana Lucía vive en Gijón")};
        Proposal fix = proposal("hermana", "ciudad", "Vigo", "ahora vive en Vigo", "ahora vive en Vigo");
        fix.correction = true;
        // Por el nombre.
        QCOMPARE(correctedFact(fix, QStringLiteral("mi hermana Lucía ahora vive en Vigo"), both), qint64(2));
        // Por la ciudad que deja.
        QCOMPARE(correctedFact(fix, QStringLiteral("mi hermana ya no vive en Oviedo, ahora vive en Vigo"), both), qint64(1));
        // Sin decir cuál: a ninguna.
        QCOMPARE(correctedFact(fix, QStringLiteral("mi hermana ahora vive en Vigo"), both), qint64(0));
        // El valor nuevo no señala a nadie: Ana se muda a donde vive Lucía.
        Proposal move = proposal("hermana", "ciudad", "Avilés", "ahora vive en Avilés", "ahora vive en Avilés");
        move.correction = true;
        const QList<Fact> neighbours{city(1, "Oviedo", "mi hermana Ana vive en Oviedo"),
                                     city(2, "Avilés centro", "mi hermana Lucía vive en Avilés centro")};
        QCOMPARE(correctedFact(move, QStringLiteral("mi hermana Ana ahora vive en Avilés"), neighbours), qint64(1));
        // Uno solo: ese, lo señale o no. Ninguno: nada.
        QCOMPARE(correctedFact(fix, QStringLiteral("mi hermana ahora vive en Vigo"), {both.first()}), qint64(1));
        QCOMPARE(correctedFact(fix, QStringLiteral("mi hermana ahora vive en Vigo"), {}), qint64(0));

        qint64 id = -1;
        QCOMPARE(judge(fix, QStringLiteral("mi hermana Lucía ya no vive en Gijón, ahora vive en Vigo"), both, &id),
                 Verdict::Accepted);
        QCOMPARE(id, qint64(2));
    }

    // --- El bloque para el modelo ---

    void bloqueSoloConConfirmados() {
        const MemoryBlock block = memoryBlock(
            {fact(1, "Su perro se llama Byte"), fact(2, "Vive en Bilbao", FactState::Candidate),
             fact(3, "Era fontanero", FactState::Superseded)},
            2000);
        QVERIFY(block.text.contains(QStringLiteral("- They said: \"Su perro se llama Byte\"")));
        QVERIFY(!block.text.contains(QStringLiteral("Bilbao")));
        QVERIFY(!block.text.contains(QStringLiteral("fontanero")));
        QCOMPARE(block.used, QList<qint64>{1});
        QVERIFY(block.text.contains(QStringLiteral("do not list it or recite it")));
    }

    void bloqueVacioSinNada() {
        QVERIFY(memoryBlock({}, 2000).text.isEmpty());
        QVERIFY(memoryBlock({fact(1, "x", FactState::Candidate)}, 2000).text.isEmpty());
        // No cabe ni un hecho entero: nada, ni la cabecera.
        QVERIFY(memoryBlock({fact(1, "Su perro se llama Byte")}, 20).text.isEmpty());
    }

    void bloqueRespetaElTopePorHechoEntero() {
        QList<Fact> facts;
        for (int i = 1; i <= 50; ++i)
            facts.append(fact(i, QStringLiteral("Hecho número %1 con algo de texto para ocupar sitio").arg(i)));
        const MemoryBlock block = memoryBlock(facts, 900);
        // El tope cuenta las líneas de los hechos, con su salto.
        qsizetype lines = 0;
        for (const QString& line : block.text.split(QLatin1Char('\n')))
            if (line.startsWith(QStringLiteral("- ")))
                lines += line.size() + 1;
        QVERIFY(lines <= 900);
        QVERIFY(lines > 800);
        QVERIFY(!block.used.isEmpty());
        QVERIFY(block.used.size() < 50);
        for (qint64 id : block.used)
            QVERIFY(block.text.contains(QStringLiteral("\"Hecho número %1 con algo de texto para ocupar sitio\"").arg(id)));
    }

    // Por fecha, y las veces que se enseñó un hecho no lo adelantan.
    void bloqueOrdenaPorRecencia() {
        const MemoryBlock block = memoryBlock(
            {fact(1, "Uno", FactState::Confirmed, 0, QDateTime::fromSecsSinceEpoch(100)),
             fact(2, "Dos", FactState::Confirmed, 5, QDateTime::fromSecsSinceEpoch(50)),
             fact(3, "Tres", FactState::Confirmed, 0, QDateTime::fromSecsSinceEpoch(200))},
            2000);
        QCOMPARE(block.used, (QList<qint64>{3, 1, 2}));
    }

    void topeDelBloque() {
        QCOMPARE(memoryBudgetChars(4096), 4096 * 3 / 100 * 3);
        QCOMPARE(memoryBudgetChars(61440), 600 * 3);
        QCOMPARE(memoryBudgetChars(0), 0);
    }

    void laLineaFijaVaSiempreYSinIdiomaFijo() {
        QVERIFY(rememberNote().contains(QStringLiteral("in the language they are using")));
        QVERIFY(rememberNote().contains(QStringLiteral("do not call create_document or any other tool")));
    }

    // Dos hechos de la misma frase, una sola línea en el bloque.
    void dosHechosDeUnaFraseVanEnUnaLinea() {
        const MemoryBlock block = memoryBlock({fact(1, "mi hermana Lucía vive en Gijón"),
                                               fact(2, "mi hermana Lucía vive en Gijón")}, 2000);
        QCOMPARE(block.text.count(QStringLiteral("mi hermana Lucía vive en Gijón")), 1);
        QCOMPARE(block.used.size(), 2);
    }

    // ---- Extractor ----

    void leeElJsonDelExtractor() {
        // El formato corto: sin frase ni «explicit» (los pone quien llama).
        const Extraction e = parseExtraction(QStringLiteral(
            "```json\n{\"facts\":[{\"subject\":\"hermana\",\"attribute\":\"name\","
            "\"value\":\"Lucía\",\"quote\":\"mi hermana se llama Lucía\"},"
            "{\"subject\":\"me\",\"attribute\":\"city\",\"value\":\"Oviedo\","
            "\"quote\":\"ya no vivo en Gijón, vivo en Oviedo\",\"correct\":true}]}\n```"));
        QVERIFY2(e.ok, qPrintable(e.error));
        QCOMPARE(e.proposals.size(), 2);
        QCOMPARE(e.proposals[0].value, QStringLiteral("Lucía"));
        QVERIFY(!e.proposals[0].correction);
        QVERIFY(e.proposals[0].sentence.isEmpty());
        QVERIFY(!e.proposals[0].explicitRequest);
        QVERIFY(e.proposals[1].correction);
        // El formato anterior, con «op», se sigue entendiendo.
        const Extraction old = parseExtraction(QStringLiteral(
            "{\"facts\":[{\"op\":\"correct\",\"subject\":\"me\",\"attribute\":\"job\",\"value\":\"x\","
            "\"quote\":\"x\"}]}"));
        QCOMPARE(old.proposals.size(), 1);
        QVERIFY(old.proposals[0].correction);
    }

    // La frase que se guarda es siempre literal: la cita si nombra al sujeto, y
    // si no, la frase entera del mensaje.
    void laFraseGuardadaEsLiteral() {
        const QString message = QStringLiteral("Hola. Recuerda que mi hermana se llama Lucía y que vive en Gijón. Adiós");
        Proposal name{QStringLiteral("hermana"), QStringLiteral("name"), QStringLiteral("Lucía"), {},
                      QStringLiteral("mi hermana se llama Lucía")};
        QCOMPARE(literalSentence(name, message), QStringLiteral("mi hermana se llama Lucía"));
        Proposal city{QStringLiteral("hermana"), QStringLiteral("city"), QStringLiteral("Gijón"), {},
                      QStringLiteral("vive en Gijón")};
        QCOMPARE(literalSentence(city, message),
                 QStringLiteral("Recuerda que mi hermana se llama Lucía y que vive en Gijón"));
        Proposal self{QStringLiteral("me"), QStringLiteral("job"), QStringLiteral("electrician"), {},
                      QStringLiteral("now I'm an electrician")};
        QCOMPARE(literalSentence(self, QStringLiteral("I quit. Remember that now I'm an electrician.")),
                 QStringLiteral("now I'm an electrician"));
    }

    void unaListaVaciaEsValida() {
        const Extraction e = parseExtraction(QStringLiteral("{\"facts\":[]}"));
        QVERIFY(e.ok);
        QVERIFY(e.proposals.isEmpty());
    }

    void loQueNoEsJsonNoValeYLoMalFormadoSeSalta() {
        QVERIFY(!parseExtraction(QStringLiteral("No hay nada que recordar.")).ok);
        QVERIFY(!parseExtraction(QStringLiteral("{\"facts\": 3}")).ok);
        const Extraction e = parseExtraction(QStringLiteral(
            "{\"facts\":[{\"op\":\"add\",\"subject\":\"yo\"},{\"op\":\"borrar\",\"subject\":\"yo\",\"attribute\":\"a\","
            "\"value\":\"b\",\"sentence\":\"c\",\"quote\":\"d\"}]}"));
        QVERIFY(e.ok);
        QVERIFY(e.proposals.isEmpty());
        QCOMPARE(e.skipped, 2);
    }

    void tomaComoMuchoTres() {
        QString list;
        for (int i = 0; i < 5; ++i)
            list += QStringLiteral("%1{\"op\":\"add\",\"subject\":\"yo\",\"attribute\":\"a%2\",\"value\":\"v\","
                                   "\"sentence\":\"s\",\"quote\":\"q\"}").arg(i ? "," : "").arg(i);
        const Extraction e = parseExtraction(QStringLiteral("{\"facts\":[") + list + QStringLiteral("]}"));
        QCOMPARE(e.proposals.size(), kMaxProposals);
    }

    void reconoceQueSePideRecordar() {
        QVERIFY(asksToRemember(QStringLiteral("Recuerda que mi hermana se llama Lucía")));
        QVERIFY(asksToRemember(QStringLiteral("oye, apunta que el lunes tengo médico")));
        QVERIFY(asksToRemember(QStringLiteral("No olvides que soy alérgico")));
        QVERIFY(asksToRemember(QStringLiteral("Please remember that I live in Oviedo")));
        QVERIFY(asksToRemember(QStringLiteral("Don't forget I'm vegetarian")));
        QVERIFY(!asksToRemember(QStringLiteral("Mi hermana se llama Lucía")));
        QVERIFY(!asksToRemember(QStringLiteral("¿Recuerdas la película de ayer?")));
        QVERIFY(!asksToRemember(QStringLiteral("I remembered my keys")));
    }

    // Pedir un documento gana a «apunta»: entonces sí se crea.
    void reconoceQueSePideUnDocumento() {
        QVERIFY(asksForDocument(QStringLiteral("Apunta en un documento la lista de la compra")));
        QVERIFY(asksForDocument(QStringLiteral("recuerda que mañana hay reunión y hazme un PDF")));
        QVERIFY(asksForDocument(QStringLiteral("anótalo en una nota")));
        QVERIFY(asksForDocument(QStringLiteral("Remember this and save it to a file")));
        QVERIFY(!asksForDocument(QStringLiteral("Recuerda que mi perro se llama Byte")));
        QVERIFY(!asksForDocument(QStringLiteral("Remember that I live in Oviedo")));
        QVERIFY(!asksForDocument(QStringLiteral("Apunta que el lunes tengo médico")));
    }

    void elExtractorSoloVeElMensajeDeLaPersona() {
        const QJsonArray messages = extractionMessages(QStringLiteral("Recuerda que vivo en Oviedo"));
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages[0].toObject().value("role").toString(), QStringLiteral("system"));
        QVERIFY(messages[1].toObject().value("content").toString().contains(QStringLiteral("Recuerda que vivo en Oviedo")));
    }

    // ---- Personalidad ----

    void sinPersonalidadNoHayBloque() {
        QVERIFY(hexcore::personalityBlock({}).isEmpty());
        hexcore::Personality p;
        p.tone = QStringLiteral("neutral");
        QVERIFY(hexcore::personalityBlock(p).isEmpty());
    }

    void elBloqueDePersonalidadLlevaLoQueSeDijo() {
        hexcore::Personality p;
        p.name = QStringLiteral("Hex");
        p.userName = QStringLiteral("Andrés");
        p.tone = QStringLiteral("direct");
        p.instructions = QStringLiteral("Contesta corto.");
        const QString block = hexcore::personalityBlock(p);
        QVERIFY(block.contains(QStringLiteral("Hex")));
        QVERIFY(block.contains(QStringLiteral("Andrés")));
        QVERIFY(block.contains(QStringLiteral("Contesta corto.")));
        QVERIFY(block.contains(QStringLiteral("direct"), Qt::CaseInsensitive) || block.contains(QStringLiteral("brief"), Qt::CaseInsensitive));
    }
};

QTEST_GUILESS_MAIN(MemoryRulesTest)
#include "test_memory_rules.moc"
