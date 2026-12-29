// En Linux, al recibir SIGTERM Hex sale como al cerrarlo: para los observadores
// (también el que no hace caso) y los deja apuntados. Un proceso de verdad: este
// mismo ejecutable, que con una carpeta hace de Hex.
#include <QCoreApplication>
#include <QProcess>
#include <QRegularExpression>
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
};

// Lo que hace Hex: abrir los observadores, dejar uno y atender a las señales.
// Dice el número de sus dos procesos.
static int beHex(QCoreApplication& app, const QString& folder) {
    Watchers watchers;
    watchers.open(folder);
    const qint64 id = watchers.create(wanted("terco", stubborn(), "always"), nullptr);
    hexcore::quitOnStopSignals();
    static const QRegularExpression child("hijo (\\d+)\\.");
    if (!QTest::qWaitFor([&] { return child.match(watchers.output(id)).hasMatch(); }, 15000))
        return 2;
    std::printf("%lld %s\n", (long long)watchers.find(id)->pid,
                qPrintable(child.match(watchers.output(id)).captured(1)));
    std::fflush(stdout);
    return app.exec();
}

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    if (argc == 3 && qstrcmp(argv[1], "--hex") == 0)
        return beHex(app, QString::fromLocal8Bit(argv[2]));
    StopSignalsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_stop_signals.moc"
