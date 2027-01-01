#include "hexcore/chat_tool.hpp"

#include <QJsonDocument>

#include <cmath>

namespace hexcore {
namespace {

QJsonValue ofType(const QJsonValue& given, const QJsonObject& schema) {
    const QString type = schema.value(QLatin1String("type")).toString();
    if (type == QLatin1String("string")) {
        // Un fichero .json escrito como objeto, o una palabra que es un número.
        if (given.isObject())
            return QString::fromUtf8(QJsonDocument(given.toObject()).toJson());
        if (given.isDouble())
            return given.toVariant().toString();
        return given;
    }
    const QJsonValue value = given.isString() ? structuredValue(given.toString()) : given;
    if (type == QLatin1String("array") && value.isArray()) {
        const QJsonObject items = schema.value(QLatin1String("items")).toObject();
        QJsonArray all;
        for (const QJsonValue& one : value.toArray())
            all.append(ofType(one, items));
        return all;
    }
    if (!value.isString())
        return value;
    const QString text = value.toString().trimmed();
    if (type == QLatin1String("integer") || type == QLatin1String("number")) {
        bool ok = false;
        if (const qint64 whole = text.toLongLong(&ok); ok)
            return whole;
        const double number = text.toDouble(&ok);
        return ok && std::isfinite(number) ? QJsonValue(number) : value;
    }
    if (type == QLatin1String("boolean")) {
        if (text.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0)
            return true;
        if (text.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0)
            return false;
    }
    return value;
}

}

ToolCall ChatTool::typed(ToolCall call) const {
    for (const QJsonValue& declaration : declarations()) {
        const QJsonObject function = declaration[QLatin1String("function")].toObject();
        if (function.value(QLatin1String("name")).toString() != call.name)
            continue;
        const QJsonObject fields =
            function.value(QLatin1String("parameters")).toObject().value(QLatin1String("properties")).toObject();
        for (const QString& key : call.arguments.keys())
            call.arguments.insert(key, ofType(call.arguments.value(key), fields.value(key).toObject()));
        break;
    }
    return call;
}

bool ChatTool::handles(const QString& name) const {
    return names().contains(name);
}

QStringList ChatTool::names() const {
    QStringList names;
    for (const QJsonValue& declaration : declarations())
        names.append(declaration[QLatin1String("function")][QLatin1String("name")].toString());
    return names;
}

ToolResult ChatTool::resultFor(const ToolCall& call) {
    ToolResult result;
    result.callId = call.id;
    result.name = call.name;
    return result;
}

ToolResult ChatTool::failure(const ToolCall& call, const QString& why) {
    ToolResult result = resultFor(call);
    result.text = why;
    result.failed = true;
    return result;
}

void ToolBox::setActive(const QList<ChatTool*>& tools) {
    m_active.clear();
    for (ChatTool* tool : std::as_const(m_all))
        if (tools.contains(tool))
            m_active.append(tool);
}

ChatTool* ToolBox::find(const QString& name) const {
    for (ChatTool* tool : m_all)
        if (tool->handles(name))
            return tool;
    return nullptr;
}

QJsonArray ToolBox::declarations() const {
    QJsonArray all;
    for (const ChatTool* tool : m_active)
        for (const QJsonValue& declaration : tool->declarations())
            all.append(declaration);
    return all;
}

QStringList ToolBox::instructions() const {
    QStringList paragraphs;
    for (const ChatTool* tool : m_active)
        for (const QString& rule : tool->rules())
            if (!rule.isEmpty() && !paragraphs.contains(rule))
                paragraphs.append(rule);
    for (const ChatTool* tool : m_active) {
        const QString paragraph = tool->instructions();
        if (!paragraph.isEmpty())
            paragraphs.append(paragraph);
    }
    return paragraphs;
}

QStringList ToolBox::names() const {
    QStringList names;
    for (const ChatTool* tool : m_active)
        names += tool->names();
    return names;
}

ToolActivity ToolBox::writing(const QString& partial) const {
    const ToolCall call = partialToolCall(partial, names());
    for (const ChatTool* tool : m_active)
        if (tool->handles(call.name))
            return tool->preparing(call);
    return {};
}

}
