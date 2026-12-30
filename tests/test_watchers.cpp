// Los observadores del agente (`hexcore::Watchers`): que Hex los lance, los
// corte a su hora, apunte cómo acabaron y sepa qué hacer con ellos al volver a
// abrirse. Con procesos de verdad.
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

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

    // Avisa con sus líneas HEX_EVENT, una vez cada una, y queda apuntado con lo
    // que se le encargó. Tras abrir Hex otra vez no se repite lo ya dicho.
    void loQueAvisa() {
        QTemporaryDir dir;
        const QString data = dir.filePath(QStringLiteral("watchers.db"));
        qint64 id = 0;
        {
            Watchers watchers;
            QVERIFY(watchers.open(data));
            QStringList said;
            connect(&watchers, &Watchers::happened, this, [&](qint64, const QString& what, const QString& text) {
                said.append(what + QLatin1Char(':') + text);
            });
            Watcher w = wanted("la web", QStringLiteral("echo 'HEX_EVENT: uno'; echo 'dice HEX_EVENT: no'; "
                                                        "echo 'HEX_EVENT:'; echo 'HEX_EVENT: dos  y'; sleep 120"));
            w.wake = QStringLiteral("Reiníciala");
            id = watchers.create(w, nullptr);
            QVERIFY(id);
            QTRY_COMPARE_WITH_TIMEOUT(said, (QStringList{"event:uno", "event:dos y"}), 20000);
            QTest::qWait(1500);
            QCOMPARE(said.size(), 2);
            QVERIFY(watchers.report(id, 1000).contains(QStringLiteral("dos y")));
            // El que acaba con un aviso sin salto de línea: también vale.
            said.clear();
#ifdef Q_OS_WIN
            const QString cut = QStringLiteral("[Console]::Write('HEX_EVENT: tres')");
#else
            const QString cut = QStringLiteral("printf 'HEX_EVENT: tres'");
#endif
            QVERIFY(watchers.create(wanted("corto", cut), nullptr));
            QTRY_COMPARE_WITH_TIMEOUT(said, (QStringList{"event:tres", "ended:"}), 20000);
        }
        Watchers again;
        int said = 0;
        connect(&again, &Watchers::happened, this, [&] { ++said; });
        QVERIFY(again.open(data));
        QCOMPARE(again.find(id)->wake, QStringLiteral("Reiníciala"));
        QCOMPARE(again.find(id)->lastEvent, QStringLiteral("dos y"));
        QVERIFY(again.find(id)->lastEventAt.isValid());
        QTest::qWait(1500);
        QCOMPARE(said, 0);
    }

    // Uno de un rato que no acaba nunca: lo corta Hex a su hora, con los
    // procesos que abrió él.
    void cortaASuHoraConSusHijos() {
#ifdef Q_OS_WIN
        const QString command = stubborn();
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
        QTRY_VERIFY_WITH_TIMEOUT(watchers.all().isEmpty(), 10000);
        QVERIFY(!alive(again));
        QTRY_VERIFY(!QFile::exists(log) || QFile::remove(log));
    }

    // Uno que no hace caso de SIGTERM: en Linux moría el `sh` de fuera, lo de
    // dentro seguía y Hex lo daba por parado. Sigue activo hasta que no queda
    // nada; así, reactivarlo no deja dos. Igual al caducar, al borrarlo y al
    // cerrar Hex, y pedirlo vuelve al momento.
    void elQueNoQuiereAcabar() {
        QList<qint64> pids;
        qint64 again = 0;
        {
            Watchers watchers;
            QVERIFY(watchers.open({}));
            const auto start = [&](const QString& name, const QString& mode, int minutes = 0) {
                return watchers.create(wanted(name, stubborn() + QStringLiteral(" # ") + name, mode, minutes), nullptr);
            };
            const auto childOf = [&](qint64 id) {
                return QRegularExpression("hijo (\\d+)\\.").match(watchers.output(id)).captured(1).toLongLong();
            };
            const qint64 stopped = start("parado", "always");
            const qint64 deleted = start("borrado", "until_done");
            const qint64 closed = start("cerrado", "until_done");
            watchers.setMinuteForTests(6000);
            const qint64 expired = start("caducado", "for", 1);
            for (const qint64 id : {stopped, deleted, closed, expired}) {
                QVERIFY(id && says(watchers, id, QStringLiteral("hijo")));
                pids.append(childOf(id));
                pids.append(watchers.find(id)->pid);
            }
            for (const qint64 pid : std::as_const(pids))
                QVERIFY(pid && alive(pid));

            QElapsedTimer clock;
            clock.start();
            QVERIFY(watchers.stop(stopped, QStringLiteral("person")));
            QVERIFY(watchers.remove(deleted));
            QVERIFY2(clock.elapsed() < 1000, qPrintable(QString::number(clock.elapsed())));
            QVERIFY(watchers.find(stopped)->active() && watchers.find(stopped)->stopping());
            QString why;
            QVERIFY(!watchers.resume(stopped, 0, &why));
            QVERIFY2(why.contains(QStringLiteral("still being stopped")), qPrintable(why));
            // Muere el de fuera; mientras viva el de dentro, no se da por parado.
            QTRY_VERIFY_WITH_TIMEOUT(!alive(pids.at(1)), 10000);
            const bool inside = alive(pids.at(0));
            QVERIFY(!inside || watchers.find(stopped)->active());
            QTRY_COMPARE_WITH_TIMEOUT(stateOf(watchers, stopped), QStringLiteral("stopped/person"), 10000);
            QVERIFY(!alive(pids.at(0)) && !alive(pids.at(1)));
            QTRY_VERIFY_WITH_TIMEOUT(!watchers.find(deleted), 10000);
            QVERIFY(!alive(pids.at(2)) && !alive(pids.at(3)));
            QTRY_COMPARE_WITH_TIMEOUT(stateOf(watchers, expired), QStringLiteral("expired"), 20000);
            QVERIFY(!alive(pids.at(6)) && !alive(pids.at(7)));
            // Y uno al que Hex ya estaba parando cuando se cierra.
            QVERIFY(watchers.resumeByPerson(double(stopped)));
            QVERIFY(says(watchers, stopped, QStringLiteral("hijo")));
            again = childOf(stopped);
            QVERIFY(again && alive(again) && watchers.stopByPerson(double(stopped)));
        }
        for (const qint64 pid : std::as_const(pids))
            QVERIFY(!alive(pid));
        QVERIFY(!alive(again));
    }

    // Lo cortan desde fuera y queda a medias: Hex acaba con el resto antes de
    // darlo por parado.
    void elQueQuedaAMedias() {
#ifdef Q_OS_WIN
        QSKIP("en Windows no se sabe qué abrió el que ya murió");
#else
        Watchers watchers;
        QVERIFY(watchers.open({}));
        const qint64 id = watchers.create(wanted("la web", stubborn(), "always"), nullptr);
        QVERIFY(id && says(watchers, id, QStringLiteral("hijo")));
        const qint64 child = QRegularExpression("hijo (\\d+)\\.").match(watchers.output(id)).captured(1).toLongLong();
        QVERIFY(child && alive(child));
        ::kill(pid_t(watchers.find(id)->pid), SIGTERM);
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(watchers, id), QStringLiteral("stopped/outside"), 10000);
        QVERIFY(!alive(child));
#endif
    }

    // Uno de siempre al que cortan desde fuera (el administrador de tareas, el
    // sistema sin memoria) vuelve al abrir Hex: solo no vuelve si lo pararon la
    // persona o el modelo, aunque justo antes ya se hubiera muerto.
    void elDeSiempreVuelveSiLoCortan() {
        QTemporaryDir data;
        qint64 outside, person;
        {
            Watchers watchers;
            QVERIFY(watchers.open(data.path()));
            outside = watchers.create(wanted("la web", watching("web"), "always"), nullptr);
            person = watchers.create(wanted("la copia", watching("copia"), "always"), nullptr);
            QVERIFY(says(watchers, outside, "web") && says(watchers, person, "copia"));
            cut(watchers.find(outside)->pid);
            QTRY_COMPARE_WITH_TIMEOUT(stateOf(watchers, outside), QStringLiteral("stopped/outside"), 10000);
            // Sin dar tiempo a que Hex se entere de que ha muerto.
            const qint64 pid = watchers.find(person)->pid;
            cut(pid);
            for (int i = 0; i < 100 && alive(pid); ++i)
                QThread::msleep(20);
            QVERIFY(!alive(pid) && watchers.stop(person, QStringLiteral("person")));
            QTRY_COMPARE_WITH_TIMEOUT(stateOf(watchers, person), QStringLiteral("stopped/person"), 10000);
        }
        Watchers watchers;
        QVERIFY(watchers.open(data.path()));
        QCOMPARE(stateOf(watchers, outside), QStringLiteral("active"));
        QCOMPARE(stateOf(watchers, person), QStringLiteral("stopped/person"));
    }

    // El modelo no puede dejar dos veces lo mismo, tampoco repitiendo uno viejo.
    void repetirNoDejaDos() {
        Watchers watchers;
        QVERIFY(watchers.open({}));
        const qint64 old = watchers.create(wanted("la web", watching("web")), nullptr);
        QVERIFY(watchers.stop(old, QStringLiteral("model")));
        QTRY_COMPARE_WITH_TIMEOUT(watchers.activeCount(), 0, 10000);
        QVERIFY(watchers.create(wanted("la web", watching("web")), nullptr));
        QString why;
        QVERIFY(!watchers.resume(old, 0, &why));
        QVERIFY2(why.contains(QLatin1String("same command")), qPrintable(why));
        QCOMPARE(watchers.activeCount(), 1);
    }

    // Lo que abrió en otro grupo (`setsid`) también se para. Si acabó él solo y
    // dejó un programa abierto, no: es a propósito.
    void loQueCambiaDeGrupo() {
#ifdef Q_OS_WIN
        QSKIP("setsid es de Linux");
#else
        qint64 kept = 0;
        {
            Watchers watchers;
            QVERIFY(watchers.open({}));
            const qint64 id = watchers.create(wanted("la web", escaping()), nullptr);
            const qint64 alone = watchers.create(wanted("la copia", escaping(true)), nullptr);
            QTRY_VERIFY_WITH_TIMEOUT(childIn(watchers.output(id)) && childIn(watchers.output(alone)), 20000);
            const qint64 child = childIn(watchers.output(id));
            kept = childIn(watchers.output(alone));
            QTRY_COMPARE_WITH_TIMEOUT(stateOf(watchers, alone), QStringLiteral("done"), 20000);
            QVERIFY(alive(child) && ::getpgid(pid_t(child)) == pid_t(child));
            QVERIFY(watchers.stop(id, QStringLiteral("person")));
            QTRY_COMPARE_WITH_TIMEOUT(stateOf(watchers, id), QStringLiteral("stopped/person"), 10000);
            QVERIFY(!alive(child));
            QVERIFY(alive(kept) && watchers.remove(alone));
        }
        QVERIFY(alive(kept));
        ::kill(pid_t(kept), SIGKILL);
#endif
    }

    // Un watchers.db de antes de las marcas se abre igual.
    void unRegistroDeAntes() {
        QTemporaryDir data;
        {
            Watchers watchers;
            QVERIFY(watchers.open(data.path()));
            QVERIFY(watchers.create(wanted("la web", watching("web"), "always"), nullptr));
        }
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "antes");
            db.setDatabaseName(data.filePath("watchers.db"));
            QVERIFY(db.open());
            QSqlQuery q(db);
            for (const char* column : {"mark", "end_state", "end_reason", "end_forget"})
                QVERIFY(q.exec(QStringLiteral("ALTER TABLE watchers DROP COLUMN %1").arg(QLatin1String(column))));
        }
        QSqlDatabase::removeDatabase("antes");
        Watchers watchers;
        QVERIFY(watchers.open(data.path()));
        QCOMPARE(watchers.activeCount(), 1);
        QVERIFY(!watchers.all().first().mark.isEmpty());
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
            QTRY_VERIFY_WITH_TIMEOUT(!watchers.find(off)->active(), 10000);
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
        QTRY_COMPARE_WITH_TIMEOUT(stateOf(watchers, stolen), QStringLiteral("stopped/lost"), 10000);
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
