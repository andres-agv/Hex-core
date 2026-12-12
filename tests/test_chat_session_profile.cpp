// El perfil de cada modelo en el modo agente (agent_profile.hpp): el bloque `agent`
// del catálogo sube el razonamiento, pone el muestreo y limita las herramientas,
// solo en el agente.
#include "chat_session_fixture.hpp"

#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "hexcore/agent_profile.hpp"
#include "hexcore/model_library.hpp"
#include "hexcore/settings.hpp"

using hexcore::AgentProfile;
using hexcore::CatalogModel;
using hexcore::Settings;

namespace {

AgentProfile profile(const char* json) {
    return AgentProfile::fromJson(QJsonDocument::fromJson(json).object());
}

}

class ChatSessionProfileTest : public QObject {
    Q_OBJECT
private slots:
    void seLeeDelBloqueDelCatalogo() {
        const AgentProfile p = profile("{\"min_thinking\": 2, \"temperature\": 0.6, \"top_k\": 20, \"top_p\": 0.95, \"repetition_penalty\": 1.05, \"tools\": [\"disk_explore\", \"files\", 3]}");
        QCOMPARE(p.minThinking, 2);
        QCOMPARE(p.temperature, 0.6);
        QCOMPARE(p.topK, 20);
        QCOMPARE(p.topP, 0.95);
        QCOMPARE(p.repetitionPenalty, 1.05);
        QVERIFY(p.limitsTools);
        QCOMPARE(p.tools, (QStringList{"disk_explore", "files"}));
        QCOMPARE(p.sampling(), (QJsonObject{{"top_k", 20}, {"top_p", 0.95}, {"repetition_penalty", 1.05}}));

        // Sin bloque, o con todo fuera de rango, como cualquier modelo.
        const AgentProfile none = AgentProfile::fromJson(QJsonValue());
        QCOMPARE(none, AgentProfile());
        const AgentProfile wrong = profile("{\"min_thinking\": 7, \"temperature\": \"0.6\", \"top_k\": 500, \"top_p\": 0, \"repetition_penalty\": 0.5, \"tools\": \"files\"}");
        QCOMPARE(wrong, AgentProfile());
        QVERIFY(wrong.sampling().isEmpty());
        QCOMPARE(wrong.turnTemperature(0.3), 0.3);
        QVERIFY(wrong.allows(QStringLiteral("trash"), {}));
        // Una lista vacía sí limita: ninguna.
        QVERIFY(!profile("{\"tools\": []}").allows(QStringLiteral("files"), {}));
    }

    void subeElRazonamientoYNoLoBaja() {
        const AgentProfile p = profile("{\"min_thinking\": 2}");
        QCOMPARE(p.thinkingLevel(0), 2);
        QCOMPARE(p.thinkingLevel(1), 2);
        QCOMPARE(p.thinkingLevel(3), 3);
    }

    // Lo que cuelga de un tema vale si el tema vale.
    void lasHerramientasPorTema() {
        const AgentProfile p = profile("{\"tools\": [\"trash\"]}");
        QVERIFY(p.allows(QStringLiteral("trash"), {}));
        QVERIFY(p.allows(QStringLiteral("trash_forever"), QStringLiteral("trash")));
        QVERIFY(!p.allows(QStringLiteral("files"), {}));
    }

    // Lo cambiado en el equipo va encima: lo que no dice sigue al catálogo, null
    // vuelve a lo de cualquier modelo y lo que no vale no cambia nada.
    void loLocalVaEncimaDelCatalogo() {
        const AgentProfile catalog = profile("{\"min_thinking\": 2, \"temperature\": 0.6, \"top_k\": 20, \"tools\": [\"files\"]}");
        const AgentProfile p = catalog.overriddenBy(
            QJsonDocument::fromJson("{\"min_thinking\": null, \"top_k\": 40, \"top_p\": 0.9, \"tools\": null, \"temperature\": 9}").object());
        QCOMPARE(p.minThinking, 0);
        QCOMPARE(p.temperature, 0.6);
        QCOMPARE(p.topK, 40);
        QCOMPARE(p.topP, 0.9);
        QVERIFY(!p.limitsTools);
        QVERIFY(p.allows(QStringLiteral("trash"), {}));
        QCOMPARE(catalog.overriddenBy({}), catalog);
        QCOMPARE(p.toVariantMap(), (QVariantMap{{"temperature", 0.6}, {"top_k", 40}, {"top_p", 0.9}}));
    }

    // Se guarda por el nombre del fichero del modelo, y quitar la última clave lo olvida.
    void losAjustesLoGuardanPorModelo() {
        QTemporaryDir dir;
        const QString file = dir.filePath("settings.ini");
        {
            Settings settings;
            settings.open(file);
            QSignalSpy changed(&settings, &Settings::agentOverridesChanged);
            settings.setAgentOverride(QStringLiteral("C:/modelos/mini.hnf"), QStringLiteral("top_k"), 30);
            settings.setAgentOverride(QStringLiteral("C:/otra/mini.hnf"), QStringLiteral("min_thinking"),
                                      QVariant::fromValue(nullptr));
            settings.setAgentOverride(QStringLiteral("C:/otra/mini.hnf"), QStringLiteral("top_k"), 30);
            QCOMPARE(changed.count(), 2);
            settings.setAgentOverride(QStringLiteral("D:/x/otro.hnf"), QStringLiteral("top_p"), 0.5);
            settings.forgetAgentOverride(QStringLiteral("D:/x/otro.hnf"));
        }
        Settings settings;
        settings.open(file);
        const QJsonObject mini = settings.agentOverride(QStringLiteral("E:/mini.hnf"));
        QCOMPARE(mini.value("top_k").toInt(), 30);
        QVERIFY(mini.value("min_thinking").isNull());
        QVERIFY(settings.agentOverride(QStringLiteral("D:/x/otro.hnf")).isEmpty());
        settings.setAgentOverride(QStringLiteral("mini.hnf"), QStringLiteral("top_k"), QVariant());
        settings.setAgentOverride(QStringLiteral("mini.hnf"), QStringLiteral("min_thinking"), QVariant());
        QVERIFY(settings.agentOverride(QStringLiteral("mini.hnf")).isEmpty());
    }

    // La sesión avisa al cambiar y enseña los dos: el que vale y el del catálogo.
    void laSesionTieneLosDos() {
        ChatSession chat;
        QSignalSpy changed(&chat, &ChatSession::agentProfileChanged);
        const AgentProfile catalog = profile("{\"min_thinking\": 2}");
        chat.setAgentProfile(catalog, QJsonDocument::fromJson("{\"min_thinking\": 3}").object());
        chat.setAgentProfile(catalog, QJsonDocument::fromJson("{\"min_thinking\": 3}").object());
        QCOMPARE(changed.count(), 1);
        QCOMPARE(chat.agentProfile().minThinking, 3);
        QCOMPARE(chat.agentModelProfileMap().value("min_thinking").toInt(), 2);
    }

    // El catálogo lo trae con cada modelo de texto; uno de imagen no tiene agente.
    void elCatalogoLoTraeConElModelo() {
        const QByteArray json = "{\"format\": \"hex-catalog\", \"version\": 1, \"models\": [{\"id\": \"mini\", \"name\": \"Mini\", \"agent\": {\"min_thinking\": 1, \"top_k\": 20}, \"file\": \"mini.hnf\", \"size\": 10, \"sha256\": \"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\", \"url\": \"https://x.org/mini.hnf\"}, {\"id\": \"otro\", \"name\": \"Otro\", \"file\": \"otro.hnf\", \"size\": 10, \"sha256\": \"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\", \"url\": \"https://x.org/otro.hnf\"}], \"image_models\": [{\"id\": \"pinta\", \"name\": \"Pinta\", \"agent\": {\"min_thinking\": 3}, \"file\": \"pinta.hnf\", \"size\": 10, \"sha256\": \"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\", \"url\": \"https://x.org/pinta.hnf\"}]}";
        QString error;
        const QList<CatalogModel> models = hexcore::parseCatalog(json, QUrl("https://x.org/catalog.json"), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(models.size(), 3);
        QCOMPARE(models[0].agent.minThinking, 1);
        QCOMPARE(models[0].agent.topK, 20);
        QCOMPARE(models[1].agent, AgentProfile());
        QCOMPARE(models[2].agent, AgentProfile());
    }

    // En el agente el turno lleva el razonamiento mínimo y el muestreo del modelo;
    // en el chat, lo de la persona.
    void enElAgenteYNoEnElChat() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--think", "--ctx", "30000"}));
        chat.setTemperature(0.3);
        chat.setThinkingLevel(1);
        chat.setAgentProfile(profile("{\"min_thinking\": 2, \"temperature\": 0.6, \"top_k\": 20, \"top_p\": 0.95}"));
        chat.setMode(QStringLiteral("agent"));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1, MessageModel::ThinkingRole), QStringLiteral("cavilo{tope=2048 abierto=si}"));
        QVERIFY2(textAt(chat, 1).startsWith(QStringLiteral("pre{muestreo t=0.6 k=20 p=0.95 r=0}: ")),
                 qPrintable(textAt(chat, 1).left(80)));

        chat.setMode(QStringLiteral("chat"));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1, MessageModel::ThinkingRole), QStringLiteral("cavilo{tope=512 abierto=si}"));
        QVERIFY2(textAt(chat, 1).startsWith(QStringLiteral("pre: ")), qPrintable(textAt(chat, 1).left(80)));
    }

    // Un modelo que no razona no razona aunque el perfil lo pida.
    void sinRazonamientoNoHayMinimo() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "30000"}));
        chat.setAgentProfile(profile("{\"min_thinking\": 3}"));
        chat.setMode(QStringLiteral("agent"));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(chat, 1, MessageModel::ThinkingRole).isEmpty());
    }

    // Lo que la persona elige y el perfil no admite no se le ofrece al modelo; lo
    // elegido no cambia, por si se carga otro modelo.
    void soloLasHerramientasQueAdmite() {
        ChatSession chat;
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({"disk_explore", "files"});
        chat.setAgentProfile(profile("{\"tools\": [\"files\"]}"));
        QVERIFY(startReady(chat, withTools(QStringLiteral("[]"))));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const QString said = textAt(chat, 1);
        QVERIFY2(said.contains(QStringLiteral("read_text_file;")), qPrintable(said.left(200)));
        QVERIFY2(!said.contains(QStringLiteral("disk_overview;")), qPrintable(said.left(200)));
        QCOMPARE(chat.agentTools(), (QStringList{"disk_explore", "files"}));
    }
};

QTEST_MAIN(ChatSessionProfileTest)
#include "test_chat_session_profile.moc"
