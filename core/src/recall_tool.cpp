#include "recall_tool.hpp"

#include "hexcore/memory/memory_hooks.hpp"
#include "hexcore/memory/recall.hpp"

namespace hexcore::detail {

namespace {

QJsonObject text(const QString& description) {
    return {{QStringLiteral("type"), QStringLiteral("string")}, {QStringLiteral("description"), description}};
}

// A veces las da en una lista.
QString wordsFrom(const QJsonValue& value) {
    QStringList out{value.toString()};
    for (const QJsonValue& word : value.toArray())
        out.append(word.toString());
    return out.join(QLatin1Char(' ')).trimmed();
}

}

QJsonArray RecallTool::declarations() const {
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{
             {QStringLiteral("name"), QStringLiteral("recall")},
             {QStringLiteral("description"),
              QStringLiteral("Searches what was said in earlier conversations with this person.")},
             {QStringLiteral("parameters"),
              QJsonObject{
                  {QStringLiteral("type"), QStringLiteral("object")},
                  {QStringLiteral("properties"),
                   QJsonObject{
                       {QStringLiteral("query"),
                        text(QStringLiteral("One to five words that were surely written then, in the person's language: "
                                            "names and things, not the whole question."))},
                       {QStringLiteral("other_words"),
                        text(QStringLiteral("Only when a first search did not find it. Six new words for the same thing, "
                                            "in the person's language: synonyms, the kind of thing it is, its parts, "
                                            "what is done with it. For \"boat trip\": ferry sailing port island sea "
                                            "ticket."))},
                       {QStringLiteral("from"), text(QStringLiteral("Only from this day on, as YYYY-MM-DD."))},
                       {QStringLiteral("to"), text(QStringLiteral("Only up to this day, included, as YYYY-MM-DD."))}}},
                  {QStringLiteral("required"), QJsonArray{}}}}}}}};
}

QString RecallTool::instructions() const {
    return QStringLiteral(
        "You do not see earlier conversations, but recall searches them. Call it when the person refers to something "
        "you both talked about before and it is not in this conversation or in what you know about them: \"the recipe "
        "you gave me\", \"what did I tell you about the car?\", \"which colour did we choose?\", \"how was I going to do "
        "it?\". Each search makes them wait, so do not call it just in "
        "case, and at most %1 times per message. For \"what did we talk about yesterday?\" give only the dates. If it "
        "finds nothing, say that you do not find it: never guess what was said.\n").arg(kMaxSearches);
}

ToolActivity RecallTool::writing() const {
    return {tr("Searching your earlier conversations…"), QStringLiteral("memory")};
}

ToolActivity RecallTool::running(const ToolCall&) const {
    return writing();
}

ToolActivity RecallTool::afterwards() const {
    return {tr("Reading what you talked about…"), QStringLiteral("memory")};
}

QString RecallTool::unavailable() const {
    return QStringLiteral("Error: the earlier conversations cannot be searched in this message. Tell the person that "
                          "you cannot look; do not guess what was said.");
}

void RecallTool::run(const ToolCall& call, const ToolContext& context) {
    using Outcome = memory::NoteAnswer::Outcome;
    if (!context.memory) {
        emit finished(failure(call, unavailable()));
        return;
    }
    memory::RecallRequest request;
    for (const char* key : {"query", "words", "text", "what"})
        if (request.query.isEmpty())
            request.query = call.arguments.value(QLatin1String(key)).toString().trimmed();
    request.others = wordsFrom(call.arguments.value(QLatin1String("other_words")));
    request.from = call.arguments.value(QLatin1String("from")).toString();
    request.to = call.arguments.value(QLatin1String("to")).toString();
    request.conversation = context.conversation;
    request.room = context.room;
    const QStringList words = memory::recallWords(request.query + QLatin1Char(' ') + request.others);
    QSet<QString> looking(words.cbegin(), words.cend());
    looking.insert(QStringList{request.from, request.to}.join(QLatin1Char('|')));
    memory::NoteAnswer answer;
    if (m_searches >= kMaxSearches) {
        answer = {Outcome::Skipped, QStringLiteral("Not searched: %1 searches per message is the most. Answer now with "
                                                   "what you have, or say that you do not find it.").arg(kMaxSearches)};
    } else if (m_looked.contains(looking) && !words.isEmpty() && !m_repeated) {
        m_repeated = true;
        answer = {Outcome::Skipped, QStringLiteral("Not searched: those are the words you already used. Call recall with "
                                                   "other_words filled in: six words that could have been written "
                                                   "instead.")};
    } else {
        ++m_searches;
        m_looked.unite(looking);
        request.last = m_searches >= kMaxSearches;
        answer = context.memory->recall(request);
    }
    ToolResult result = answer.outcome == Outcome::Failed ? failure(call, answer.text) : resultFor(call);
    result.text = answer.text;
    result.declined = answer.outcome == Outcome::Skipped;
    emit finished(result);
}

}
