// Cómo se ve la respuesta mientras llega: la lista la sigue sin saltos.
// La ventana de verdad sobre el runtime de mentira; lo común, en window_test_support.
#include <functional>

#include <QFile>
#include <QTextStream>

#include "window_test_support.hpp"

namespace {

// Una respuesta como las que escribe un modelo: párrafos, listas, negritas, un
// título, una regla y código. Llega a trozos, y a medias el Markdown es otro.
const QString kAnswer = QStringLiteral(
    "Claro, te lo explico paso a paso.\n\n"
    "El **Apple II** salió en 1977 y fue uno de los primeros ordenadores personales que se vendió "
    "montado, con teclado y con gráficos en color, algo que entonces no era nada corriente.\n\n"
    "## Lo que traía\n\n"
    "- Un procesador **6502** a 1 MHz\n"
    "- Entre 4 y 48 KB de memoria, ampliable con tarjetas\n"
    "- Ocho ranuras de expansión, que fue lo que de verdad lo hizo durar tantos años en el mercado\n"
    "- BASIC en la ROM\n\n"
    "Para ponerlo en marcha:\n\n"
    "1. Conecta el monitor\n"
    "2. Enciende con el interruptor de atrás\n"
    "3. Escribe `PRINT \"HOLA\"` y pulsa *Return*\n\n"
    "---\n\n"
    "Un programa mínimo:\n\n"
    "```basic\n10 PRINT \"HOLA\"\n20 GOTO 10\n```\n\n"
    "Y con eso ya lo tienes funcionando. Si quieres, te cuento también cómo se cargaban los programas "
    "desde una cinta de casete, que era lo habitual antes de que llegara la unidad de disco.\n\n"
    "- Primero\n- Segundo\n- Tercero\n\n"
    "Eso es todo por ahora.");

}

class MainWindowStreamingTest : public WindowTestBase {
    Q_OBJECT

private slots:
    void init() { resetSettings(); }

    // Mientras llega el texto, el final de la lista sigue a la vista y lo ya
    // escrito solo sube: nunca da un salto hacia abajo ni se queda atrás.
    void laListaSigueElTextoSinSaltos() {
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        // Algo de conversación antes, para que la lista ya no quepa en la ventana.
        for (int i = 0; i < 3; ++i) {
            chat.send(kAnswer.left(700));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        }
        // El turno que se queda «generando»: su texto lo pone la prueba, a trozos.
        chat.send(QStringLiteral("lento"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Generating, 5000);
        auto* list = window->findChild<QQuickItem*>("messages");
        QVERIFY(list);
        const int row = chat.messages()->rowCount() - 1;
        QTest::qWait(600);

        QFile trace(qEnvironmentVariable("HEXCORE_TRACE"));
        const bool tracing = !trace.fileName().isEmpty() && trace.open(QIODevice::WriteOnly);
        QTextStream out(&trace);

        qreal lastTop = 1e9;
        int jumps = 0, behind = 0, fractional = 0;
        QString worst;
        for (qsizetype n = 1; n <= kAnswer.size(); ++n) {
            chat.messages()->setText(row, kAnswer.left(n));
            QTest::qWait(1);
            // Un fotograma a media respuesta, para ver cómo sale lo último.
            if (n == 330 && qEnvironmentVariableIsSet("HEXCORE_SCREENSHOT")) {
                QTest::qWait(200);
                QVERIFY(window->grabWindow().save(
                    QDir(qEnvironmentVariable("HEXCORE_SCREENSHOT")).filePath("hex-core_streaming.png")));
            }
            QQuickItem* item = nullptr;
            QVERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, row)));
            QVERIFY(item);
            const qreal top = item->mapToScene(QPointF(0, 0)).y();
            const qreal contentY = list->property("contentY").toDouble();
            const qreal end = list->property("originY").toDouble() + list->property("contentHeight").toDouble();
            const qreal gap = end - (contentY + list->height());
            const QString tail = kAnswer.mid(qMax<qsizetype>(0, n - 12), qMin<qsizetype>(12, n)).replace('\n', "\\n");
            if (tracing)
                out << n << '\t' << top << '\t' << contentY << '\t' << gap << '\t' << item->height() << '\t' << tail << '\n';
            // Lo escrito baja: un salto.
            if (top > lastTop + 0.5) {
                ++jumps;
                worst += QStringLiteral("[%1 baja %2 tras «%3»] ").arg(n).arg(top - lastTop).arg(tail);
            }
            if (qAbs(gap) > 0.5)
                ++behind;
            if (qAbs(contentY - qRound(contentY)) > 0.01 || qAbs(top - qRound(top)) > 0.01)
                ++fractional;
            lastTop = top;
        }
        // Cada trozo de texto mide píxeles enteros: sus líneas también.
        int pieces = 0;
        const std::function<void(QQuickItem*)> walk = [&](QQuickItem* item) {
            if (item->objectName() == QLatin1String("modelMessage") && item->isVisible() && item->height() > 0) {
                ++pieces;
                const qreal h = item->implicitHeight();
                if (qAbs(h - qRound(h)) > 0.01)
                    worst += QStringLiteral("[trozo de %1 px] ").arg(h);
            }
            for (QQuickItem* child : item->childItems())
                walk(child);
        };
        walk(window->contentItem());
        QVERIFY(pieces > 0);
        QVERIFY2(!worst.contains(QStringLiteral("trozo")), qPrintable(worst.left(900)));
        QVERIFY2(jumps == 0, qPrintable(worst.left(900)));
        QCOMPARE(behind, 0);
        QCOMPARE(fractional, 0);
    }

    // Si la persona sube a leer mientras responde, la lista no la devuelve
    // abajo con cada trozo; al volver ella al final, la sigue otra vez.
    void subirMientrasRespondeSeRespeta() {
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        for (int i = 0; i < 3; ++i) {
            chat.send(kAnswer.left(700));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        }
        chat.send(QStringLiteral("lento"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Generating, 5000);
        auto* list = window->findChild<QQuickItem*>("messages");
        QVERIFY(list);
        const int row = chat.messages()->rowCount() - 1;
        // Ya lleva escrito bastante, que la respuesta llene la vista.
        chat.messages()->setText(row, kAnswer.left(700));
        QTest::qWait(300);
        // Sube, como al arrastrar la barra o con la rueda.
        for (int i = 0; i < 2; ++i) {
            list->setProperty("contentY", list->property("contentY").toDouble() - 100);
            QTest::qWait(20);
        }
        QTest::qWait(100);
        // La respuesta crece hacia abajo: con la vista quieta, su principio
        // sigue en el mismo sitio.
        const auto answerTop = [&] {
            QQuickItem* item = nullptr;
            QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, row));
            return item ? item->mapToScene(QPointF(0, 0)).y() : qreal(-1e9);
        };
        const qreal topY = answerTop();
        QVERIFY(topY > -1e9);
        QVERIFY(!list->property("following").toBool());
        for (qsizetype n = 700; n <= 1300; n += 7) {
            chat.messages()->setText(row, kAnswer.left(n));
            QTest::qWait(1);
        }
        QVERIFY2(qAbs(answerTop() - topY) < 1, qPrintable(QStringLiteral("%1 -> %2").arg(topY).arg(answerTop())));
        QVERIFY(!list->property("following").toBool());
        // De vuelta al final, lo sigue.
        QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtEnd"));
        QTRY_VERIFY(list->property("following").toBool());
        chat.messages()->setText(row, kAnswer.left(1400));
        const auto atEnd = [&] {
            const qreal end = list->property("originY").toDouble() + list->property("contentHeight").toDouble();
            return qAbs(end - (list->property("contentY").toDouble() + list->height())) < 1;
        };
        QTRY_VERIFY(atEnd());
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
    }

    // Tras usar herramientas, la respuesta empieza justo debajo de ellas: sin
    // hueco, ni mientras llega ni al acabar.
    void traLasHerramientasNoQuedaHueco() {
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("lento"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Generating, 5000);
        auto* list = window->findChild<QQuickItem*>("messages");
        QVERIFY(list);
        auto* model = chat.messages();
        const int row = model->rowCount() - 1;
        // Cuánto queda entre el bloque de la web y el principio de la respuesta.
        const auto gap = [&] {
            QQuickItem* item = nullptr;
            QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, row));
            auto* sources = item ? item->findChild<QQuickItem*>("sources") : nullptr;
            auto* answer = item ? item->findChild<QQuickItem*>("answerText") : nullptr;
            if (!sources || !answer || !sources->isVisible())
                return qreal(-1);
            return answer->mapToItem(item, QPointF(0, 0)).y() - (sources->mapToItem(item, QPointF(0, 0)).y() + sources->height());
        };
        model->setThinking(row, QStringLiteral("Voy a buscar tiendas.\nPrimero una busqueda.").repeated(8));
        QTest::qWait(150);
        for (int i = 0; i < 4; ++i) {
            model->setActivity(row, QStringLiteral("Buscando «parafina %1»…").arg(i));
            QTest::qWait(150);
        }
        model->setSources(row, {QVariantMap{{"title", "Uno"}, {"url", "https://example.org/1"}, {"host", "example.org"}},
                                QVariantMap{{"title", "Dos"}, {"url", "https://example.org/2"}, {"host", "example.org"}}});
        model->setToolsUsed(row, {QVariantMap{{"name", "web_search"}, {"count", 4}, {"failed", 1}, {"ms", 5000}},
                                  QVariantMap{{"name", "web_read"}, {"count", 2}, {"failed", 0}, {"ms", 2600}}});
        model->setActivity(row, QString());
        QTest::qWait(150);
        const QString longAnswer = kAnswer + QStringLiteral("\n\n") + kAnswer + QStringLiteral("\n\n") + kAnswer;
        for (qsizetype n = 1; n <= longAnswer.size(); n += 3) {
            model->setText(row, longAnswer.left(n));
            QTest::qWait(1);
        }
        QTRY_VERIFY2(gap() >= 0 && gap() <= 12, qPrintable(QString::number(gap())));
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        // Al acabar se recoloca: se le da un momento y tiene que seguir en su sitio.
        QTest::qWait(300);
        QVERIFY2(gap() >= 0 && gap() <= 12, qPrintable(QString::number(gap())));
    }

    // Con la barra cogida, la lista no se va sola al final aunque la
    // respuesta crezca: antes saltaba abajo, la barra la subía y así sin parar.
    void conLaBarraCogidaNoSeVaAlFinal() {
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        for (int i = 0; i < 3; ++i) {
            chat.send(kAnswer.left(700));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        }
        chat.send(QStringLiteral("lento"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Generating, 5000);
        auto* list = window->findChild<QQuickItem*>("messages");
        QVERIFY(list);
        auto* bar = list->findChild<QQuickItem*>("messagesBar");
        QVERIFY(bar);
        const int row = chat.messages()->rowCount() - 1;
        chat.messages()->setText(row, kAnswer.left(700));
        QTest::qWait(300);
        QVERIFY(list->property("following").toBool());
        // Coge la barra por su asa, que está abajo del todo.
        const qreal position = bar->property("position").toDouble();
        const qreal size = bar->property("size").toDouble();
        const QPoint handle = bar->mapToScene(QPointF(bar->width() / 2, (position + size / 2) * bar->height())).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, handle);
        QTest::qWait(50);
        const qreal still = list->property("contentY").toDouble();
        for (qsizetype n = 700; n <= 1300; n += 30) {
            chat.messages()->setText(row, kAnswer.left(n));
            QTest::qWait(5);
        }
        QTest::qWait(100);
        // Unos píxeles son el redondeo del asa; irse al final son más de cien.
        QVERIFY2(qAbs(list->property("contentY").toDouble() - still) < 10,
                 qPrintable(QStringLiteral("%1 -> %2").arg(still).arg(list->property("contentY").toDouble())));
        QTest::mouseRelease(window, Qt::LeftButton, {}, handle);
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
    }

    // Mientras llega, la vista pinta en cuanto cambia el texto (el ritmo lo
    // marca ChatSession, ver ChatSessionTurnTest::seAgrupaLoQueLlega) y lo
    // último se ve sin esperar a que llegue más.
    void mientrasLlegaSePintaLoUltimo() {
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        chat.start(m_settings.runtimePath(), m_settings.modelPath(), m_settings.engineArguments());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("lento"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Generating, 5000);
        auto* list = window->findChild<QQuickItem*>("messages");
        QVERIFY(list);
        const int row = chat.messages()->rowCount() - 1;
        QTest::qWait(300);
        QQuickItem* item = nullptr;
        QVERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, row)));
        QVERIFY(item);
        auto* answer = item->findChild<QQuickItem*>("answerText");
        QVERIFY(answer);
        for (qsizetype n = 40; n <= 400; n += 40) {
            chat.messages()->setText(row, kAnswer.left(n));
            QCOMPARE(answer->property("shown").toString(), kAnswer.left(n));
        }
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
    }
};

QTEST_MAIN(MainWindowStreamingTest)
#include "test_main_window_streaming.moc"
