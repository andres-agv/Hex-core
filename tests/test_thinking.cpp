#include <QTest>

#include "hexcore/thinking.hpp"

using hexcore::splitThinking;
using hexcore::ThinkingSplit;

namespace {
const QString kOpen = QStringLiteral("<think>");
const QString kClose = QStringLiteral("</think>");
}

class ThinkingTest : public QObject {
    Q_OBJECT
private slots:
    // Un modelo que no piensa: no hay marcas y todo es respuesta, tal cual.
    void sinMarcasTodoEsRespuesta() {
        const ThinkingSplit s = splitThinking(QStringLiteral("  hola <think> x"), {}, {}, false, true);
        QCOMPARE(s.answer, QStringLiteral("  hola <think> x"));
        QVERIFY(s.thinking.isEmpty() && !s.open);
    }

    // El modelo abre y cierra él el razonamiento.
    // El modelo cierra, contesta, y vuelve a «cerrar» sin haber abierto: creía
    // que seguía razonando. La respuesta es la que ya dio; lo de detrás no se ve.
    void unCierreSueltoNoSeVe() {
        ThinkingSplit s = splitThinking(QStringLiteral("pienso</think>\n\nMe va bien. </think>\n\nLo siento, me perdí."),
                                        kOpen, kClose, true, true);
        QCOMPARE(s.thinking, QStringLiteral("pienso"));
        QCOMPARE(s.answer, QStringLiteral("Me va bien."));
        QVERIFY(!s.open);
        // Sin haber dicho nada todavía, la marca solo se quita.
        s = splitThinking(QStringLiteral("pienso</think>\n</think>\nLo siento."), kOpen, kClose, true, true);
        QCOMPARE(s.answer, QStringLiteral("Lo siento."));
        // A medias, media marca de cierre al final se espera, no se enseña.
        s = splitThinking(QStringLiteral("pienso</think>digo </thi"), kOpen, kClose, true, false);
        QCOMPARE(s.answer, QStringLiteral("digo "));
    }

    void elModeloAbreYCierra() {
        const ThinkingSplit s =
            splitThinking(QStringLiteral("<think>\nle doy vueltas\n</think>\n\nLa respuesta."), kOpen, kClose, false, true);
        QCOMPARE(s.thinking, QStringLiteral("le doy vueltas"));
        QCOMPARE(s.answer, QStringLiteral("La respuesta."));
        QVERIFY(!s.open);
    }

    // La plantilla dejó el razonamiento abierto: el texto empieza dentro.
    void elPromptLoDejaAbierto() {
        ThinkingSplit s = splitThinking(QStringLiteral("pienso</think>digo"), kOpen, kClose, true, true);
        QCOMPARE(s.thinking, QStringLiteral("pienso"));
        QCOMPARE(s.answer, QStringLiteral("digo"));
        // Sin pedirle pensar, lo mismo es todo respuesta menos la marca suelta.
        s = splitThinking(QStringLiteral("digo sin pensar"), kOpen, kClose, false, true);
        QCOMPARE(s.answer, QStringLiteral("digo sin pensar"));
        QVERIFY(s.thinking.isEmpty());
    }

    // Aún no ha cerrado: todo lo que hay es razonamiento y sigue abierto.
    void aMediasSigueAbierto() {
        const ThinkingSplit s = splitThinking(QStringLiteral("voy pensando"), kOpen, kClose, true, false);
        QCOMPARE(s.thinking, QStringLiteral("voy pensando"));
        QVERIFY(s.answer.isEmpty() && s.open);
    }

    // Mientras llega el texto, media marca al final no se enseña como texto.
    void mediaMarcaSeRetiene() {
        ThinkingSplit s = splitThinking(QStringLiteral("pienso</thi"), kOpen, kClose, true, false);
        QCOMPARE(s.thinking, QStringLiteral("pienso"));
        QVERIFY(s.open);
        s = splitThinking(QStringLiteral("hola <th"), kOpen, kClose, false, false);
        QCOMPARE(s.answer, QStringLiteral("hola "));
        // Al terminar ya no era una marca: se enseña.
        s = splitThinking(QStringLiteral("hola <th"), kOpen, kClose, false, true);
        QCOMPARE(s.answer, QStringLiteral("hola <th"));
        // Un «<» que no empieza marca no se retiene.
        s = splitThinking(QStringLiteral("a < b"), kOpen, kClose, false, false);
        QCOMPARE(s.answer, QStringLiteral("a < b"));
    }

    // Si razona en varios trozos, se juntan; la respuesta también.
    void variosTrozos() {
        const ThinkingSplit s = splitThinking(
            QStringLiteral("<think>uno</think>A <think>dos</think>B"), kOpen, kClose, false, true);
        QCOMPARE(s.thinking, QStringLiteral("uno\n\ndos"));
        QCOMPARE(s.answer, QStringLiteral("A B"));
    }

    // El motor solo anuncia la de cierre: el razonamiento solo existe si el
    // prompt lo dejó abierto.
    void soloMarcaDeCierre() {
        const ThinkingSplit s = splitThinking(QStringLiteral("pienso</think>digo"), {}, kClose, true, true);
        QCOMPARE(s.thinking, QStringLiteral("pienso"));
        QCOMPARE(s.answer, QStringLiteral("digo"));
    }
};

QTEST_GUILESS_MAIN(ThinkingTest)
#include "test_thinking.moc"
