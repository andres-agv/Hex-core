#include "hexcore/agent_toolset.hpp"

#include <QJsonArray>

#include "hexcore/agent_profile.hpp"

namespace hexcore {

QVariantList AgentToolset::catalog() const {
    QVariantList catalog;
    for (const ChatTool* tool : m_tools) {
        const ToolInfo info = tool->info();
        catalog.append(QVariantMap{{QStringLiteral("id"), info.id},
                                   {QStringLiteral("title"), info.title},
                                   {QStringLiteral("summary"), info.summary},
                                   {QStringLiteral("changes"), info.changes},
                                   {QStringLiteral("within"), info.within},
                                   {QStringLiteral("icon"), info.icon}});
    }
    return catalog;
}

ChatTool* AgentToolset::find(const QString& id) const {
    for (ChatTool* tool : m_tools)
        if (tool->info().id == id)
            return tool;
    return nullptr;
}

bool AgentToolset::add(ChatTool* tool) {
    if (!tool || tool->info().id.isEmpty() || find(tool->info().id))
        return false;
    m_tools.append(tool);
    emit catalogChanged();
    return true;
}

bool AgentToolset::remove(ChatTool* tool) {
    if (!m_tools.removeOne(tool))
        return false;
    if (m_asker == tool)
        clearPermission();
    // Sin ella, lo elegido se queda en lo que sigue existiendo.
    QStringList left;
    for (const ChatTool* other : std::as_const(m_tools))
        if (m_chosen.contains(other->info().id))
            left.append(other->info().id);
    if (left != m_chosen) {
        m_chosen = left;
        emit chosenChanged();
    }
    emit catalogChanged();
    return true;
}

void AgentToolset::setChosen(const QStringList& ids) {
    QStringList chosen;
    for (const ChatTool* tool : std::as_const(m_tools)) {
        const ToolInfo info = tool->info();
        if (ids.contains(info.id) && (info.within.isEmpty() || ids.contains(info.within)))
            chosen.append(info.id);
    }
    if (chosen == m_chosen)
        return;
    m_chosen = chosen;
    emit chosenChanged();
}

void AgentToolset::chooseReadOnly() {
    QStringList ids;
    for (const ChatTool* tool : std::as_const(m_tools))
        if (!tool->info().changes)
            ids.append(tool->info().id);
    setChosen(ids);
}

QList<ChatTool*> AgentToolset::allowed(const AgentProfile& profile) const {
    QList<ChatTool*> tools;
    for (ChatTool* tool : m_tools) {
        const ToolInfo info = tool->info();
        if (m_chosen.contains(info.id) && profile.allows(info.id, info.within))
            tools.append(tool);
    }
    return tools;
}

void AgentToolset::ask(ChatTool* tool, const ToolPermission& asked) {
    m_asker = tool;
    m_permission = {{QStringLiteral("tool"), tool->info().id},
                    {QStringLiteral("serial"), ++m_serial},
                    {QStringLiteral("title"), asked.title.isEmpty() ? tool->info().title : asked.title},
                    {QStringLiteral("text"), asked.text},
                    {QStringLiteral("accept"), asked.accept},
                    {QStringLiteral("decline"), asked.decline},
                    {QStringLiteral("items"), asked.items},
                    {QStringLiteral("total"), asked.total},
                    {QStringLiteral("permanent"), asked.permanent}};
    emit permissionChanged();
}

ChatTool* AgentToolset::answer(bool allowed, QJsonObject* record) {
    if (!m_asker)
        return nullptr;
    ChatTool* tool = m_asker;
    const QVariantList items = m_permission.value(QStringLiteral("items")).toList();
    QJsonArray paths;
    for (qsizetype i = 0; i < items.size() && i < 20; ++i)
        paths.append(items.at(i).toMap().value(QStringLiteral("path")).toString());
    *record = QJsonObject{
        {QStringLiteral("allowed"), allowed},
        {QStringLiteral("choice"), m_permission.value(allowed ? QStringLiteral("accept") : QStringLiteral("decline"))
                                       .toString()},
        {QStringLiteral("paths"), paths},
        {QStringLiteral("count"), int(items.size())},
        {QStringLiteral("total"), m_permission.value(QStringLiteral("total")).toString()},
        {QStringLiteral("permanent"), m_permission.value(QStringLiteral("permanent")).toBool()}};
    clearPermission();
    return tool;
}

void AgentToolset::clearPermission() {
    if (!m_asker && m_permission.isEmpty())
        return;
    m_asker = nullptr;
    m_permission.clear();
    emit permissionChanged();
}

}
