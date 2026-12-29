// Los observadores del agente (`hexcore::Watchers`): que Hex los lance, los
// corte a su hora, apunte cómo acabaron y sepa qué hacer con ellos al volver a
// abrirse. Con procesos de verdad.
#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

#include "watcher_fixture.hpp"

using hexcore::Watcher;
using hexcore::Watchers;

class WatchersTest : public QObject {
    Q_OBJECT
private:
    static QString stateOf(const Watchers& watchers, qint64 id) {
        const auto w = watchers.find(id);
        return w ? w->state + (w->reason.isEmpty() ? QString() : QLatin1Char('/') + w->reason) : QString();
    }
    static bool says(const Watchers& watchers, qint64 id, const QString& text) {
        return QTest::qWaitFor([&] { return watchers.output(id).contains(text); }, 20000);
    }

private slots:
    // Los que acaban solos: bien, con su salida; y mal, con su código.
    void apuntaComoAcabaCadaUno() {
        Watchers watchers;
        QVERIFY(watchers.open({}));
        QString error;
        const qint64 good = watchers.create(wanted("la descarga", ending("ya está", 0)), &error);
        const qint64 bad = watchers.create(wanted("la web", ending("no contesta", 3)), &error);
        QVERIFY2(good && bad && good != bad, qPrintable(error));
        QCOMPARE(watchers.activeList().size(), 2);
        QTRY_COMPARE_WITH_TIMEOUT(watchers.activeCount(), 0, 30000);
        QCOMPARE(stateOf(watchers, good), QStringLiteral("done"));
        QCOMPARE(stateOf(watchers, bad), QStringLiteral("failed"));
        QCOMPARE(watchers.find(bad)->exitCode, 3);
        QCOMPARE(watchers.output(bad), QStringLiteral("no contesta"));
        QVERIFY(watchers.report(bad, 1000).contains(QStringLiteral("with exit code 3")));
        QCOMPARE(watchers.inactiveList().size(), 2);
    }

    // Un comando que acaba en un comentario corre igual y deja su código: en
    // Linux el comentario se comía el final de lo que Hex pone detrás.
    void correElQueAcabaEnUnComentario() {
        Watchers watchers;
        QVERIFY(watchers.open({}));
        const qint64 id = watchers.create(wanted("la web", QStringLiteral("echo 'avisado' # y ya")), nullptr);
        QVERIFY(id);
        QTRY_COMPARE_WITH_TIMEOUT(watchers.activeCount(), 0, 30000);
        QCOMPARE(stateOf(watchers, id), QStringLiteral("done"));
        QCOMPARE(watchers.output(id), QStringLiteral("avisado"));
    }

    // Uno de un rato que no acaba nunca: lo corta Hex a su hora, con los
    // procesos que abrió él.
    void cortaASuHoraConSusHijos() {
#ifdef Q_OS_WIN
        const QString command = QStringLiteral(
            "$p = Start-Process ping -ArgumentList '-n','120','127.0.0.1' -PassThru -WindowStyle Hidden; "
            "Write-Output \"hijo $($p.Id).\"; Start-Sleep -Seconds 120");
#else
        const QString command = QStringLiteral("sleep 120 & echo \"hijo $!.\"; wait");
#endif
        Watchers watchers;
        QVERIFY(watchers.open({}));
        watchers.setMinuteForTests(6000);
        const qint64 id = watchers.create(wanted("la temperatura", command, "for", 1), nullptr);
        QVERIFY(id);
        QVERIFY(says(watchers, id, QStringLiteral("hijo")));
        const qint64 pid = watchers.find(id)->pid;
        const qint64 child = QRegularExpression("hijo (\\d+)\\.").match(watchers.output(id)).captured(1).toLongLong();
        QVERIFY(alive(pid) && child && alive(child));
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(watchers, id), QStringLiteral("expired"), 20000);
        QTRY_VERIFY_WITH_TIMEOUT(!alive(pid) && !alive(child), 10000);
        // Se quedó corto: el mismo otra vez, con más tiempo. Y si aún corre, se alarga.
        QVERIFY(watchers.resume(id, 10, nullptr));
        QCOMPARE(stateOf(watchers, id), QStringLiteral("active"));
        const QDateTime before = watchers.find(id)->expires;
        const qint64 again = watchers.find(id)->pid;
        QVERIFY(watchers.resume(id, 100, nullptr));
        QCOMPARE(watchers.find(id)->pid, again);
        QVERIFY(watchers.find(id)->expires > before);
        // Borrado del todo: parado, fuera de la lista y sin su salida.
        const QString log = watchers.find(id)->log;
        QVERIFY(QFile::exists(log));
        QVERIFY(watchers.remove(id));
        QTRY_VERIFY_WITH_TIMEOUT(!alive(again), 10000);
        QVERIFY(watchers.all().isEmpty());
        QTRY_VERIFY(!QFile::exists(log) || QFile::remove(log));
    }

    // Al cerrar Hex se paran todos. Al abrirlo arrancan los de siempre y los que
    // aún tienen tiempo; los que iban a acabar solos esperan a la vista.
    void alVolverAAbrirHex() {
        QTemporaryDir data;
        qint64 always, timed, once, late, off;
        QList<qint64> pids;
        {
            Watchers watchers;
            QVERIFY(watchers.open(data.path()));
            always = watchers.create(wanted("la web", watching("web"), "always"), nullptr);
            timed = watchers.create(wanted("un rato", watching("rato"), "for", 60), nullptr);
            once = watchers.create(wanted("la descarga", watching("descarga")), nullptr);
            off = watchers.create(wanted("otra web", watching("otra"), "always"), nullptr);
            watchers.setMinuteForTests(1500);
            late = watchers.create(wanted("ya caducado", watching("caducado"), "for", 1), nullptr);
            QVERIFY(watchers.stopByPerson(double(off)));
            for (const Watcher& w : watchers.all())
                if (w.active())
                    pids.append(w.pid);
            QCOMPARE(pids.size(), 4);
        }
        for (const qint64 pid : std::as_const(pids))
            QTRY_VERIFY_WITH_TIMEOUT(!alive(pid), 10000);
        QTest::qWait(1600);
        Watchers watchers;
        QVERIFY(watchers.open(data.path()));
        QCOMPARE(stateOf(watchers, always), QStringLiteral("active"));
        QCOMPARE(stateOf(watchers, timed), QStringLiteral("active"));
        QCOMPARE(stateOf(watchers, once), QStringLiteral("stopped/closed"));
        QCOMPARE(stateOf(watchers, late), QStringLiteral("expired"));
        // El que paró la persona no vuelve solo, aunque sea de siempre.
        QCOMPARE(stateOf(watchers, off), QStringLiteral("stopped/person"));
        QVERIFY(says(watchers, always, QStringLiteral("web")));
        QVERIFY(watchers.resumeByPerson(double(once)));
        QCOMPARE(stateOf(watchers, once), QStringLiteral("active"));
    }

    // Hex se cayó: el que sigue vivo vuelve a ser suyo. Un número de proceso que
    // ahora es de otro ni se da por bueno ni se toca.
    void trasUnaCaida() {
        QTemporaryDir data;
        Watchers crashed;
        QVERIFY(crashed.open(data.path()));
        const qint64 id = crashed.create(wanted("la web", watching("web"), "always"), nullptr);
        const qint64 stolen = crashed.create(wanted("la descarga", watching("descarga")), nullptr);
        QVERIFY(id && stolen);
        const qint64 pid = crashed.find(id)->pid;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "robo");
            db.setDatabaseName(data.filePath("watchers.db"));
            QVERIFY(db.open());
            QSqlQuery q(db);
            // El mismo número que esta prueba, que no es ese proceso.
            QVERIFY(q.exec(QStringLiteral("UPDATE watchers SET pid = %1, pid_started = 1 WHERE id = %2")
                               .arg(QCoreApplication::applicationPid())
                               .arg(stolen)));
        }
        QSqlDatabase::removeDatabase("robo");
        Watchers watchers;
        QVERIFY(watchers.open(data.path()));
        QCOMPARE(stateOf(watchers, id), QStringLiteral("active"));
        QCOMPARE(watchers.find(id)->pid, pid);
        QCOMPARE(stateOf(watchers, stolen), QStringLiteral("stopped/lost"));
        QVERIFY(watchers.stop(id, QStringLiteral("model")));
        QTRY_VERIFY_WITH_TIMEOUT(!alive(pid), 10000);
    }

    // No caben más de cinco, ni dos iguales; y lo que se guarda no crece sin fin.
    void losTopes() {
        Watchers watchers;
        QVERIFY(watchers.open({}));
        for (int i = 0; i < Watchers::kMaxActive; ++i)
            QVERIFY(watchers.create(wanted("uno", watching(QString::number(i))), nullptr));
        QString error;
        QCOMPARE(watchers.create(wanted("otro", watching("0")), &error), 0);
        QVERIFY(error.contains(QStringLiteral("#1 is already running")));
        QCOMPARE(watchers.create(wanted("otro", watching("más")), &error), 0);
        QVERIFY(error.contains(QStringLiteral("already 5 active")));
        for (int i = 0; i < Watchers::kMaxInactive + 5; ++i) {
            Watcher gone = wanted("un comando", "algo");
            gone.pid = 0;
            QVERIFY(watchers.adopt(gone));
            watchers.refresh();
        }
        QCOMPARE(watchers.activeCount(), Watchers::kMaxActive);
        QCOMPARE(watchers.inactiveList().size(), Watchers::kMaxInactive);
    }

    // Lo que se le cuenta al modelo con cada mensaje: los que corren, siempre;
    // el que acabó, una vez; los de otras conversaciones, solo cuántos.
    void loQueSeLeCuentaAlModelo() {
        Watchers watchers;
        QVERIFY(watchers.open({}));
        QVERIFY(watchers.note(1).isEmpty());
        const qint64 web = watchers.create(wanted("la \"web\"", watching("código 503"), "always"), nullptr);
        QVERIFY(says(watchers, web, QStringLiteral("503")));
        const qint64 done = watchers.create(wanted("la descarga", ending("ya está", 0)), nullptr);
        QTRY_COMPARE_WITH_TIMEOUT(watchers.activeCount(), 1, 30000);
        const QString first = watchers.note(1);
        QVERIFY2(first.contains(QStringLiteral("#%1 \"la 'web'\": active, always on, last output: \"código 503\"").arg(web)),
                 qPrintable(first));
        QVERIFY2(first.contains(QStringLiteral("#%1 \"la descarga\": finished well at").arg(done)), qPrintable(first));
        const QString second = watchers.note(1);
        QVERIFY(second.contains(QStringLiteral("active, always on")));
        QVERIFY(!second.contains(QStringLiteral("la descarga")));
        QVERIFY(second.contains(QStringLiteral("1 older ones that are off")));
        const QString elsewhere = watchers.note(7);
        QVERIFY(elsewhere.contains(QStringLiteral("1 active from other conversations")));
        QVERIFY(!elsewhere.contains(QStringLiteral("503")));
    }
};

QTEST_GUILESS_MAIN(WatchersTest)
#include "test_watchers.moc"
