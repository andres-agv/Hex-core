// En Linux, cómo acaba Hex y qué pasa con sus observadores: con SIGTERM sale como
// al cerrarlo y los para (también el que no hace caso); si se cae a medio pararlos,
// lo termina al abrirse. Un proceso de verdad: este mismo ejecutable, que con
// `--hex` hace de Hex.
#include <QCoreApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include <cstdio>

#include "hexcore/stop_signals.hpp"
#include "watcher_fixture.hpp"

using hexcore::Watchers;

class StopSignalsTest : public QObject {
    Q_OBJECT
private slots:
    void alPedirleQueAcabeParaLosObservadores_data() {
        QTest::addColumn<int>("signal");
        QTest::newRow("SIGTERM") << SIGTERM;
        QTest::newRow("SIGHUP") << SIGHUP;
    }
    void alPedirleQueAcabeParaLosObservadores() {
        QFETCH(int, signal);
        QTemporaryDir data;
        QProcess hex;
        hex.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--hex"), data.path()});
        QVERIFY(hex.waitForStarted(10000));
        QByteArray said;
        QTRY_VERIFY_WITH_TIMEOUT((said += hex.readAllStandardOutput()).contains('\n'), 20000);
        const QList<QByteArray> pids = said.trimmed().split(' ');
        QCOMPARE(pids.size(), 2);
        for (const QByteArray& pid : pids)
            QVERIFY2(alive(pid.toLongLong()), pid.constData());
        ::kill(pid_t(hex.processId()), signal);
        QVERIFY(hex.waitForFinished(15000));
        QCOMPARE(hex.exitStatus(), QProcess::NormalExit);
        QCOMPARE(hex.exitCode(), 0);
        for (const QByteArray& pid : pids)
            QVERIFY2(!alive(pid.toLongLong()), pid.constData());
        // Al abrirlo otra vez, el de siempre vuelve: lo paró el cierre, no la persona.
        Watchers watchers;
        QVERIFY(watchers.open(data.path()));
        QCOMPARE(watchers.activeCount(), 1);
    }

    // Con `nohup` sigue al cerrarse la terminal, y SIGTERM lo cierra igual.
    void conNohupSigue() {
        QTemporaryDir data;
        QProcess hex;
        hex.setChildProcessModifier([] { ::signal(SIGHUP, SIG_IGN); });
        hex.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--hex"), data.path()});
        QVERIFY(hex.waitForStarted(10000));
        QByteArray said;
        QTRY_VERIFY_WITH_TIMEOUT((said += hex.readAllStandardOutput()).contains('\n'), 20000);
        ::kill(pid_t(hex.processId()), SIGHUP);
        // Más de lo que tardaría en parar a su observador, que no hace caso.
        QVERIFY(!hex.waitForFinished(6000));
        ::kill(pid_t(hex.processId()), SIGTERM);
        QVERIFY(hex.waitForFinished(15000));
        QCOMPARE(hex.exitCode(), 0);
    }

    // Hex se cae: antes de parar nada (`run`) o a los 0,4 s de pedir que se pare,
    // cuando el `sh` de fuera ya murió y lo de dentro no hace caso. Al abrirlo no
    // queda nada de lo viejo y, si vuelve a arrancar, hay uno solo.
    void seCaeAMedias_data() {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("asked");
        QTest::addColumn<QString>("ends");
        QTest::newRow("until_done, lo paró la persona") << "until_done" << "stop" << "stopped/person";
        QTest::newRow("until_done, borrándolo") << "until_done" << "delete" << "";
        QTest::newRow("until_done, sin pedir nada") << "until_done" << "run" << "stopped/lost";
        QTest::newRow("always, lo paró la persona") << "always" << "stop" << "stopped/person";
        QTest::newRow("always, cerrando Hex") << "always" << "close" << "active/";
        QTest::newRow("always, sin pedir nada") << "always" << "run" << "active/";
        QTest::newRow("for, sin pedir nada") << "for" << "run" << "active/";
    }
    void seCaeAMedias() {
        QFETCH(QString, mode);
        QFETCH(QString, asked);
        QFETCH(QString, ends);
        QTemporaryDir data;
        QProcess hex;
        hex.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--hex"), data.path(), mode, asked});
        QVERIFY(hex.waitForStarted(10000));
        QByteArray said;
        QTRY_VERIFY_WITH_TIMEOUT((said += hex.readAllStandardOutput()).contains('\n'), 20000);
        const qint64 outer = said.trimmed().split(' ').first().toLongLong();
        const qint64 inner = said.trimmed().split(' ').last().toLongLong();
        if (asked == QLatin1String("close"))
            ::kill(pid_t(hex.processId()), SIGTERM);
        if (asked != QLatin1String("run"))
            QTest::qWait(400);
        ::kill(pid_t(hex.processId()), SIGKILL);
        QVERIFY(hex.waitForFinished(10000));
        // Sin Hex, alguien corta el de fuera: lo de dentro se queda solo.
        if (asked == QLatin1String("run"))
            ::kill(pid_t(outer), SIGKILL);
        QTRY_VERIFY_WITH_TIMEOUT(!alive(outer), 5000);
        QVERIFY(alive(inner));

        Watchers watchers;
        QVERIFY(watchers.open(data.path()));
        // Mientras quede lo viejo, ni se da por parado ni hay otro.
        QCOMPARE(watchers.activeCount(), 1);
        QVERIFY(watchers.all().first().stopping());
        const auto state = [&] {
            if (watchers.all().isEmpty())
                return QString();
            const hexcore::Watcher w = watchers.all().first();
            return w.stopping() ? QStringLiteral("stopping") : w.state + QLatin1Char('/') + w.reason;
        };
        QTRY_COMPARE_WITH_TIMEOUT(state(), ends, 15000);
        QVERIFY(!alive(inner));
        if (ends != QLatin1String("active/"))
            return;
        QTRY_VERIFY_WITH_TIMEOUT(childIn(watchers.output(1)) != 0, 20000);
        QVERIFY(childIn(watchers.output(1)) != inner && watchers.find(1)->pid != outer);
    }

    // Hex se cae y, mientras, uno acaba solo y deja un programa abierto: se respeta.
    void acaboSoloSinHex() {
        QTemporaryDir data;
        QProcess hex;
        hex.start(QCoreApplication::applicationFilePath(),
                  {QStringLiteral("--hex"), data.path(), QStringLiteral("until_done"), QStringLiteral("ends")});
        QVERIFY(hex.waitForStarted(10000));
        QByteArray said;
        QTRY_VERIFY_WITH_TIMEOUT((said += hex.readAllStandardOutput()).contains('\n'), 20000);
        ::kill(pid_t(hex.processId()), SIGKILL);
        QVERIFY(hex.waitForFinished(10000));
        const qint64 outer = said.trimmed().split(' ').first().toLongLong();
        const qint64 kept = said.trimmed().split(' ').last().toLongLong();
        QTRY_VERIFY_WITH_TIMEOUT(!alive(outer), 10000);
        {
            Watchers watchers;
            QVERIFY(watchers.open(data.path()));
            QCOMPARE(watchers.all().first().state, QStringLiteral("done"));
        }
        QVERIFY(alive(kept));
        ::kill(pid_t(kept), SIGKILL);
    }
};

// Lo que hace Hex: abrir los observadores, dejar uno y atender a las señales.
// Dice el número de sus dos procesos y, según lo pedido, empieza a pararlo.
static int beHex(QCoreApplication& app, const QStringList& given) {
    Watchers watchers;
    watchers.open(given.value(0));
    const QString asked = given.value(2);
    const qint64 id = watchers.create(wanted("terco", asked == QLatin1String("ends") ? escaping(true) : stubborn(),
                                             given.value(1, QStringLiteral("always")), 30),
                                      nullptr);
    hexcore::quitOnStopSignals();
    if (!QTest::qWaitFor([&] { return childIn(watchers.output(id)) != 0; }, 15000))
        return 2;
    std::printf("%lld %lld\n", (long long)watchers.find(id)->pid, (long long)childIn(watchers.output(id)));
    std::fflush(stdout);
    if (asked == QLatin1String("stop"))
        watchers.stop(id, QStringLiteral("person"));
    else if (asked == QLatin1String("delete"))
        watchers.remove(id);
    return app.exec();
}

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    if (argc >= 3 && qstrcmp(argv[1], "--hex") == 0)
        return beHex(app, app.arguments().mid(2));
    StopSignalsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_stop_signals.moc"
