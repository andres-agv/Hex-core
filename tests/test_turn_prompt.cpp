#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

#include "fake_messages.hpp"
#include "hexcore/chat_template.hpp"
#include "hexcore/turn_prompt.hpp"

using hexcore::buildTurnPrompt;
using hexcore::ChatTemplate;
using hexcore::ModelInfo;
using hexcore::ToolFormat;
using hexcore::TurnPrompt;
using hexcore::TurnPromptParts;
using hexcore::turnGeneration;

namespace {

QJsonObject message(const QString& role, const QString& content) {
    return {{"role", role}, {"content", content}};
}

// ChatML que, si se le deja pensar, acaba con el razonamiento abierto.
const char* kChatML =
    "{% for message in messages %}\n"
    "    {%- if message['role'] == 'system' and not loop.first %}\n"
    "        {{- raise_exception('el mensaje de sistema solo puede ir el primero') }}\n"
    "    {%- endif %}\n"
    "    {{- '<|im_start|>' + message['role'] + '\\n' + message['content'] + '<|im_end|>\\n' }}\n"
    "{%- endfor %}\n"
    "{{- '<|im_start|>assistant\\n' }}\n"
    "{%- if enable_thinking %}\n"
    "    {{- '<think>\\n' }}\n"
    "{%- endif %}";

ModelInfo thinkingModel() {
    ModelInfo model;
    model.maxSeqLen = 3000;
    model.thinkOpen = QStringLiteral("<think>");
    model.thinkClose = QStringLiteral("</think>");
    return model;
}

QJsonArray oneTool() {
    return {QJsonObject{{"type", "function"}, {"function", QJsonObject{{"name", "web_search"}}}}};
}

}

class TurnPromptTest : public QObject {
    Q_OBJECT
private:
    ChatTemplate m_template;

private slots:
    void initTestCase() { QVERIFY(m_template.load(QString::fromUtf8(kChatML))); }

    void elTopeDeRazonamientoNoPasaDeUnTercioDelContexto() {
        QCOMPARE(turnGeneration(0, 3000, 1024, -1)["max_thinking_tokens"].toInt(), 0);
        QCOMPARE(turnGeneration(1, 3000, 1024, -1)["max_thinking_tokens"].toInt(), 512);
        QCOMPARE(turnGeneration(2, 3000, 1024, -1)["max_thinking_tokens"].toInt(), 1000);
        QCOMPARE(turnGeneration(3, 100000, 1024, -1)["max_thinking_tokens"].toInt(), 6144);
        QCOMPARE(turnGeneration(0, 3000, 256, -1)["max_visible_tokens"].toInt(), 256);
    }

    void laTemperaturaSoloVaSiSePone() {
        QVERIFY(!turnGeneration(0, 3000, 1024, -1).contains("temperature"));
        QCOMPARE(turnGeneration(0, 3000, 1024, 0.0)["temperature"].toDouble(), 0.0);
        QCOMPARE(turnGeneration(0, 3000, 1024, 0.7)["temperature"].toDouble(), 0.7);
    }

    // Sistema, conversación, mensaje con la nota de la app y vueltas de
    // herramientas, en ese orden.
    void juntaLasPartesEnOrden() {
        TurnPromptParts parts;
        parts.system = "Eres breve.";
        parts.history = {message("user", "hola"), message("assistant", "Hola.")};
        parts.user = message("user", "busca algo");
        parts.appNote = "(nota)";
        parts.toolMessages = {message("tool", "resultado")};
        TurnPrompt prompt;
        QString error;
        QVERIFY2(buildTurnPrompt(m_template, thinkingModel(), parts, &prompt, &error), qPrintable(error));
        QCOMPARE(prompt.text, QStringLiteral(
            "<|im_start|>system\nEres breve.<|im_end|>\n"
            "<|im_start|>user\nhola<|im_end|>\n"
            "<|im_start|>assistant\nHola.<|im_end|>\n"
            "<|im_start|>user\nbusca algo\n\n(nota)<|im_end|>\n"
            "<|im_start|>tool\nresultado<|im_end|>\n"
            "<|im_start|>assistant\n"));
        QVERIFY(!prompt.startsOpen);
        QCOMPARE(prompt.generation["preformatted"].toBool(), true);
        QCOMPARE(prompt.generation["reuse_prefix"].toBool(), true);
        QVERIFY(prompt.generation.contains("close_turn"));
        QCOMPARE(prompt.generation["close_turn"].toBool(), false);
        QCOMPARE(prompt.generation["max_thinking_tokens"].toInt(), 0);
        QVERIFY(!prompt.generation.contains("thinking_open"));
        QVERIFY(!prompt.generation.contains("stop_tokens"));
    }

    void deLasMismasPartesSaleElMismoPrompt() {
        TurnPromptParts parts;
        parts.user = message("user", "hola");
        parts.thinkingLevel = 2;
        TurnPrompt a, b;
        QVERIFY(buildTurnPrompt(m_template, thinkingModel(), parts, &a));
        QVERIFY(buildTurnPrompt(m_template, thinkingModel(), parts, &b));
        QCOMPARE(a.text, b.text);
        QCOMPARE(a.generation, b.generation);
    }

    void siLaPlantillaAbreElRazonamientoSeDice() {
        TurnPromptParts parts;
        parts.user = message("user", "hola");
        parts.thinkingLevel = 2;
        TurnPrompt prompt;
        QVERIFY(buildTurnPrompt(m_template, thinkingModel(), parts, &prompt));
        QVERIFY(prompt.text.endsWith(QStringLiteral("<|im_start|>assistant\n<think>\n")));
        QVERIFY(prompt.startsOpen);
        QCOMPARE(prompt.generation["thinking_open"].toBool(), true);
        QCOMPARE(prompt.generation["max_thinking_tokens"].toInt(), 1000);
    }

    // Al seguir una respuesta cortada, lo ya dicho va detrás del prompt; si en
    // ello ya cerró el razonamiento, el motor no empieza dentro de él.
    void alSeguirUnaRespuestaVaLoYaDicho() {
        TurnPromptParts parts;
        parts.user = message("user", "hola");
        parts.thinkingLevel = 2;
        parts.answerPrefix = "pienso</think>Hola, te";
        TurnPrompt prompt;
        QVERIFY(buildTurnPrompt(m_template, thinkingModel(), parts, &prompt));
        QVERIFY(prompt.text.endsWith(QStringLiteral("<think>\npienso</think>Hola, te")));
        QVERIFY(prompt.startsOpen);
        QVERIFY(!prompt.generation.contains("thinking_open"));

        parts.answerPrefix = "sigo pensando";
        QVERIFY(buildTurnPrompt(m_template, thinkingModel(), parts, &prompt));
        QCOMPARE(prompt.generation["thinking_open"].toBool(), true);
    }

    // Lo razonado en los tramos anteriores gasta del tope del siguiente (un token
    // cada tres letras), sin bajar de un octavo; antes cada tramo lo tenía entero.
    void loRazonadoEnTramosAnterioresGastaDelTope() {
        TurnPromptParts parts;
        parts.user = message("user", "hola");
        parts.thinkingLevel = 2;   // 1000 con este contexto
        parts.answerPrefix = QString(1500, QLatin1Char('x'));
        TurnPrompt prompt;
        QVERIFY(buildTurnPrompt(m_template, thinkingModel(), parts, &prompt));
        QCOMPARE(prompt.generation["max_thinking_tokens"].toInt(), 1000 - 500);
        parts.thinkingSpent = 400;
        QVERIFY(buildTurnPrompt(m_template, thinkingModel(), parts, &prompt));
        QCOMPARE(prompt.generation["max_thinking_tokens"].toInt(), 125);
        // Lo que ya es respuesta no cuenta.
        parts.thinkingSpent = 0;
        parts.answerPrefix = QStringLiteral("poco</think>") + QString(1500, QLatin1Char('x'));
        QVERIFY(buildTurnPrompt(m_template, thinkingModel(), parts, &prompt));
        QCOMPARE(prompt.generation["max_thinking_tokens"].toInt(), 1000 - 2);
    }

    // El corte en la marca de respuesta solo va con herramientas en el mensaje
    // y con un modelo que tenga esa marca.
    void elCorteEnLaRespuestaDeHerramientaSoloConHerramientas() {
        ModelInfo model = thinkingModel();
        model.tools.responseOpen = QStringLiteral("<tool_response>");
        TurnPromptParts parts;
        parts.user = message("user", "hola");
        TurnPrompt prompt;
        QVERIFY(buildTurnPrompt(m_template, model, parts, &prompt));
        QVERIFY(!prompt.generation.contains("stop_tokens"));
        parts.tools = oneTool();
        QVERIFY(buildTurnPrompt(m_template, model, parts, &prompt));
        QCOMPARE(prompt.generation["stop_tokens"].toArray(), QJsonArray{"<tool_response>"});
        QVERIFY(buildTurnPrompt(m_template, thinkingModel(), parts, &prompt));
        QVERIFY(!prompt.generation.contains("stop_tokens"));
    }

    // La plantilla del Qwen4 no tiene esfuerzo medio y rechaza la conversación:
    // se le pide el bajo, con el tope de razonamiento del nivel elegido. Sin
    // razonar no se le manda ninguno, que también lo rechaza.
    void siLaPlantillaNoTieneEsfuerzoMedioVaElBajo() {
        ChatTemplate strict;
        QVERIFY(strict.load(QStringLiteral(
            "{% if reasoning_effort is defined and reasoning_effort not in ('xhigh', 'high', 'low', 'off') %}"
            "{{ raise_exception('Unexpected reasoning effort ' ~ reasoning_effort) }}{% endif %}"
            "{% if enable_thinking is false and reasoning_effort is defined %}{{ raise_exception('Conflicting') }}{% endif %}"
            "{{ messages[0].content }}|{{ reasoning_effort | default('ninguno') }}{% if enable_thinking %}+{% endif %}")));
        TurnPromptParts parts;
        parts.user = message("user", "hola");
        const char* const expected[] = {"hola|ninguno", "hola|low+", "hola|low+", "hola|high+"};
        for (int level = 0; level <= 3; ++level) {
            parts.thinkingLevel = level;
            TurnPrompt prompt;
            QString error;
            QVERIFY2(buildTurnPrompt(strict, thinkingModel(), parts, &prompt, &error), qPrintable(error));
            QCOMPARE(prompt.text, QString::fromLatin1(expected[level]));
            QVERIFY(error.isEmpty());
        }
        parts.thinkingLevel = 2;
        TurnPrompt prompt;
        QVERIFY(buildTurnPrompt(strict, thinkingModel(), parts, &prompt));
        QCOMPARE(prompt.generation["max_thinking_tokens"].toInt(), 1000);
    }

    // Un modelo que contesta en varios mensajes: el motor no manda sus cabeceras, y al
    // seguir una respuesta cortada hay que volver a ponerlas.
    void alSeguirUnaRespuestaVanLasCabeceras() {
        ChatTemplate glimmer;
        QVERIFY(glimmer.load(QStringLiteral(
            "{%- for m in messages -%}{%- if m.reasoning_content -%}{{- '<|start|>assistant to=self<|message|>' ~ m.reasoning_content ~ '<|eom|>' -}}"
            "{%- endif -%}{{- '<|start|>' ~ m.role ~ (' to=user' if m.role == 'assistant' else '') ~ '<|message|>' ~ m.content ~ '<|eot|>' -}}"
            "{%- endfor -%}{%- if add_generation_prompt -%}{{- '<|start|>assistant' -}}{%- endif -%}")));
        ModelInfo model;
        model.maxSeqLen = 3000;
        model.thinkOpen = QStringLiteral(" to=self<|message|>");
        model.thinkClose = QStringLiteral("<|eom|>");
        TurnPromptParts parts;
        parts.user = message("user", "hola");
        const QString asked = QStringLiteral("<|start|>user<|message|>hola<|eot|><|start|>assistant");
        const QString user = QStringLiteral(" to=user<|message|>"), self = model.thinkOpen, next = QStringLiteral("<|eom|><|start|>assistant");
        const QList<QPair<QString, QString>> cases{
            {"", ""},
            {"hola qu", user + "hola qu"},
            {self + "pien", self + "pien"},
            {self + "pienso<|eom|>", self + "pienso<|eom|>"},
            {self + "pienso<|eom|>hola", self + "pienso" + next + user + "hola"},
            {"miro" + self + "pienso<|eom|>\n\nhola", user + "miro" + next + self + "pienso" + next + user + "hola"}};
        for (const auto& [said, expected] : cases) {
            parts.answerPrefix = said;
            TurnPrompt prompt;
            QVERIFY(buildTurnPrompt(glimmer, model, parts, &prompt));
            QCOMPARE(prompt.text, asked + expected);
            QCOMPARE(prompt.generation.contains("thinking_open"), said == self + "pien");
        }
        // Las llamadas, cada una a su herramienta, y lo dicho antes, como aviso.
        ChatTemplate calls;
        // A mano, con la de un modelo: HEXCORE_MESSAGES_TEMPLATE=<fichero .jinja>.
        QFile real(qEnvironmentVariable("HEXCORE_MESSAGES_TEMPLATE"));
        QVERIFY(calls.load(real.open(QIODevice::ReadOnly) ? QString::fromUtf8(real.readAll()) : FakeMessages::chatTemplate()));
        QJsonObject announced;
        FakeMessages::announce(&announced);
        model.tools = ToolFormat::fromAnnouncement(announced["tools"]);
        const auto call = [](const QString& name, const QString& value) {
            return QStringLiteral("<atem:function_calls>\n<atem:invoke name=\"%1\">\n<atem:parameter name=\"content\">%2").arg(name, value);
        };
        const QString close = QStringLiteral("</atem:parameter>\n</atem:invoke>\n</atem:function_calls>");
        const QString aside = QStringLiteral(" to=commentary<|message|>");
        const QString one = call("create_document", "uno y </atem:function_calls>\n\ndos"), two = call("desk_create", "tr");
        const QList<QPair<QString, QString>> cut{
            {one, " to=create_document<|message|>" + one},
            {"Voy.\n\n" + one, aside + "Voy." + next + " to=create_document<|message|>" + one},
            {self + "pienso<|eom|>" + one, self + "pienso" + next + " to=create_document<|message|>" + one},
            {self + "pienso<|eom|>Voy.\n\n" + one + close + "\n\n" + two,
             self + "pienso" + next + aside + "Voy." + next + " to=create_document<|message|>" + one + close + next +
                 " to=desk_create<|message|>" + two},
            {self + "pienso<|eom|>\n\n", self + "pienso" + next + user},
            {one + close + "\n\n", " to=create_document<|message|>" + one + close + next + user},
            {"Voy.\n\n<atem:function_calls>\n<atem:inv", aside + "Voy." + next + user + "<atem:function_calls>\n<atem:inv"}};
        for (const auto& [said, expected] : cut) {
            parts.answerPrefix = said;
            TurnPrompt prompt;
            QVERIFY(buildTurnPrompt(calls, model, parts, &prompt));
            QVERIFY2(prompt.text.endsWith(QStringLiteral("<|start|>assistant") + expected), qPrintable(prompt.text));
        }
        // Los demás siguen igual, con lo dicho tal cual.
        parts.answerPrefix = QStringLiteral("cavilo</think>\n\nhola");
        parts.thinkingLevel = 1;
        TurnPrompt prompt;
        QVERIFY(buildTurnPrompt(m_template, thinkingModel(), parts, &prompt));
        QVERIFY(prompt.text.endsWith(QStringLiteral("<think>\ncavilo</think>\n\nhola")));
    }

    // Lo razonado en los turnos anteriores, solo si la plantilla lo va a poner.
    void loRazonadoVaSiLaPlantillaLoConserva() {
        const auto load = [](ChatTemplate& out, const char* source) { return out.load(QString::fromUtf8(source)); };
        ChatTemplate keeps, drops, plain;
        QVERIFY(load(keeps, "{% for m in messages %}[{{ m.reasoning_content | default('') }}]{{ m.content }}{% endfor %}"));
        // Como la del Qwen 3.5: solo tras el último mensaje de la persona.
        QVERIFY(load(drops, "{% for m in messages %}{% if m.reasoning_content and loop.index0 >= 2 %}[{{ m.reasoning_content }}]"
                            "{% endif %}{{ m.content }}{% endfor %}"));
        QVERIFY(load(plain, "{% for m in messages %}{{ m.content }}{% endfor %}"));
        QVERIFY(templateKeepsReasoning(keeps, thinkingModel()));
        QVERIFY(!templateKeepsReasoning(keeps, {}));
        QVERIFY(!templateKeepsReasoning(drops, thinkingModel()));
        QVERIFY(!templateKeepsReasoning(plain, thinkingModel()));

        TurnPromptParts parts;
        QJsonObject answer = message("assistant", "buenas");
        answer.insert("reasoning_content", "saludo");
        answer.insert("id", 7);
        parts.history = {message("user", "hola"), answer};
        parts.user = message("user", "adiós");
        TurnPrompt prompt;
        QVERIFY(buildTurnPrompt(keeps, thinkingModel(), parts, &prompt));
        QCOMPARE(prompt.text, QStringLiteral("[]hola[]buenas[]adiós"));
        parts.keepsReasoning = true;
        QVERIFY(buildTurnPrompt(keeps, thinkingModel(), parts, &prompt));
        QCOMPARE(prompt.text, QStringLiteral("[]hola[saludo]buenas[]adiós"));
    }

    void siLaPlantillaRechazaLaConversacionDaElMotivo() {
        TurnPromptParts parts;
        parts.history = {message("user", "hola"), message("system", "tarde")};
        parts.user = message("user", "adiós");
        TurnPrompt prompt;
        QString error;
        QVERIFY(!buildTurnPrompt(m_template, thinkingModel(), parts, &prompt, &error));
        QVERIFY2(error.contains(QStringLiteral("solo puede ir el primero")), qPrintable(error));
    }
};

QTEST_APPLESS_MAIN(TurnPromptTest)
#include "test_turn_prompt.moc"
