#include "hexcore/tool_calls.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <utility>

namespace hexcore {

namespace {

// Cuánto del final de `text` podría ser el principio de `mark`.
qsizetype partialSuffix(QStringView text, const QString& mark) {
    for (qsizetype n = qMin(text.size(), mark.size() - 1); n > 0; --n)
        if (text.endsWith(QStringView(mark).left(n)))
            return n;
    return 0;
}

// Una lista de textos escrita como en Python: ['a', "b"]. MiniCPM5 la escribe
// así a veces en un parámetro (`paths`), y como texto la herramienta veía una
// sola ruta, «no es una ruta completa», y el modelo repetía la llamada. Dentro
// de las comillas, \\ y la comilla con barra delante cuentan como un carácter;
// una barra delante de otra cosa se queda tal cual (C:\Users).
bool pythonStringList(const QString& text, QJsonArray* out) {
    qsizetype at = 1;
    const auto skipSpace = [&] {
        while (at < text.size() && text.at(at).isSpace())
            ++at;
    };
    QJsonArray list;
    skipSpace();
    while (at < text.size() && text.at(at) != QLatin1Char(']')) {
        const QChar quote = text.at(at);
        if (quote != QLatin1Char('\'') && quote != QLatin1Char('"'))
            return false;
        QString item;
        for (++at; at < text.size() && text.at(at) != quote; ++at) {
            if (text.at(at) == QLatin1Char('\\') && at + 1 < text.size() &&
                (text.at(at + 1) == QLatin1Char('\\') || text.at(at + 1) == quote))
                ++at;
            item.append(text.at(at));
        }
        if (at >= text.size())
            return false;
        list.append(item);
        ++at;
        skipSpace();
        if (at < text.size() && text.at(at) == QLatin1Char(',')) {
            ++at;
            skipSpace();
        } else if (at < text.size() && text.at(at) != QLatin1Char(']')) {
            return false;
        }
    }
    if (at != text.size() - 1)
        return false;
    *out = list;
    return true;
}

// Una lista de objetos sencillos cuyos textos llevan comillas sin escapar (un trozo de
// código en el `result` de un paso del plan). Un texto acaba en la comilla que va antes de
// otra clave o del final del objeto.
QJsonArray looseObjects(const QString& text) {
    static const QRegularExpression field(
        QStringLiteral("\"([A-Za-z_]+)\"\\s*:\\s*\"(.*?)\"(?=\\s*(?:,\\s*\"[A-Za-z_]+\"\\s*:|\\}\\s*(?:,\\s*\\{|\\]\\s*$)))"),
        QRegularExpression::DotMatchesEverythingOption);
    QJsonArray all;
    QJsonObject one;
    qsizetype last = 0;
    auto found = field.globalMatch(text);
    while (found.hasNext()) {
        const QRegularExpressionMatch match = found.next();
        if (!one.isEmpty() && QStringView(text).mid(last, match.capturedStart() - last).contains(QLatin1Char('{')))
            all.append(std::exchange(one, {}));
        QString value = match.captured(2);
        value.replace(QLatin1String("\\\""), QLatin1String("\"")).replace(QLatin1String("\\n"), QLatin1String("\n"));
        one.insert(match.captured(1), value.replace(QLatin1String("\\\\"), QLatin1String("\\")));
        last = match.capturedEnd();
    }
    if (!one.isEmpty())
        all.append(one);
    return all;
}

}

QJsonValue structuredValue(const QString& value) {
    const QString trimmed = value.trimmed();
    if (trimmed.startsWith(QLatin1Char('{')) || trimmed.startsWith(QLatin1Char('['))) {
        const QJsonDocument doc = QJsonDocument::fromJson(trimmed.toUtf8());
        if (doc.isObject())
            return doc.object();
        if (doc.isArray())
            return doc.array();
        QJsonArray list;
        if (trimmed.endsWith(QLatin1Char(']')) && pythonStringList(trimmed, &list))
            return list;
        static const QRegularExpression objects(QStringLiteral("^\\[\\s*\\{.*\\}\\s*\\]$"),
                                                QRegularExpression::DotMatchesEverythingOption);
        if (objects.match(trimmed).hasMatch())
            if (list = looseObjects(trimmed); !list.isEmpty())
                return list;
    }
    return value;
}

namespace {

bool validName(const QString& name) {
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z_][A-Za-z0-9_.\\-]{0,63}$"));
    return pattern.match(name).hasMatch();
}

// Los argumentos al estilo de Gemma 4: como JSON, pero con las claves sin
// comillas y las cadenas entre <|"|>.
class GemmaReader {
public:
    explicit GemmaReader(QStringView text) : m_text(text) {}

    bool object(QJsonObject* out) {
        skip();
        if (!eat(u'{'))
            return false;
        skip();
        if (eat(u'}'))
            return true;
        while (true) {
            QString key;
            if (!readKey(&key))
                return false;
            QJsonValue value;
            if (!readValue(&value))
                return false;
            out->insert(key, value);
            skip();
            if (eat(u'}'))
                return true;
            if (!eat(u','))
                return false;
            skip();
        }
    }

    bool atEnd() {
        skip();
        return m_at >= m_text.size();
    }

private:
    static constexpr QStringView kQuote = u"<|\"|>";

    void skip() {
        while (m_at < m_text.size() && m_text.at(m_at).isSpace())
            ++m_at;
    }

    bool eat(char16_t c) {
        if (m_at < m_text.size() && m_text.at(m_at) == QChar(c)) {
            ++m_at;
            return true;
        }
        return false;
    }

    bool quoted(QString* out) {
        if (!m_text.mid(m_at).startsWith(kQuote))
            return false;
        const qsizetype start = m_at + kQuote.size();
        const qsizetype end = m_text.indexOf(kQuote, start);
        if (end < 0)
            return false;
        *out = m_text.mid(start, end - start).toString();
        m_at = end + kQuote.size();
        return true;
    }

    // Una cadena entre comillas normales, con sus escapes de JSON.
    bool jsonString(QString* out) {
        if (m_at >= m_text.size() || m_text.at(m_at) != u'"')
            return false;
        qsizetype end = m_at + 1;
        while (end < m_text.size() && m_text.at(end) != u'"')
            end += m_text.at(end) == u'\\' ? 2 : 1;
        if (end >= m_text.size())
            return false;
        const QJsonDocument doc = QJsonDocument::fromJson(
            (QStringLiteral("[") + m_text.mid(m_at, end + 1 - m_at) + QStringLiteral("]")).toUtf8());
        if (!doc.isArray())
            return false;
        *out = doc.array().first().toString();
        m_at = end + 1;
        return true;
    }

    bool readKey(QString* key) {
        skip();
        if (!quoted(key) && !jsonString(key)) {
            const qsizetype start = m_at;
            while (m_at < m_text.size() && m_text.at(m_at) != u':' && m_text.at(m_at) != u'}' &&
                   m_text.at(m_at) != u',')
                ++m_at;
            *key = m_text.mid(start, m_at - start).trimmed().toString();
        }
        skip();
        return !key->isEmpty() && eat(u':');
    }

    bool readValue(QJsonValue* value) {
        skip();
        if (m_at >= m_text.size())
            return false;
        QString text;
        if (quoted(&text) || jsonString(&text)) {
            *value = text;
            return true;
        }
        // Una cadena que se abre y no se cierra.
        const QChar c = m_text.at(m_at);
        if (c == u'"' || m_text.mid(m_at).startsWith(kQuote))
            return false;
        if (c == u'{') {
            QJsonObject object;
            if (!this->object(&object))
                return false;
            *value = object;
            return true;
        }
        if (c == u'[') {
            ++m_at;
            QJsonArray array;
            skip();
            if (eat(u']')) {
                *value = array;
                return true;
            }
            while (true) {
                QJsonValue item;
                if (!readValue(&item))
                    return false;
                array.append(item);
                skip();
                if (eat(u']'))
                    break;
                if (!eat(u','))
                    return false;
            }
            *value = array;
            return true;
        }
        // Un número, true, false, null o una palabra suelta.
        const qsizetype start = m_at;
        while (m_at < m_text.size() && m_text.at(m_at) != u',' && m_text.at(m_at) != u'}' &&
               m_text.at(m_at) != u']')
            ++m_at;
        const QString bare = m_text.mid(start, m_at - start).trimmed().toString();
        if (bare.isEmpty())
            return false;
        bool number = false;
        const double n = bare.toDouble(&number);
        if (number)
            *value = n;
        else if (bare == QLatin1String("true") || bare == QLatin1String("false"))
            *value = bare == QLatin1String("true");
        else if (bare == QLatin1String("null"))
            *value = QJsonValue::Null;
        else
            *value = bare;
        return true;
    }

    QStringView m_text;
    qsizetype m_at = 0;
};

bool parseGemma(const QString& body, ToolCall* call) {
    QStringView rest = QStringView(body).trimmed();
    if (!rest.startsWith(u"call:"))
        return false;
    rest = rest.mid(5);
    const qsizetype brace = rest.indexOf(u'{');
    if (brace < 0)
        return false;
    const QString name = rest.left(brace).trimmed().toString();
    if (!validName(name))
        return false;
    GemmaReader reader(rest.mid(brace));
    QJsonObject arguments;
    if (!reader.object(&arguments) || !reader.atEnd())
        return false;
    call->name = name;
    call->arguments = arguments;
    return true;
}

bool parseJson(const QString& body, ToolCall* call) {
    const QJsonDocument doc = QJsonDocument::fromJson(body.trimmed().toUtf8());
    if (!doc.isObject())
        return false;
    const QJsonObject object = doc.object();
    const QString name = object.value(QStringLiteral("name")).toString();
    if (!validName(name))
        return false;
    QJsonValue arguments = object.value(QStringLiteral("arguments"));
    if (arguments.isUndefined())
        arguments = object.value(QStringLiteral("parameters"));
    // Hay modelos que dan los argumentos como una cadena con JSON dentro.
    if (arguments.isString()) {
        const QJsonDocument inner = QJsonDocument::fromJson(arguments.toString().toUtf8());
        if (!inner.isObject())
            return false;
        arguments = inner.object();
    }
    if (!arguments.isObject() && !arguments.isUndefined() && !arguments.isNull())
        return false;
    call->name = name;
    call->arguments = arguments.toObject();
    return true;
}

// Los valores van tal cual, como texto: qué es cada uno lo sabe la herramienta
// (`ChatTool::typed`). Un fichero .json que escribe el modelo también empieza por {.
bool parseQwenXml(const QString& body, ToolCall* call) {
    static const QRegularExpression function(
        QStringLiteral("^\\s*<function=([^>\\s]+)>(.*)</function>\\s*$"),
        QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression parameter(
        QStringLiteral("<parameter=([^>\\s]+)>(.*?)</parameter>"), QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpressionMatch match = function.match(body);
    if (!match.hasMatch() || !validName(match.captured(1)))
        return false;
    QJsonObject arguments;
    auto found = parameter.globalMatch(match.captured(2));
    while (found.hasNext()) {
        const QRegularExpressionMatch p = found.next();
        QString value = p.captured(2);
        // La plantilla pone un salto de línea a cada lado del valor.
        if (value.startsWith(QLatin1Char('\n')))
            value.remove(0, 1);
        if (value.endsWith(QLatin1Char('\n')))
            value.chop(1);
        arguments.insert(p.captured(1), value);
    }
    call->name = match.captured(1);
    call->arguments = arguments;
    return true;
}

// MiniCPM5. La marca de apertura es `<function`, así que aquí llega lo que va
// detrás: ` name="nombre"><param name="clave">valor</param>…`. Un valor con <, &
// o saltos de línea viene en <![CDATA[...]]>, y dentro puede haber cualquier
// cosa, también un `</param>`. Los valores, como en las etiquetas de Qwen.
bool parseMiniCpmXml(const QString& body, ToolCall* call) {
    static const QRegularExpression head(QStringLiteral("^\\s+name=\"([^\"]+)\"\\s*>"));
    static const QRegularExpression param(QStringLiteral("\\s*<param\\s+name=\"([^\"]+)\"\\s*>"),
                                          QRegularExpression::NoPatternOption);
    static const QString kOpen = QStringLiteral("<![CDATA["), kClose = QStringLiteral("]]>");
    static const QString kEnd = QStringLiteral("</param>");
    const QRegularExpressionMatch match = head.match(body);
    if (!match.hasMatch() || !validName(match.captured(1)))
        return false;
    QJsonObject arguments;
    qsizetype at = match.capturedEnd();
    while (true) {
        const QRegularExpressionMatch p =
            param.match(body, at, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
        if (!p.hasMatch())
            break;
        at = p.capturedEnd();
        QString value;
        bool literal = false;
        if (QStringView(body).mid(at).startsWith(kOpen)) {
            const qsizetype end = body.indexOf(kClose, at + kOpen.size());
            if (end < 0)
                return false;
            value = body.mid(at + kOpen.size(), end - at - kOpen.size());
            at = end + kClose.size();
            literal = true;
        }
        const qsizetype end = body.indexOf(kEnd, at);
        if (end < 0)
            return false;
        if (!literal)
            value = body.mid(at, end - at);
        else if (!QStringView(body).mid(at, end - at).trimmed().isEmpty())
            return false;
        at = end + kEnd.size();
        arguments.insert(p.captured(1), value);
    }
    // Tras el último parámetro no puede quedar nada.
    if (!QStringView(body).mid(at).trimmed().isEmpty())
        return false;
    call->name = match.captured(1);
    call->arguments = arguments;
    return true;
}

// Muse Glimmer. Los valores van tal cual, sin escapar: un documento puede traer
// escrito `</atem:parameter>`, y solo cierra el que lleva detrás otro parámetro o el
// final de la llamada. Escribe una por mensaje; si pone varias juntas, valen todas.
bool parseAtemXml(const QString& body, QList<ToolCall>* calls) {
    static const QRegularExpression head(QStringLiteral("\\s*<atem:invoke\\s+name=\"([^\"]+)\"\\s*>"));
    static const QRegularExpression param(QStringLiteral("\\s*<atem:parameter\\s+name=\"([^\"]+)\"\\s*>"));
    static const QRegularExpression valueEnd(
        QStringLiteral("</atem:parameter>(?=\\s*(?:<atem:parameter\\s+name=\"|</atem:invoke>))"));
    static const QRegularExpression tail(QStringLiteral("\\s*</atem:invoke>\\s*"));
    qsizetype at = 0;
    const auto next = [&](const QRegularExpression& what) {
        const QRegularExpressionMatch found =
            what.match(body, at, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
        if (found.hasMatch())
            at = found.capturedEnd();
        return found;
    };
    QList<ToolCall> read;
    do {
        const QRegularExpressionMatch name = next(head);
        if (!name.hasMatch() || !validName(name.captured(1)))
            return false;
        ToolCall call;
        call.name = name.captured(1);
        while (true) {
            const QRegularExpressionMatch key = next(param);
            if (!key.hasMatch())
                break;
            const QRegularExpressionMatch end = valueEnd.match(body, at);
            if (!end.hasMatch())
                return false;
            call.arguments.insert(key.captured(1), body.mid(at, end.capturedStart() - at));
            at = end.capturedEnd();
        }
        if (!next(tail).hasMatch())
            return false;
        read.append(call);
    } while (at < body.size());
    *calls = read;
    return true;
}

// Lo que hay entre las marcas de una llamada. Solo en `atem_xml` pueden ser varias.
bool parseCalls(const QString& body, const QString& syntax, QList<ToolCall>* calls) {
    if (syntax == QLatin1String("atem_xml"))
        return parseAtemXml(body, calls);
    ToolCall call;
    if (!parseToolCall(body, syntax, &call))
        return false;
    *calls = {call};
    return true;
}

}

bool ToolFormat::usable() const {
    return (syntax == QLatin1String("gemma4") || syntax == QLatin1String("json") ||
            syntax == QLatin1String("qwen_xml") || syntax == QLatin1String("minicpm_xml") ||
            syntax == QLatin1String("atem_xml")) &&
           !callOpen.isEmpty() && !callClose.isEmpty();
}

ToolFormat ToolFormat::fromAnnouncement(const QJsonValue& tools) {
    ToolFormat format;
    const QJsonObject object = tools.toObject();
    format.syntax = object.value(QStringLiteral("syntax")).toString();
    const QJsonObject call = object.value(QStringLiteral("call")).toObject();
    format.callOpen = call.value(QStringLiteral("open")).toString();
    format.callClose = call.value(QStringLiteral("close")).toString();
    const QJsonObject response = object.value(QStringLiteral("response")).toObject();
    format.responseOpen = response.value(QStringLiteral("open")).toString();
    format.responseClose = response.value(QStringLiteral("close")).toString();
    return format;
}

bool parseToolCall(const QString& body, const QString& syntax, ToolCall* call) {
    ToolCall parsed;
    bool ok = false;
    if (syntax == QLatin1String("gemma4"))
        ok = parseGemma(body, &parsed);
    else if (syntax == QLatin1String("json"))
        ok = parseJson(body, &parsed);
    else if (syntax == QLatin1String("qwen_xml"))
        ok = parseQwenXml(body, &parsed);
    else if (syntax == QLatin1String("minicpm_xml"))
        ok = parseMiniCpmXml(body, &parsed);
    else if (syntax == QLatin1String("atem_xml")) {
        QList<ToolCall> calls;
        ok = parseAtemXml(body, &calls) && calls.size() == 1;
        if (ok)
            parsed = calls.first();
    }
    if (ok)
        *call = parsed;
    return ok;
}

ToolCall partialToolCall(const QString& text, const QStringList& names) {
    // Lo que nombra va delante; lo que sigue puede ser un documento entero.
    const QString head = text.left(3000);
    ToolCall call;
    qsizetype first = -1;
    for (const QString& name : names) {
        const qsizetype at = head.indexOf(name);
        // «desk_read» y no «read»: el más largo de los que empiezan antes.
        if (at >= 0 && (first < 0 || at < first || (at == first && name.size() > call.name.size()))) {
            first = at;
            call.name = name;
        }
    }
    if (first < 0)
        return {};
    const QString rest = head.mid(first + call.name.size());
    for (const char* key : {"name", "file", "path", "query", "url", "zip", "search"}) {
        const QString k = QLatin1String(key);
        const QRegularExpression value(
            QStringLiteral("\"%1\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\""      // JSON
                           "|<parameter=%1>\\s*([^<\\n]+?)\\s*</parameter>"            // Qwen
                           "|<param\\s+name=\"%1\"\\s*>(?:<!\\[CDATA\\[)?([^<\\]\\n]+)(?:\\]\\]>)?</param>"  // MiniCPM
                           "|<atem:parameter\\s+name=\"%1\"\\s*>([^<\\n]+)</atem:parameter>"  // Glimmer
                           "|[{,]\\s*%1:<\\|\"\\|>([^\\n]*?)<\\|\"\\|>").arg(k));                              // Gemma
        const QRegularExpressionMatch found = value.match(rest);
        if (!found.hasMatch())
            continue;
        QString said = found.captured(found.lastCapturedIndex());
        said.replace(QLatin1String("\\\\"), QLatin1String("\\"));
        if (said.size() <= 200)
            call.arguments.insert(k, said);
    }
    return call;
}

QString defuseMarks(QString text, const QStringList& marks) {
    text.replace(QStringLiteral("<|"), QStringLiteral("< |"));
    text.replace(QStringLiteral("|>"), QStringLiteral("| >"));
    for (const QString& mark : marks)
        if (mark.size() > 1)
            text.replace(mark, mark.left(1) + QLatin1Char(' ') + mark.mid(1));
    return text;
}

namespace {

// Dónde se cierra la llamada que empieza en `rest`. En MiniCPM5 un valor entre
// <![CDATA[ y ]]> puede traer escrito el propio cierre: ese no cuenta. En Glimmer, el
// de verdad es el que va tras el final de una llamada.
qsizetype closeOf(QStringView rest, const ToolFormat& format) {
    if (format.syntax == QLatin1String("atem_xml")) {
        const qsizetype first = rest.indexOf(format.callClose);
        for (qsizetype close = first; close >= 0; close = rest.indexOf(format.callClose, close + 1))
            if (rest.left(close).trimmed().endsWith(u"</atem:invoke>"))
                return close;
        return first;
    }
    if (format.syntax != QLatin1String("minicpm_xml"))
        return rest.indexOf(format.callClose);
    qsizetype from = 0;
    while (true) {
        const qsizetype close = rest.indexOf(format.callClose, from);
        const qsizetype literal = rest.indexOf(u"<![CDATA[", from);
        if (close < 0 || literal < 0 || close < literal)
            return close;
        const qsizetype end = rest.indexOf(u"]]>", literal);
        if (end < 0)
            return -1;
        from = end + 3;
    }
}

}

qsizetype toolCallEnd(QStringView text, const ToolFormat& format) {
    const QStringView rest = text.mid(format.callOpen.size());
    qsizetype close = closeOf(rest, format);
    // Uno que está escrito dentro de un valor, en una llamada a medias.
    if (close >= 0 && format.syntax == QLatin1String("atem_xml") && !rest.left(close).trimmed().endsWith(u"</atem:invoke>"))
        close = -1;
    return close < 0 ? -1 : format.callOpen.size() + close + format.callClose.size();
}

ToolCallScan scanToolCalls(const QString& text, const ToolFormat& format, bool final) {
    ToolCallScan out;
    if (!format.usable()) {
        out.text = text;
        return out;
    }
    QString source = text;
    if (!format.responseOpen.isEmpty())
        source.remove(format.responseOpen);
    QStringView rest(source);
    while (true) {
        const qsizetype open = rest.indexOf(format.callOpen);
        if (open < 0) {
            const qsizetype held = final ? 0 : partialSuffix(rest, format.callOpen);
            out.text += rest.left(rest.size() - held);
            break;
        }
        out.text += rest.left(open);
        rest = rest.mid(open + format.callOpen.size());
        const qsizetype close = closeOf(rest, format);
        if (close < 0) {
            // Una llamada sin cerrar. Si el texto ya no sigue y se entiende entera,
            // vale (hay modelos que acaban el turno sin escribir el cierre).
            QList<ToolCall> calls;
            if (!final)
                out.open = true;
            else if (parseCalls(rest.toString(), format.syntax, &calls))
                out.calls += calls;
            else
                ++out.unreadable;
            break;
        }
        QList<ToolCall> calls;
        if (parseCalls(rest.left(close).toString(), format.syntax, &calls))
            out.calls += calls;
        else
            ++out.unreadable;
        rest = rest.mid(close + format.callClose.size());
    }
    return out;
}

}
