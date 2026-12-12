#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

#include "hexcore/chat_template.hpp"
#include "hexcore/system_prompt.hpp"

using hexcore::ChatTemplate;

namespace {

QJsonObject message(const QString& role, const QString& content) {
    return {{"role", role}, {"content", content}};
}

// Una plantilla con la forma de las de verdad: bucle, condiciones, recortes de
// espacio con `-`, turno abierto al final.
const char* kChatML =
    "{{ bos_token }}"
    "{% for message in messages %}\n"
    "    {%- if message['role'] == 'system' and not loop.first %}\n"
    "        {{- raise_exception('el mensaje de sistema solo puede ir el primero') }}\n"
    "    {%- endif %}\n"
    "    {{- '<|im_start|>' + message['role'] + '\\n' + message['content'] | trim + '<|im_end|>\\n' }}\n"
    "{%- endfor %}\n"
    "{%- if add_generation_prompt %}\n"
    "    {{- '<|im_start|>assistant\\n' }}\n"
    "    {%- if enable_thinking is defined and enable_thinking is false %}\n"
    "        {{- '<think>\\n\\n</think>\\n\\n' }}\n"
    "    {%- endif %}\n"
    "{%- endif %}";

}

class ChatTemplateTest : public QObject {
    Q_OBJECT
private slots:
    // El mensaje de sistema: sin personalidad ni memoria es el de siempre.
    void preambuloSinMemoriaEsElDeSiempre() {
        using hexcore::systemPreamble;
        const QString tools = QStringLiteral("You are an assistant…");
        QCOMPARE(systemPreamble({}, {}, tools), tools);
        QCOMPARE(systemPreamble({}, {}, {}), QString());
        QCOMPARE(systemPreamble({}, QStringLiteral("M"), tools), QStringLiteral("M\n\n") + tools);
        QCOMPARE(systemPreamble(QStringLiteral("P"), QStringLiteral("M"), {}), QStringLiteral("P\n\nM"));
        QCOMPARE(systemPreamble(QStringLiteral("P"), {}, tools), QStringLiteral("P\n\n") + tools);
        // La nota de cierre, detrás de todo, aunque no haya nada más.
        QCOMPARE(systemPreamble({}, QStringLiteral("M"), tools, QStringLiteral("N")),
                 QStringLiteral("M\n\n") + tools + QStringLiteral("\n\nN"));
        QCOMPARE(systemPreamble({}, {}, {}, QStringLiteral("N")), QStringLiteral("N"));
    }

    void vaciaNoEsValida() {
        ChatTemplate t;
        QVERIFY(!t.isValid());
        QString prompt, error;
        QVERIFY(!t.render({}, &prompt, &error));
        QVERIFY(!error.isEmpty());
    }

    void formateaUnaConversacion() {
        ChatTemplate t;
        QVERIFY(t.load(QString::fromUtf8(kChatML)));
        ChatTemplate::Inputs in;
        in.bosToken = "<s>";
        in.messages = {message("system", "Eres breve."), message("user", "  ¿Qué tal, señor?  "),
                       message("assistant", "Bien."), message("user", "Adiós")};
        QString prompt, error;
        QVERIFY2(t.render(in, &prompt, &error), qPrintable(error));
        QCOMPARE(prompt, QStringLiteral(
            "<s><|im_start|>system\nEres breve.<|im_end|>\n"
            "<|im_start|>user\n¿Qué tal, señor?<|im_end|>\n"
            "<|im_start|>assistant\nBien.<|im_end|>\n"
            "<|im_start|>user\nAdiós<|im_end|>\n"
            "<|im_start|>assistant\n"));
    }

    void sinTurnoAbiertoSiNoSePide() {
        ChatTemplate t;
        QVERIFY(t.load(QString::fromUtf8(kChatML)));
        ChatTemplate::Inputs in;
        in.messages = {message("user", "hola")};
        in.addGenerationPrompt = false;
        QString prompt;
        QVERIFY(t.render(in, &prompt));
        QCOMPARE(prompt, QStringLiteral("<|im_start|>user\nhola<|im_end|>\n"));
    }

    void lasVariablesExtraLlegan() {
        ChatTemplate t;
        QVERIFY(t.load(QString::fromUtf8(kChatML)));
        ChatTemplate::Inputs in;
        in.messages = {message("user", "hola")};
        in.extra = {{"enable_thinking", false}};
        QString prompt;
        QVERIFY(t.render(in, &prompt));
        QVERIFY(prompt.endsWith(QStringLiteral("<|im_start|>assistant\n<think>\n\n</think>\n\n")));
    }

    void laPlantillaPuedeRechazarLaConversacion() {
        ChatTemplate t;
        QVERIFY(t.load(QString::fromUtf8(kChatML)));
        ChatTemplate::Inputs in;
        in.messages = {message("user", "hola"), message("system", "tarde")};
        QString prompt, error;
        QVERIFY(!t.render(in, &prompt, &error));
        QVERIFY2(error.contains(QStringLiteral("solo puede ir el primero")), qPrintable(error));
    }

    void lasHerramientasSePuedenRecorrer() {
        ChatTemplate t;
        QVERIFY(t.load(QStringLiteral(
            "{% if tools %}{% for tool in tools %}[{{ tool.function.name }}]{% endfor %}{% else %}sin{% endif %}")));
        ChatTemplate::Inputs in;
        QString prompt;
        QVERIFY(t.render(in, &prompt));
        QCOMPARE(prompt, QStringLiteral("sin"));
        in.tools = {QJsonObject{{"type", "function"}, {"function", QJsonObject{{"name", "buscar"}}}},
                    QJsonObject{{"type", "function"}, {"function", QJsonObject{{"name", "leer"}}}}};
        QVERIFY(t.render(in, &prompt));
        QCOMPARE(prompt, QStringLiteral("[buscar][leer]"));
    }

    // Jinja une las cadenas literales seguidas; las plantillas reales lo usan
    // para partir mensajes largos en varias líneas.
    void uneLasCadenasLiteralesSeguidas() {
        ChatTemplate t;
        QString error;
        QVERIFY2(t.load(QStringLiteral("{{ 'uno, '\n   \"dos, \"\n   'tres' }}|{{ ('a' 'b') | upper }}"), &error),
                 qPrintable(error));
        QString prompt;
        QVERIFY(t.render({}, &prompt));
        QCOMPARE(prompt, QStringLiteral("uno, dos, tres|AB"));
    }

    // La plantilla de MiniCPM5 declara las herramientas con tojson(ensure_ascii=False).
    void tojsonAdmiteEnsureAscii() {
        ChatTemplate t;
        QString error;
        QVERIFY2(t.load(QStringLiteral("{% for tool in tools %}{{ tool | tojson(ensure_ascii=False) }}{% endfor %}"), &error),
                 qPrintable(error));
        ChatTemplate::Inputs inputs;
        inputs.tools = {QJsonObject{{"name", QStringLiteral("vacía")}}};
        QString prompt;
        QVERIFY2(t.render(inputs, &prompt, &error), qPrintable(error));
        QCOMPARE(prompt, QStringLiteral("{\"name\": \"vacía\"}"));
    }

    void unaPlantillaRotaDaElMotivo() {
        ChatTemplate t;
        QString error;
        QVERIFY(!t.load(QStringLiteral("{% for m in messages %}sin cerrar"), &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!t.isValid());
    }

    void cargarOtraSustituyeALaAnterior() {
        ChatTemplate t;
        QVERIFY(t.load(QStringLiteral("uno")));
        QVERIFY(t.load(QStringLiteral("dos")));
        QString prompt;
        QVERIFY(t.render({}, &prompt));
        QCOMPARE(prompt, QStringLiteral("dos"));
    }
};

QTEST_APPLESS_MAIN(ChatTemplateTest)
#include "test_chat_template.moc"
