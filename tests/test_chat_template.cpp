#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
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

    // `sort`, con los argumentos de Jinja. La plantilla del Qwen4 ordena con él los
    // resultados de las herramientas en todos los turnos: sin el filtro no formateaba nada.
    void ordenaConSort() {
        const auto render = [](const QString& source, const QJsonArray& messages = {}) {
            ChatTemplate t;
            QString prompt, error;
            ChatTemplate::Inputs in;
            in.messages = messages;
            return t.load(source, &error) && t.render(in, &prompt, &error) ? prompt : QStringLiteral("ERROR: ") + error;
        };
        QCOMPARE(render("{{ [3, 1, 2] | sort | join(',') }}|{{ [3, 1, 2] | sort(reverse=true) | join(',') }}|{{ [] | sort | length }}"),
                 QStringLiteral("1,2,3|3,2,1|0"));
        // Sin distinguir mayúsculas, salvo que se pida.
        QCOMPARE(render("{{ ['b', 'A', 'c'] | sort | join }}|{{ ['b', 'A', 'c'] | sort(case_sensitive=true) | join }}|"
                        "{{ ['b', 'A', 'c'] | sort(true) | join }}"),
                 QStringLiteral("Abc|Abc|cbA"));
        // Por atributo, y estable: los iguales siguen en su orden, también al revés.
        const QJsonArray rows{QJsonObject{{"role", "b"}, {"content", "1"}}, QJsonObject{{"role", "a"}, {"content", "2"}},
                              QJsonObject{{"role", "b"}, {"content", "3"}}, QJsonObject{{"role", "a"}, {"content", "4"}}};
        const QString contents = QStringLiteral("{% for m in messages | sort(%1) %}{{ m.content }}{% endfor %}");
        QCOMPARE(render(contents.arg("attribute='role'"), rows), QStringLiteral("2413"));
        QCOMPARE(render(contents.arg("attribute='role', reverse=true"), rows), QStringLiteral("1324"));
        QCOMPARE(render(contents.arg("attribute='role,content', reverse=true"), rows), QStringLiteral("3142"));
        // Como en la plantilla del Qwen4: sobre el campo de un `namespace`, con atributos anidados o por índice.
        QCOMPARE(render("{% set o = namespace(p=[]) %}{% set o.p = o.p + [{'position': 1, 'm': {'n': 'x'}}] %}"
                        "{% set o.p = o.p + [{'position': 0, 'm': {'n': 'y'}}] %}{% set o.p = o.p | sort(attribute='position') %}"
                        "{% for i in o.p %}{{ i.m.n }}{% endfor %}|{% for i in o.p | sort(attribute='m.n') %}{{ i.position }}{% endfor %}|"
                        "{% for i in [[2, 'a'], [1, 'b']] | sort(attribute=0) %}{{ i[1] }}{% endfor %}"),
                 QStringLiteral("yx|10|ba"));
        // No cambia la lista de origen, y lo que no se puede comparar da el motivo.
        QCOMPARE(render("{% set a = [2, 1] %}{{ a | sort | join }}{{ a | join }}"), QStringLiteral("1221"));
        QVERIFY2(render("{{ [1, 'a'] | sort }}").startsWith(QStringLiteral("ERROR: sort: cannot compare")),
                 qPrintable(render("{{ [1, 'a'] | sort }}")));
    }

    // Lo que usa la plantilla de Muse Glimmer y minja no traía. Los resultados son los de Jinja.
    void sameasReplaceYUnique() {
        const auto render = [](const QString& source) {
            ChatTemplate t;
            QString prompt, error;
            return t.load(source, &error) && t.render({}, &prompt, &error) ? prompt : QStringLiteral("ERROR: ") + error;
        };
        QCOMPARE(render("{{ false is sameas false }}|{{ true is sameas(false) }}|{{ none is sameas false }}|{{ 0 is sameas false }}|"
                        "{{ falta is sameas false }}|{{ falta is not sameas false }}|{{ none is sameas none }}"),
                 QStringLiteral("True|False|False|False|False|True|True"));
        QCOMPARE(render("{{ true or false is not sameas false }}|{{ false is sameas false and 1 == 2 }}"), QStringLiteral("True|False"));
        QCOMPARE(render("{{ 'a<|b<|' | replace('<|', '< |') }}|{{ 'aaa' | replace('a', 'aa', 2) }}|{{ 12 | replace('1', 'x') }}|"
                        "{{ 'aaa' | replace('a', 'b', count=1) ~ '!' }}"),
                 QStringLiteral("a< |b< ||aaaaa|x2|baa!"));
        QVERIFY(render("{{ 'a' | replace('', 'b') }}").startsWith(QStringLiteral("ERROR: replace")));
        QCOMPARE(render("{{ ['b', 'B', 'a', 'b'] | unique | join }}|{{ ['b', 'B', 'a', 'b'] | unique(case_sensitive=true) | join }}|"
                        "{{ ['b', 'B', 'a'] | unique(case_sensitive=true) | sort(case_sensitive=true) | join }}|{{ [1, 1, 2] | unique | join }}"),
                 QStringLiteral("ba|bBa|Bab|12"));
    }

    // A mano, con la plantilla de un modelo: HEXCORE_TEMPLATE_CASES=<json> con
    // {template, cases: [{name, messages, tools, extra, expected}]}, donde
    // `expected` es lo que da Jinja de verdad. Tiene que salir lo mismo.
    void laPlantillaDeUnModeloDaLoMismoQueJinja() {
        QFile file(qEnvironmentVariable("HEXCORE_TEMPLATE_CASES"));
        if (file.fileName().isEmpty())
            QSKIP("sin HEXCORE_TEMPLATE_CASES");
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject all = QJsonDocument::fromJson(file.readAll()).object();
        ChatTemplate t;
        QString error;
        QVERIFY2(t.load(all["template"].toString(), &error), qPrintable(error));
        int different = 0;
        const QJsonArray cases = all["cases"].toArray();
        for (const QJsonValue& c : cases) {
            ChatTemplate::Inputs in;
            in.messages = c["messages"].toArray();
            in.tools = c["tools"].toArray();
            in.extra = c["extra"].toObject();
            QString prompt;
            const QString expected = c["expected"].toString();
            if (!t.render(in, &prompt, &error))
                prompt = QStringLiteral("ERROR: ") + error;
            if (prompt != expected) {
                ++different;
                qsizetype at = 0;
                while (at < prompt.size() && at < expected.size() && prompt.at(at) == expected.at(at))
                    ++at;
                qInfo().noquote() << "DISTINTO" << c["name"].toString() << "en" << at << ":"
                                  << prompt.mid(qMax<qsizetype>(0, at - 40), 120) << "/ Jinja:" << expected.mid(qMax<qsizetype>(0, at - 40), 120);
            } else
                qInfo().noquote() << "igual   " << c["name"].toString() << prompt.size();
        }
        QVERIFY(!cases.isEmpty());
        QCOMPARE(different, 0);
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
