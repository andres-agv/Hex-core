#include "fake_messages.hpp"

#include <QRegularExpression>

namespace {
const QString kStart = QStringLiteral("<|start|>"), kMessage = QStringLiteral("<|message|>");
const QString kNext = QStringLiteral("<|eom|>"), kEnd = QStringLiteral("<|eot|>");

// Un aviso cortado a medias no sabe el cliente que lo es: aquí da igual que vaya como
// respuesta. Una llamada sí tiene que ir a su herramienta.
QString sameRecipient(QString text) {
    static const QRegularExpression to(QStringLiteral(" to=commentary<"));
    return text.replace(to, QStringLiteral(" to=user<"));
}
}

void FakeMessages::announce(QJsonObject* model) {
    model->insert(QStringLiteral("thinking"), QJsonObject{{"open", " to=self<|message|>"}, {"close", "<|eom|>"}});
    model->insert(QStringLiteral("tools"),
                  QJsonObject{{"syntax", "atem_xml"},
                              {"call", QJsonObject{{"open", "<atem:function_calls>"}, {"close", "</atem:function_calls>"}}},
                              {"response", QJsonValue()}});
}

QString FakeMessages::chatTemplate() {
    return QStringLiteral(
        "{%- set reasoning_effort = reasoning_effort | default('xhigh', true) -%}"
        "{%- if reasoning_effort not in ['low', 'medium', 'high', 'xhigh'] -%}"
        "{{- raise_exception('Unsupported reasoning_effort: ' ~ reasoning_effort) -}}{%- endif -%}"
        "{{- '<|start|>system<|message|>strength=' ~ reasoning_effort ~ ';' -}}"
        "{%- for t in tools or [] -%}{{- t.function.name ~ ';' -}}{%- endfor -%}{{- '<|eot|>' -}}"
        "{%- for m in messages -%}"
        "{%- if m.role == 'assistant' -%}"
        "{%- if m.reasoning_content -%}{{- '<|start|>assistant to=self<|message|>' ~ m.reasoning_content ~ '<|eom|>' -}}{%- endif -%}"
        "{%- if m.tool_calls -%}"
        "{%- if m.content -%}{{- '<|start|>assistant to=commentary<|message|>' ~ m.content ~ '<|eom|>' -}}{%- endif -%}"
        "{%- for c in m.tool_calls -%}"
        "{{- '<|start|>assistant to=' ~ c.function.name ~ '<|message|><atem:function_calls>\\n<atem:invoke name=\"' ~ c.function.name ~ '\">\\n' -}}"
        "{%- for k, v in c.function.arguments.items() -%}{{- '<atem:parameter name=\"' ~ k ~ '\">' ~ v ~ '</atem:parameter>\\n' -}}{%- endfor -%}"
        "{{- '</atem:invoke>\\n</atem:function_calls>' ~ ('<|eot|>' if loop.last else '<|eom|>') -}}"
        "{%- endfor -%}"
        "{%- else -%}{{- '<|start|>assistant to=user<|message|>' ~ m.content ~ '<|eot|>' -}}{%- endif -%}"
        "{%- elif m.role == 'tool' -%}{%- set ns = namespace(name='') -%}"
        "{%- for other in messages -%}{%- for c in other.tool_calls or [] -%}"
        "{%- if c.id == m.tool_call_id -%}{%- set ns.name = c.function.name -%}{%- endif -%}{%- endfor -%}{%- endfor -%}"
        "{{- '<|start|>tool ' ~ (m.name or ns.name) ~ '<|message|>' ~ m.content ~ '<|eot|>' -}}"
        "{%- else -%}{{- '<|start|>' ~ m.role ~ '<|message|>' ~ m.content ~ '<|eot|>' -}}{%- endif -%}"
        "{%- endfor -%}"
        "{%- if add_generation_prompt -%}{{- '<|start|>assistant' -}}{%- endif -%}");
}

QString FakeMessages::answer(const QString& prompt, int block, bool* cut) const {
    *cut = false;
    const qsizetype rounds = prompt.count(QStringLiteral("<|start|>user")) - 1 + prompt.count(QStringLiteral("<|start|>tool "));
    static const QRegularExpression strength(QStringLiteral("strength=(\\w+);"));
    static const QRegularExpression result(QStringLiteral("<\\|start\\|>tool (\\w*)<"));
    QStringList results;
    for (auto it = result.globalMatch(prompt); it.hasNext();)
        results.append(it.next().captured(1));
    const QString raw = sameRecipient(m_script.at(rounds).toString()
                                          .replace(QStringLiteral("{esfuerzo}"), strength.match(prompt).captured(1))
                                          .replace(QStringLiteral("{resultados}"), results.join(QLatin1Char(','))));
    const QString known = sameRecipient(prompt);
    // Si el prompt acaba con el principio de la respuesta, se sigue desde ahí.
    qsizetype at = raw.size();
    while (at > 0 && !known.endsWith(kStart + QStringLiteral("assistant") + raw.left(at)))
        --at;
    bool header = prompt.lastIndexOf(kStart) > prompt.lastIndexOf(kMessage);
    bool delivered = !header;
    QString to, out;
    while (at < raw.size()) {
        const QStringView rest = QStringView(raw).mid(at);
        if (rest.startsWith(kEnd))
            break;
        if (block > 0 && out.size() >= block) {
            *cut = true;
            break;
        }
        if (rest.startsWith(kStart)) {
            header = true;
            to.clear();
            at += kStart.size();
        } else if (rest.startsWith(kMessage)) {
            header = false;
            const bool self = to.endsWith(QStringLiteral("to=self"));
            if (self)
                out += QStringLiteral(" to=self<|message|>");
            else if (std::exchange(delivered, true))
                out += QStringLiteral("\n\n");
            at += kMessage.size();
        } else if (rest.startsWith(kNext)) {
            // Solo el cierre del razonamiento sale en el texto.
            if (raw.lastIndexOf(QStringLiteral(" to=self<"), at) > raw.lastIndexOf(QStringLiteral(" to=user<"), at))
                out += kNext;
            at += kNext.size();
        } else {
            (header ? to : out) += raw.at(at++);
        }
    }
    return out;
}
