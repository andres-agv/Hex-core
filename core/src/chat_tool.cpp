#include "hexcore/chat_tool.hpp"

namespace hexcore {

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
    for (const ChatTool* tool : m_active)
        for (const QString& name : tool->names())
            if (partial.contains(name))
                return tool->writing();
    return m_active.isEmpty() ? ToolActivity{} : m_active.first()->writing();
}

}
