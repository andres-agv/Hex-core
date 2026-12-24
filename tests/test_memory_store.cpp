#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/memory/memory_store.hpp"

using namespace hexcore::memory;

namespace {

Proposal proposal(const QString& subject, const QString& attribute, const QString& value, const QString& sentence,
                  const QString& quote, bool explicitRequest = false, bool correction = false) {
    Proposal p;
    p.subject = subject;
    p.attribute = attribute;
    p.value = value;
    p.sentence = sentence;
    p.quote = quote;
    p.explicitRequest = explicitRequest;
    p.correction = correction;
    return p;
}

int confirmedFor(const MemoryStore& store, const QString& subject, const QString& attribute) {
    int n = 0;
    for (const Fact& f : store.facts(FactState::Confirmed))
        n += f.subject == subject && f.attribute == attribute;
    return n;
}

}

class MemoryStoreTest : public QObject {
    Q_OBJECT
private slots:
    void cerradoNoGuardaNada() {
        MemoryStore store;
        QVERIFY(!store.isOpen());
        Verdict v = Verdict::Accepted;
        QCOMPARE(store.propose(proposal("yo", "ciudad", "Sevilla", "Vive en Sevilla", "vivo en Sevilla"),
                               "vivo en Sevilla", 1, 1, &v),
                 qint64(0));
        QVERIFY(store.facts().isEmpty());
        QCOMPARE(store.enqueue("extract", 1, 1), qint64(0));
    }

    void loDeducidoEntraComoCandidato() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        Verdict v = Verdict::Invalid;
        const qint64 id = store.propose(proposal("Perro", "Nombre", "Byte", "Su perro se llama Byte", "mi perro se llama Byte"),
                                        QStringLiteral("Oye, mi perro se llama Byte. ¿Qué le compro?"), 3, 9, &v);
        QCOMPARE(v, Verdict::Accepted);
        QVERIFY(id > 0);
        const Fact f = store.fact(id);
        QCOMPARE(f.state, FactState::Candidate);
        QCOMPARE(f.origin, FactOrigin::Extracted);
        QCOMPARE(f.subject, QStringLiteral("perro"));
        QCOMPARE(f.attribute, QStringLiteral("nombre"));
        QCOMPARE(f.quote, QStringLiteral("mi perro se llama Byte"));
        QCOMPARE(f.conversationId, qint64(3));
        QCOMPARE(f.messageId, qint64(9));
        QVERIFY(f.createdAt.isValid());
        QVERIFY(!f.confirmedAt.isValid());
    }

    void loQueNoSeSostieneNoSeGuarda() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        Verdict v = Verdict::Accepted;
        QCOMPARE(store.propose(proposal("ana", "ciudad", "Bilbao", "Ana vive en Bilbao", "Luis vive en Bilbao"),
                               "Luis vive en Bilbao", 1, 1, &v),
                 qint64(0));
        QCOMPARE(v, Verdict::ForeignSubject);
        QVERIFY(store.facts().isEmpty());
    }

    void loPedidoEntraConfirmado() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 id = store.propose(proposal("gato", "nombre", "Rufo", "Su gato se llama Rufo",
                                                 "mi gato se llama Rufo", true),
                                        QStringLiteral("recuerda que mi gato se llama Rufo"), 1, 1);
        QVERIFY(id > 0);
        QCOMPARE(store.fact(id).state, FactState::Confirmed);
        QCOMPARE(store.fact(id).origin, FactOrigin::Explicit);
        QVERIFY(store.fact(id).confirmedAt.isValid());
    }

    void pedirLoYaPropuestoLoConfirma() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 candidate = store.propose(
            proposal("perro", "nombre", "Byte", "Su perro se llama Byte", "mi perro se llama Byte"),
            QStringLiteral("mi perro se llama Byte"), 1, 1);
        Verdict v = Verdict::Invalid;
        const qint64 again = store.propose(
            proposal("perro", "nombre", "Byte", "Su perro se llama Byte", "mi perro se llama Byte", true),
            QStringLiteral("recuerda que mi perro se llama Byte"), 1, 2, &v);
        QCOMPARE(v, Verdict::Accepted);
        QCOMPARE(again, candidate);
        QCOMPARE(store.fact(candidate).state, FactState::Confirmed);
        QCOMPARE(store.facts().size(), 1);
    }

    // Dos hermanas: el segundo nombre no pisa al primero. Y cada una con su
    // ciudad: corregir la de una deja la de la otra.
    void dosHermanasConviven() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 ana = store.propose(proposal("hermana", "nombre", "Ana", "mi hermana se llama Ana",
                                                  "mi hermana se llama Ana", true),
                                         QStringLiteral("recuerda que mi hermana se llama Ana"), 1, 1);
        const qint64 lucia = store.propose(proposal("hermana", "nombre", "Lucía", "mi otra hermana se llama Lucía",
                                                    "mi otra hermana se llama Lucía", true),
                                           QStringLiteral("recuerda que mi otra hermana se llama Lucía"), 1, 3);
        QVERIFY(ana > 0 && lucia > 0);
        QCOMPARE(store.fact(ana).state, FactState::Confirmed);
        QCOMPARE(store.fact(lucia).state, FactState::Confirmed);
        QCOMPARE(store.fact(lucia).replaces, qint64(0));
        QCOMPARE(confirmedFor(store, "hermana", "nombre"), 2);
        // Repetir una sigue siendo un duplicado.
        Verdict v = Verdict::Accepted;
        QCOMPARE(store.propose(proposal("hermana", "nombre", "ana", "mi hermana se llama Ana", "mi hermana se llama Ana", true),
                               QStringLiteral("recuerda que mi hermana se llama Ana"), 2, 1, &v),
                 qint64(0));
        QCOMPARE(v, Verdict::Duplicate);

        const qint64 oviedo = store.propose(proposal("hermana", "ciudad", "Oviedo", "mi hermana Ana vive en Oviedo",
                                                     "mi hermana Ana vive en Oviedo", true),
                                            QStringLiteral("recuerda que mi hermana Ana vive en Oviedo"), 2, 3);
        const qint64 gijon = store.propose(proposal("hermana", "ciudad", "Gijón", "mi hermana Lucía vive en Gijón",
                                                    "mi hermana Lucía vive en Gijón", true),
                                           QStringLiteral("recuerda que mi hermana Lucía vive en Gijón"), 2, 5);
        QVERIFY(oviedo > 0 && gijon > 0);
        const qint64 vigo = store.propose(
            proposal("hermana", "ciudad", "Vigo", "mi hermana Ana ya no vive en Oviedo, ahora vive en Vigo",
                     "ahora vive en Vigo", true, true),
            QStringLiteral("Recuerda: mi hermana Ana ya no vive en Oviedo, ahora vive en Vigo"), 3, 1);
        QVERIFY(vigo > 0);
        QCOMPARE(store.fact(oviedo).state, FactState::Superseded);
        QCOMPARE(store.fact(gijon).state, FactState::Confirmed);
        QCOMPARE(store.fact(vigo).replaces, oviedo);
        QCOMPARE(confirmedFor(store, "hermana", "ciudad"), 2);
    }

    // Editar un recuerdo sustituye a ese, no a otro de su misma clave.
    void editarSustituyeAlEditado() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 ana = store.addManual("hermana", "nombre", "Ana", "Su hermana se llama Ana");
        const qint64 lucia = store.addManual("hermana", "nombre", "Lucía", "Su otra hermana se llama Lucía");
        QVERIFY(ana > 0 && lucia > 0);
        QCOMPARE(store.fact(ana).state, FactState::Confirmed);   // escribir otro no sustituye
        const qint64 anabel = store.edit(ana, "Anabel", "Su hermana se llama Anabel");
        QVERIFY(anabel > 0);
        QCOMPARE(store.fact(ana).state, FactState::Superseded);
        QCOMPARE(store.fact(lucia).state, FactState::Confirmed);
        QCOMPARE(store.fact(anabel).replaces, ana);
        QCOMPARE(confirmedFor(store, "hermana", "nombre"), 2);
    }

    void corregirSustituyeAlVigente() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 old = store.propose(proposal("yo", "trabajo", "fontanero", "Trabaja de fontanero", "soy fontanero", true),
                                         QStringLiteral("recuerda que soy fontanero"), 1, 1);
        QVERIFY(old > 0);
        const qint64 now = store.propose(
            proposal("yo", "trabajo", "electricista", "Trabaja de electricista", "ahora soy electricista", true, true),
            QStringLiteral("Recuerda: ya no soy fontanero, ahora soy electricista"), 2, 5);
        QVERIFY(now > 0);
        QCOMPARE(store.fact(old).state, FactState::Superseded);
        QVERIFY(store.fact(old).supersededAt.isValid());
        QCOMPARE(store.fact(now).state, FactState::Confirmed);
        QCOMPARE(store.fact(now).replaces, old);
        QCOMPARE(confirmedFor(store, "yo", "trabajo"), 1);
    }

    void confirmarUnCandidatoSustituyeAlVigente() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 old = store.addManual("yo", "ciudad", "Sevilla", "Vive en Sevilla");
        const qint64 candidate = store.propose(
            proposal("yo", "ciudad", "Girona", "Vive en Girona", "ahora vivo en Girona", false, true),
            QStringLiteral("ahora vivo en Girona"), 1, 1);
        QVERIFY(candidate > 0);
        // Mientras es candidato, el vigente sigue siendo el viejo.
        QCOMPARE(store.fact(old).state, FactState::Confirmed);
        QVERIFY(store.confirm(candidate));
        QCOMPARE(store.fact(old).state, FactState::Superseded);
        QCOMPARE(store.fact(candidate).state, FactState::Confirmed);
        QCOMPARE(store.fact(candidate).replaces, old);
        QCOMPARE(confirmedFor(store, "yo", "ciudad"), 1);
        // Confirmar dos veces no hace nada.
        QVERIFY(!store.confirm(candidate));
    }

    void rechazarYCaducar() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        const QDateTime monthAgo = QDateTime::currentDateTimeUtc().addDays(-31);
        const qint64 a = store.propose(proposal("perro", "nombre", "Byte", "Su perro se llama Byte", "mi perro se llama Byte"),
                                       QStringLiteral("mi perro se llama Byte"), 1, 1, nullptr, monthAgo);
        const qint64 b = store.propose(proposal("gato", "nombre", "Rufo", "Su gato se llama Rufo", "mi gato se llama Rufo"),
                                       QStringLiteral("mi gato se llama Rufo"), 1, 2);
        QVERIFY(a > 0 && b > 0);
        QCOMPARE(store.candidatesSince(QDateTime::currentDateTimeUtc().addDays(-1)), 1);
        QCOMPARE(store.expireCandidates(QDateTime::currentDateTimeUtc().addDays(-30)), 1);
        QCOMPARE(store.fact(a).state, FactState::Rejected);
        QVERIFY(store.reject(b));
        QCOMPARE(store.fact(b).state, FactState::Rejected);
        QVERIFY(!store.reject(b));
    }

    void editarYOlvidar() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 first = store.addManual("Perro", "nombre", "Byte", "Su perro se llama Byte");
        QVERIFY(first > 0);
        QCOMPARE(store.fact(first).origin, FactOrigin::Manual);
        QCOMPARE(store.fact(first).quote, QStringLiteral("Su perro se llama Byte"));
        const qint64 second = store.edit(first, "Byte II", "Su perro se llama Byte II");
        QVERIFY(second > 0);
        QCOMPARE(store.fact(first).state, FactState::Superseded);
        QCOMPARE(store.fact(second).replaces, first);
        // Olvidar se lleva también el historial.
        QVERIFY(store.forget(second));
        QVERIFY(store.facts().isEmpty());
        QVERIFY(!store.forget(second));
    }

    void olvidarTodo() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        store.addManual("yo", "ciudad", "Sevilla", "Vive en Sevilla");
        store.enqueue("extract", 1, 1);
        QVERIFY(store.forgetAll());
        QVERIFY(store.facts().isEmpty());
        QCOMPARE(store.nextJob().id, qint64(0));
    }

    void borrarLaConversacionDejaLosHechos() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 id = store.propose(proposal("yo", "ciudad", "Sevilla", "Vive en Sevilla", "vivo en Sevilla", true),
                                        QStringLiteral("recuerda que vivo en Sevilla"), 4, 40);
        store.enqueue("extract", 4, 41);
        store.conversationRemoved(4);
        const Fact f = store.fact(id);
        QCOMPARE(f.state, FactState::Confirmed);
        QCOMPARE(f.conversationId, qint64(0));
        QCOMPARE(f.messageId, qint64(0));
        QCOMPARE(f.quote, QStringLiteral("vivo en Sevilla"));
        QCOMPARE(store.nextJob().id, qint64(0));
    }

    void usosParaOrdenar() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 id = store.addManual("yo", "ciudad", "Sevilla", "Vive en Sevilla");
        store.markUsed({id});
        store.markUsed({id});
        QCOMPARE(store.fact(id).uses, 2);
        QVERIFY(store.fact(id).lastUsedAt.isValid());
    }

    void colaIdempotenteYCeder() {
        MemoryStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 a = store.enqueue("extract", 1, 10);
        QVERIFY(a > 0);
        QCOMPARE(store.enqueue("extract", 1, 10), a);  // el mismo mensaje, el mismo trabajo
        const qint64 b = store.enqueue("extract", 1, 11);
        QCOMPARE(store.nextJob().id, a);
        store.startJob(a);
        QCOMPARE(store.job(a).state, Job::State::Running);
        QCOMPARE(store.nextJob().id, b);
        // Ceder no gasta intento.
        store.yieldJob(a);
        QCOMPARE(store.job(a).state, Job::State::Pending);
        QCOMPARE(store.job(a).attempts, 0);
        // Tres fallos y se queda fuera.
        for (int i = 0; i < 3; ++i) {
            store.startJob(a);
            store.failJob(a, QStringLiteral("json malo"));
        }
        QCOMPARE(store.job(a).state, Job::State::Failed);
        QCOMPARE(store.job(a).attempts, 3);
        QCOMPARE(store.job(a).error, QStringLiteral("json malo"));
        store.startJob(b);
        store.finishJob(b);
        QCOMPARE(store.job(b).state, Job::State::Done);
        QCOMPARE(store.nextJob().id, qint64(0));
    }

    void loQueCorriaVuelveALaColaAlAbrir() {
        QTemporaryDir dir;
        const QString path = dir.filePath("memory.db");
        qint64 id = 0;
        {
            MemoryStore store;
            QVERIFY(store.open(path));
            id = store.enqueue("extract", 1, 1);
            store.startJob(id);
        }
        MemoryStore store;
        QVERIFY(store.open(path));
        QCOMPARE(store.job(id).state, Job::State::Pending);
    }

    // Un fichero de antes de los apartados: se le añaden las columnas, sin subirle la
    // versión (un Hex anterior lo sigue abriendo) ni perder nada.
    void ficheroSinApartadosSeAbre() {
        QTemporaryDir dir;
        const QString path = dir.filePath("memory.db");
        qint64 id = 0;
        {
            MemoryStore store;
            QVERIFY(store.open(path));
            id = store.addManual("nota", "n1", "Soy zurdo", "Soy zurdo");
        }
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "antiguo");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            for (const char* column : {"pinned", "section", "important"})
                QVERIFY(QSqlQuery(db).exec(QStringLiteral("ALTER TABLE facts DROP COLUMN %1").arg(column)));
            db.close();
        }
        QSqlDatabase::removeDatabase("antiguo");
        {
            MemoryStore store;
            QVERIFY(store.open(path));
            QVERIFY(!store.fact(id).important);
            QCOMPARE(store.fact(id).section, Section::About);  // a su apartado
            QVERIFY(store.setPriority(id, true));
            QVERIFY(!store.setPriority(id + 1, true));
        }
        MemoryStore store;
        QVERIFY(store.open(path));
        QVERIFY(store.fact(id).priority);
        QCOMPARE(store.fact(id).sentence, QStringLiteral("Soy zurdo"));
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "version");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec("PRAGMA user_version") && query.next());
            QCOMPARE(query.value(0).toInt(), 1);
        }
        QSqlDatabase::removeDatabase("version");
    }

    // Lo que se fijó con un Hex anterior es prioritario, y al quitarle la
    // prioridad no vuelve a serlo la próxima vez que se abre.
    void loFijadoPasaAPrioritario() {
        QTemporaryDir dir;
        const QString path = dir.filePath("memory.db");
        qint64 id = 0, other = 0;
        {
            MemoryStore store;
            QVERIFY(store.open(path));
            id = store.addManual("nota", "n1", "Mi motor se llama FARO", "Mi motor se llama FARO");
            other = store.addNote("Mi hija juega al ajedrez", Section::About, true, FactOrigin::Extracted, 0, 1, 1);
        }
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "fijado");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QVERIFY(QSqlQuery(db).exec(QStringLiteral("UPDATE facts SET pinned = 1 WHERE id = %1").arg(id)));
            db.close();
        }
        QSqlDatabase::removeDatabase("fijado");
        {
            MemoryStore store;
            QVERIFY(store.open(path));
            QVERIFY(store.fact(id).priority);
            QVERIFY(!store.fact(other).priority);  // importante para el modelo, no para ella
            QVERIFY(store.fact(other).important);
            QVERIFY(store.setPriority(id, false));
        }
        MemoryStore store;
        QVERIFY(store.open(path));
        QVERIFY(!store.fact(id).priority);
    }

    void ficheroDeOtraVersionNoSeAbre() {
        QTemporaryDir dir;
        const QString path = dir.filePath("memory.db");
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "futuro");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery(db).exec("PRAGMA user_version = 99");
            db.close();
        }
        QSqlDatabase::removeDatabase("futuro");
        MemoryStore store;
        QString why;
        QVERIFY(!store.open(path, &why));
        QVERIFY(why.contains(QStringLiteral("más nueva")));
    }
};

QTEST_GUILESS_MAIN(MemoryStoreTest)
#include "test_memory_store.moc"
