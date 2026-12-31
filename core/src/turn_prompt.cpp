#include "hexcore/turn_prompt.hpp"

#include "chat_messages.hpp"
#include "hexcore/thinking.hpp"

namespace hexcore {

using namespace detail;

namespace {
const int kBudget[] = {0, 512, 2048, 6144};
const char* const kEffort[] = {"", "low", "medium", "high"};

int clampLevel(int level) { return qBound(0, level, 3); }

// Al historial le quita lo razonado: la plantilla no lo iba a poner.
QJsonArray withoutReasoning(QJsonArray messages) {
    for (qsizetype i = 0; i < messages.size(); ++i) {
        QJsonObject message = messages.at(i).toObject();
        if (message.contains(QStringLiteral("reasoning_content"))) {
            message.remove(QStringLiteral("reasoning_content"));
            messages.replace(i, message);
        }
    }
    return messages;
}

// Las cabeceras de los mensajes con los que contesta un modelo que escribe varios, cada
// uno con su destinatario (Muse Glimmer). Vacías, el modelo contesta de una vez.
struct Headers {
    QString answer;         // lo dicho a la persona al acabar
    QString aside;          // lo dicho antes de llamar a una herramienta
    QString call;           // una llamada, con `kProbeTool` donde va el nombre de la herramienta
    QString beforeName;     // en la llamada, lo que va de su marca de apertura al nombre…
    QChar afterName;        // … y lo que cierra el nombre
    bool any() const { return !answer.isEmpty(); }
};
const QString kProbeTool = QStringLiteral("hextoolprobe");

// Se sacan de la plantilla, dándole una respuesta marcada con razonamiento y otra que
// además llama a una herramienta.
Headers messageHeaders(const ChatTemplate& chatTemplate, const ModelInfo& model) {
    Headers headers;
    if (!model.thinks())
        return headers;
    const QString thought = QStringLiteral("hexreasoningprobe"), said = QStringLiteral("hexanswerprobe");
    // Lo que la plantilla escribe detrás del razonamiento.
    const auto written = [&](const QJsonArray& calls) {
        QJsonObject answer{{QStringLiteral("role"), QStringLiteral("assistant")},
                           {QStringLiteral("content"), said},
                           {QStringLiteral("reasoning_content"), thought}};
        if (!calls.isEmpty())
            answer.insert(QStringLiteral("tool_calls"), calls);
        ChatTemplate::Inputs inputs;
        inputs.messages = {QJsonObject{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), QStringLiteral("a")}},
                           answer};
        inputs.bosToken = model.bosToken;
        inputs.eosToken = model.eosToken;
        inputs.addGenerationPrompt = false;
        inputs.extra = thinkingInputs(chatTemplate, model, 1);
        QString text;
        if (!chatTemplate.render(inputs, &text))
            return QString();
        const qsizetype from = text.indexOf(thought);
        const qsizetype close = from < 0 ? -1 : text.indexOf(model.thinkClose, from);
        return close < 0 ? QString() : text.mid(close + model.thinkClose.size());
    };
    const QString plain = written({});
    headers.answer = plain.left(qMax(qsizetype(0), plain.indexOf(said)));
    if (headers.answer.trimmed().isEmpty())
        headers.answer.clear();
    headers.aside = headers.answer;
    if (!headers.any() || !model.tools.usable())
        return headers;
    QString rest = written({QJsonObject{{QStringLiteral("id"), QStringLiteral("call_0_0")},
                                        {QStringLiteral("type"), QStringLiteral("function")},
                                        {QStringLiteral("function"), QJsonObject{{QStringLiteral("name"), kProbeTool},
                                                                                 {QStringLiteral("arguments"), QJsonObject()}}}}});
    // Lo dicho antes de la llamada, con su cabecera y su cierre. Hay plantillas que no lo ponen.
    QString aside = headers.answer;
    if (const qsizetype at = rest.indexOf(said); at >= 0) {
        aside = rest.left(at);
        rest = rest.mid(at + said.size());
        if (!rest.startsWith(model.thinkClose))
            return headers;
        rest = rest.mid(model.thinkClose.size());
    }
    const qsizetype open = rest.indexOf(model.tools.callOpen);
    const qsizetype named = open + model.tools.callOpen.size();
    const qsizetype name = open <= 0 ? -1 : rest.indexOf(kProbeTool, named);
    if (name < 0 || name + kProbeTool.size() >= rest.size())
        return headers;
    headers.aside = aside;
    headers.call = rest.left(open);
    headers.beforeName = rest.mid(named, name - named);
    headers.afterName = rest.at(name + kProbeTool.size());
    return headers;
}

// Un mensaje de los que llevaba dichos, con su cabecera.
struct SaidMessage {
    QString header;
    QStringView text;
};

// Lo dicho entre dos razonamientos, en sus mensajes: el motor los da seguidos, con una
// línea en blanco entre uno y otro que no es de ninguno. Cada llamada va a su
// herramienta; si se cortó antes de nombrarla no se sabe, y va como dicho a la persona.
// `first`: no hay nada delante.
QList<SaidMessage> saidMessages(QStringView piece, bool first, const Headers& headers, const ToolFormat& tools) {
    const QStringView gap = u"\n\n";
    QList<SaidMessage> out;
    // Cortada justo tras esa línea, el mensaje siguiente ya había empezado.
    bool begun = piece.startsWith(gap);
    if (begun && !first)
        piece = piece.mid(gap.size());
    while (!piece.isEmpty() || begun) {
        begun = false;
        const qsizetype open = headers.call.isEmpty() ? -1 : piece.indexOf(tools.callOpen);
        if (open < 0) {
            out.append({headers.answer, piece});
            break;
        }
        QStringView before = piece.left(open);
        if (before.endsWith(gap))
            before.chop(gap.size());
        if (!before.isEmpty())
            out.append({headers.aside, before});
        piece = piece.mid(open);
        QString header = headers.answer;
        const QStringView named = piece.mid(tools.callOpen.size());
        if (named.startsWith(headers.beforeName)) {
            const QStringView name = named.mid(headers.beforeName.size());
            if (const qsizetype end = name.indexOf(headers.afterName); end > 0)
                header = QString(headers.call).replace(kProbeTool, name.left(end).toString());
        }
        const qsizetype end = toolCallEnd(piece, tools);
        out.append({header, piece.left(end < 0 ? piece.size() : end)});
        piece = end < 0 ? QStringView() : piece.mid(end);
        begun = piece.startsWith(gap);
        if (begun)
            piece = piece.mid(gap.size());
    }
    return out;
}

// El motor no manda las cabeceras de los mensajes, así que lo dicho no las lleva. Al
// seguir una respuesta cortada hay que ponérselas: sin ellas, el motor tomaba lo que
// venía detrás por una cabecera y no lo enseñaba. `prompt` acaba con el principio de la
// primera.
QString withHeaders(const QString& prompt, const QString& said, const Headers& headers, const ModelInfo& model,
                    bool startsOpen) {
    qsizetype begun = headers.answer.size();
    while (begun > 0 && !prompt.endsWith(QStringView(headers.answer).left(begun)))
        --begun;
    if (begun == 0)
        return said;
    const QString start = headers.answer.left(begun);
    QString out;
    qsizetype at = 0;
    bool thinking = startsOpen;
    while (at < said.size()) {
        if (thinking) {
            const qsizetype close = said.indexOf(model.thinkClose, at);
            const qsizetype end = close < 0 ? said.size() : close + model.thinkClose.size();
            out += QStringView(said).mid(at, end - at);
            at = end;
            thinking = false;
            continue;
        }
        const qsizetype open = model.thinkOpen.isEmpty() ? -1 : said.indexOf(model.thinkOpen, at);
        const QStringView piece = QStringView(said).mid(at, open < 0 ? -1 : open - at);
        const QList<SaidMessage> messages = saidMessages(piece, out.isEmpty(), headers, model.tools);
        for (qsizetype i = 0; i < messages.size(); ++i) {
            out += out.isEmpty() && messages.at(i).header.startsWith(start) ? messages.at(i).header.mid(begun)
                                                                            : messages.at(i).header;
            out += messages.at(i).text;
            if (i + 1 < messages.size() || open >= 0)
                out += model.thinkClose;
        }
        if (open < 0)
            break;
        out += (out.isEmpty() ? QString() : start) + model.thinkOpen;
        at = open + model.thinkOpen.size();
        thinking = true;
    }
    return out;
}
}

QJsonObject thinkingInputs(const ChatTemplate& chatTemplate, const ModelInfo& model, int thinkingLevel) {
    const int level = clampLevel(thinkingLevel);
    const QString kSwitch = QStringLiteral("enable_thinking"), kHowMuch = QStringLiteral("reasoning_effort");
    if (level > 0)
        return {{kSwitch, true}, {kHowMuch, QLatin1String(kEffort[level])}};
    const QJsonObject off{{kSwitch, false}};
    if (!model.thinks())
        return off;
    const auto render = [&](const QJsonObject& extra) {
        ChatTemplate::Inputs inputs;
        inputs.messages = {QJsonObject{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), QStringLiteral("a")}}};
        inputs.bosToken = model.bosToken;
        inputs.eosToken = model.eosToken;
        inputs.extra = extra;
        QString text;
        return chatTemplate.render(inputs, &text) ? text : QString();
    };
    const QJsonObject lowest{{kSwitch, false}, {kHowMuch, QLatin1String(kEffort[1])}};
    const QString without = render(off);
    return without == render({{kSwitch, true}}) && !render(lowest).isEmpty() ? lowest : off;
}

QJsonObject turnGeneration(int thinkingLevel, int contextLength, int blockTokens, double temperature,
                           int thinkingSpent) {
    const int level = clampLevel(thinkingLevel);
    const int whole = level > 0 ? qMin(kBudget[level], contextLength / 3) : 0;
    QJsonObject generation{{QStringLiteral("max_thinking_tokens"),
                            qMax(whole / 8, whole - qMax(0, thinkingSpent))},
                           {QStringLiteral("max_visible_tokens"), blockTokens}};
    if (temperature >= 0)
        generation.insert(QStringLiteral("temperature"), temperature);
    return generation;
}

bool templateKeepsReasoning(const ChatTemplate& chatTemplate, const ModelInfo& model) {
    if (!model.thinks())
        return false;
    const QString mark = QStringLiteral("hexreasoningprobe");
    const auto says = [](const char* role, const char* text) {
        return QJsonObject{{QStringLiteral("role"), QLatin1String(role)}, {QStringLiteral("content"), QLatin1String(text)}};
    };
    QJsonObject answer = says("assistant", "b");
    answer.insert(QStringLiteral("reasoning_content"), mark);
    ChatTemplate::Inputs inputs;
    inputs.messages = {says("user", "a"), answer, says("user", "c")};
    inputs.bosToken = model.bosToken;
    inputs.eosToken = model.eosToken;
    inputs.extra = {{QStringLiteral("enable_thinking"), true}, {QStringLiteral("reasoning_effort"), QStringLiteral("low")}};
    QString text;
    return chatTemplate.render(inputs, &text) && text.contains(mark);
}

bool buildTurnPrompt(const ChatTemplate& chatTemplate, const ModelInfo& model, const TurnPromptParts& parts,
                     TurnPrompt* prompt, QString* error) {
    const int level = clampLevel(parts.thinkingLevel);
    const bool think = level > 0;
    ChatTemplate::Inputs inputs;
    // La memoria y las instrucciones de las herramientas van delante como
    // mensaje de sistema; las herramientas se declaran con la plantilla.
    if (!parts.system.isEmpty())
        inputs.messages.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("system")},
                                           {QStringLiteral("content"), parts.system}});
    inputs.tools = parts.tools;
    for (const QJsonValue& message : forTemplate(parts.keepsReasoning ? parts.history : withoutReasoning(parts.history)))
        inputs.messages.append(message);
    // Lo que la app pone con el mensaje (el índice de la mesa) y sus notas (dijo
    // que había hecho la imagen sin pedirla, o acabó sin contestar) van detrás
    // de lo escrito, y así entra al historial (`ChatSession::finishTurn`).
    inputs.messages.append(forTemplate({withAppText(parts.user, {parts.context, parts.appNote})}).first());
    for (const QJsonValue& message : forTemplate(parts.toolMessages))
        inputs.messages.append(message);
    inputs.bosToken = model.bosToken;
    inputs.eosToken = model.eosToken;
    inputs.extra = thinkingInputs(chatTemplate, model, level);
    QString text;
    if (!chatTemplate.render(inputs, &text, error)) {
        // No todas tienen término medio: la del Qwen4 solo admite low, high y
        // xhigh, y rechaza la conversación. Se le pide el bajo: con el alto
        // razona más de lo que da el tope de este nivel, que lo cortaría.
        if (level != 2)
            return false;
        inputs.extra.insert(QStringLiteral("reasoning_effort"), QLatin1String(kEffort[1]));
        if (!chatTemplate.render(inputs, &text)) {
            inputs.extra.insert(QStringLiteral("reasoning_effort"), QLatin1String(kEffort[3]));
            if (!chatTemplate.render(inputs, &text))
                return false;
        }
        if (error)
            error->clear();
    }

    // Si la plantilla acaba con la marca que abre el razonamiento, lo que se
    // genere empieza dentro de él; el motor tiene que saberlo para contarlo,
    // salvo que al seguir una respuesta cortada ya lo hubiera cerrado.
    // Puede acabar con la marca y una etiqueta («<|channel>thought»).
    const bool startsOpen = think && promptOpensThinking(text, model.thinkOpen, model.thinkClose);
    const ThinkingSplit before = splitThinking(parts.answerPrefix, model.thinkOpen, model.thinkClose, startsOpen, true);
    // Lo razonado en los tramos ya hechos de esta respuesta también gasta del
    // tope: sin contarlo, cada tramo de 1.024 tokens volvía a tener el tope
    // entero y MiniCPM5 razonaba miles de tokens sin enseñar nada (2026-12-12).
    // A ojo, por letras, como lo de las vueltas de herramientas.
    QJsonObject generation = turnGeneration(level, model.maxSeqLen, parts.blockTokens, parts.temperature,
                                            parts.thinkingSpent + int((before.thinking.size() + 2) / 3));
    if (before.open)
        generation.insert(QStringLiteral("thinking_open"), true);
    generation.insert(QStringLiteral("preformatted"), true);
    // El prompt lleva la conversación entera; el motor salta lo que ya tiene.
    generation.insert(QStringLiteral("reuse_prefix"), true);
    // El cierre del turno lo pone la plantilla en el prompt siguiente.
    generation.insert(QStringLiteral("close_turn"), false);
    // El modelo que tras una llamada abre él mismo la respuesta se corta ahí:
    // la respuesta la pone este cliente.
    if (!parts.tools.isEmpty() && !model.tools.responseOpen.isEmpty())
        generation.insert(QStringLiteral("stop_tokens"), QJsonArray{model.tools.responseOpen});

    const Headers headers = parts.answerPrefix.isEmpty() ? Headers() : messageHeaders(chatTemplate, model);
    prompt->text = text + (headers.any() ? withHeaders(text, parts.answerPrefix, headers, model, startsOpen)
                                         : parts.answerPrefix);
    prompt->generation = generation;
    prompt->startsOpen = startsOpen;
    return true;
}

}
