// El cifrado de la conexión con un motor prestado (`EngineCipher`), sin red:
// lo que uno manda se le da al otro tal cual, entero o a trozos.

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/remote/engine_cipher.hpp"

using hexcore::EngineCipher;

namespace {

// Los dos lados de una conexión y lo que ha viajado por ella en cada sentido.
struct Wire {
    EngineCipher client;
    EngineCipher server;
    QByteArray toServer;        // todo lo que quien pide ha puesto en la red
    QByteArray toClient;
    QByteArray atServer;        // lo que quien presta ha descifrado
    QByteArray atClient;
    bool clientGood = true;
    bool serverGood = true;

    Wire(const EngineCipher::Identity& identity, const QByteArray& expected)
        : client(EngineCipher::client(expected)), server(EngineCipher::server(identity)) {}

    void serverGets(const QByteArray& data) {
        QByteArray reply;
        serverGood = server.feed(data, &atServer, &reply) && serverGood;
        toClient += reply;
        if (!reply.isEmpty())
            clientGets(reply);
    }
    void clientGets(const QByteArray& data) {
        QByteArray reply;
        clientGood = client.feed(data, &atClient, &reply) && clientGood;
        toServer += reply;
        if (!reply.isEmpty())
            serverGets(reply);
    }
    // El saludo y, detrás, lo que quien pide tenía que decir.
    void open(const QByteArray& hello) {
        const QByteArray greeting = client.greeting();
        toServer += greeting;
        QVERIFY(client.seal(hello).isEmpty());   // aún sin claves: se guarda
        serverGets(greeting);
    }
    void clientSays(const QByteArray& text) {
        const QByteArray sealed = client.seal(text);
        toServer += sealed;
        serverGets(sealed);
    }
    void serverSays(const QByteArray& text) {
        const QByteArray sealed = server.seal(text);
        toClient += sealed;
        clientGets(sealed);
    }
};

}

class EngineCipherTest : public QObject {
    Q_OBJECT
private slots:
    void seHablanYNadaViajaEnClaro() {
        const EngineCipher::Identity identity = EngineCipher::newIdentity();
        QVERIFY(identity.valid());
        Wire wire(identity, identity.publicKey);
        const QByteArray hello = R"({"hex_engine":1,"op":"pair","password":"secreta-123"})" "\n";
        wire.open(hello);
        QVERIFY(wire.clientGood && wire.serverGood);
        QVERIFY(wire.client.ready() && wire.server.ready());
        QCOMPARE(wire.atServer, hello);
        QCOMPARE(wire.client.serverKey(), identity.publicKey);

        wire.serverSays("{\"key\":\"la clave del equipo\"}\n");
        QCOMPARE(wire.atClient, QByteArray("{\"key\":\"la clave del equipo\"}\n"));
        // Algo grande (una imagen): va en varias tramas y llega igual.
        QByteArray big(300 * 1024, Qt::Uninitialized);
        for (qsizetype i = 0; i < big.size(); ++i)
            big[i] = char(i * 31 + i / 251);
        wire.atServer.clear();
        wire.clientSays(big);
        QCOMPARE(wire.atServer, big);
        QVERIFY(wire.clientGood && wire.serverGood);

        for (const QByteArray& seen : {wire.toServer, wire.toClient}) {
            QVERIFY(!seen.contains("secreta-123"));
            QVERIFY(!seen.contains("hex_engine"));
            QVERIFY(!seen.contains("la clave del equipo"));
        }
    }

    // La red entrega los bytes como quiere: de uno en uno también vale.
    void aTrozos() {
        const EngineCipher::Identity identity = EngineCipher::newIdentity();
        EngineCipher client = EngineCipher::client(identity.publicKey);
        EngineCipher server = EngineCipher::server(identity);
        QByteArray toServer = client.greeting();
        client.seal("hola\n");
        QByteArray toClient;
        QByteArray atServer;
        QByteArray atClient;
        for (int round = 0; round < 4; ++round) {
            for (const char byte : std::exchange(toServer, {}))
                QVERIFY(server.feed(QByteArray(1, byte), &atServer, &toClient));
            if (round == 1)
                toClient += server.seal("que tal\n");
            for (const char byte : std::exchange(toClient, {}))
                QVERIFY(client.feed(QByteArray(1, byte), &atClient, &toServer));
        }
        QCOMPARE(atServer, QByteArray("hola\n"));
        QCOMPARE(atClient, QByteArray("que tal\n"));
    }

    // Contesta otro equipo, con su propia clave: quien pide lo nota antes de
    // decir nada.
    void otroEquipoNoVale() {
        const EngineCipher::Identity paired = EngineCipher::newIdentity();
        const EngineCipher::Identity other = EngineCipher::newIdentity();
        Wire wire(other, paired.publicKey);
        wire.open("{\"password\":\"secreta-123\"}\n");
        QVERIFY(!wire.clientGood);
        QVERIFY(wire.client.failed());
        QVERIFY(wire.client.mismatch());
        QVERIFY(wire.atServer.isEmpty());
        // Solo ha salido el saludo: nada de lo que tenía que decir.
        QCOMPARE(wire.toServer.size(), 36);
        QVERIFY(wire.client.seal("algo").isEmpty());
    }

    // Contesta otro que enseña la clave pública del emparejado pero no tiene
    // la secreta: no puede leer lo que le llega ni hacerse entender.
    void conLaClavePublicaAjenaNoSeEntiendeNada() {
        const EngineCipher::Identity paired = EngineCipher::newIdentity();
        EngineCipher::Identity impostor = EngineCipher::newIdentity();
        impostor.publicKey = paired.publicKey;
        Wire wire(impostor, paired.publicKey);
        wire.open("{\"password\":\"secreta-123\"}\n");
        QVERIFY(!wire.serverGood);
        QVERIFY(wire.atServer.isEmpty());
        QVERIFY(!wire.toServer.contains("secreta-123"));
        // Y lo que él diga no se da por bueno.
        QByteArray plain;
        QByteArray reply;
        EngineCipher fresh = EngineCipher::client(paired.publicKey);
        EngineCipher liar = EngineCipher::server(impostor);
        QByteArray answer;
        QVERIFY(liar.feed(fresh.greeting(), &plain, &answer));
        answer += liar.seal("{\"type\":\"tool_call\"}\n");
        QVERIFY(!fresh.feed(answer, &plain, &reply));
        QVERIFY(plain.isEmpty());
    }

    // Un byte cambiado por el camino, o una trama repetida, corta la conexión.
    void loTocadoPorElCaminoNoPasa() {
        const EngineCipher::Identity identity = EngineCipher::newIdentity();
        for (const bool repeat : {false, true}) {
            Wire wire(identity, identity.publicKey);
            wire.open("hola\n");
            QVERIFY(wire.server.ready());
            QByteArray sealed = wire.server.seal("{\"type\":\"token\",\"text\":\"si\"}\n");
            QByteArray plain;
            QByteArray reply;
            if (repeat) {
                QVERIFY(wire.client.feed(sealed, &plain, &reply));
                QVERIFY(!plain.isEmpty());
                plain.clear();
            } else {
                sealed[sealed.size() - 3] = char(sealed.at(sealed.size() - 3) ^ 1);
            }
            QVERIFY(!wire.client.feed(sealed, &plain, &reply));
            QVERIFY(plain.isEmpty());
            QVERIFY(wire.client.failed());
            QVERIFY(!wire.client.mismatch());
        }
    }

    // Quien habla el protocolo de antes (una línea JSON en claro) no entra.
    void sinSaludoNoEntra() {
        EngineCipher server = EngineCipher::server(EngineCipher::newIdentity());
        QByteArray plain;
        QByteArray reply;
        QVERIFY(!server.feed(R"({"hex_engine":1,"op":"models"})" "\n", &plain, &reply));
        QVERIFY(plain.isEmpty());
        QVERIFY(reply.isEmpty());
        // Ni una longitud de trama disparatada.
        const EngineCipher::Identity identity = EngineCipher::newIdentity();
        Wire wire(identity, identity.publicKey);
        wire.open("hola\n");
        QVERIFY(!wire.server.feed(QByteArray::fromHex("7fffffff00"), &plain, &reply));
        // Y sin papel no pasa nada.
        EngineCipher none;
        QVERIFY(!none.feed("x", &plain, &reply));
        QVERIFY(none.seal("x").isEmpty());
    }

    // La clave del equipo se guarda y es la misma la próxima vez.
    void laClaveDelEquipoSeGuarda() {
        QTemporaryDir folder;
        const QString file = folder.filePath(QStringLiteral("engine-identity.key"));
        const EngineCipher::Identity first = EngineCipher::identity(file);
        QVERIFY(first.valid());
        QVERIFY(QFile::exists(file));
        const EngineCipher::Identity again = EngineCipher::identity(file);
        QCOMPARE(again.publicKey, first.publicKey);
        QCOMPARE(again.secretKey, first.secretKey);
        // Un fichero estropeado: clave nueva, y queda guardada.
        QFile broken(file);
        QVERIFY(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
        broken.write("esto no es una clave");
        broken.close();
        const EngineCipher::Identity made = EngineCipher::identity(file);
        QVERIFY(made.valid());
        QVERIFY(made.publicKey != first.publicKey);
        QCOMPARE(EngineCipher::identity(file).publicKey, made.publicKey);
        // Dos equipos no sacan la misma.
        QVERIFY(EngineCipher::newIdentity().publicKey != EngineCipher::newIdentity().publicKey);
    }
};

QTEST_GUILESS_MAIN(EngineCipherTest)
#include "test_engine_cipher.moc"
