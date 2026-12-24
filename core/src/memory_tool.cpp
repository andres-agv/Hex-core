#include "memory_tool.hpp"

#include "hexcore/memory/memory_hooks.hpp"

namespace hexcore::detail {

namespace {

const QLatin1String kRemember("remember");
const QLatin1String kCorrect("correct");
const QLatin1String kForget("forget");

QJsonObject text(const QString& description, const QStringList& options = {}) {
    QJsonObject field{{QStringLiteral("type"), QStringLiteral("string")},
                      {QStringLiteral("description"), description}};
    if (!options.isEmpty())
        field.insert(QStringLiteral("enum"), QJsonArray::fromStringList(options));
    return field;
}

QJsonObject function(const QString& name, const QString& description, const QJsonObject& properties,
                     const QStringList& required) {
    return {{QStringLiteral("type"), QStringLiteral("function")},
            {QStringLiteral("function"),
             QJsonObject{{QStringLiteral("name"), name},
                         {QStringLiteral("description"), description},
                         {QStringLiteral("parameters"),
                          QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                      {QStringLiteral("properties"), properties},
                                      {QStringLiteral("required"), QJsonArray::fromStringList(required)}}}}}};
}

// La primera clave con algo: no todos los modelos la llaman igual.
QString firstOf(const QJsonObject& arguments, std::initializer_list<const char*> keys) {
    for (const char* key : keys)
        if (const QString value = arguments.value(QLatin1String(key)).toString().trimmed(); !value.isEmpty())
            return value;
    return {};
}

}

QJsonArray MemoryTool::declarations() const {
    return {
        function(kRemember,
                 QStringLiteral("Keeps one lasting fact about the person in their profile. In later conversations you "
                                "see who they are from the start, and the rest when they bring it up."),
                 {{QStringLiteral("quote"),
                   text(QStringLiteral("Their own words, copied from their last message, not translated: only the part "
                                       "that states the fact, with its \"not\" if it has one. Fix spelling mistakes "
                                       "and typos, and change nothing else."))},
                  {QStringLiteral("section"),
                   text(QStringLiteral("about: who they are (name, family, pets, home, work, studies, health). "
                                       "habits: what they usually do and how they want things done. likes and "
                                       "dislikes: their tastes."),
                        {QStringLiteral("about"), QStringLiteral("habits"), QStringLiteral("likes"),
                         QStringLiteral("dislikes")})},
                  {QStringLiteral("importance"),
                   text(QStringLiteral("important: not knowing it could harm or upset them (health, allergies, family, "
                                       "how they want to be treated). normal: everything else."),
                        {QStringLiteral("important"), QStringLiteral("normal")})},
                  {QStringLiteral("replaces"),
                   text(QStringLiteral("Only if it changes something in the profile: that old sentence, copied "
                                       "exactly."))}},
                 {QStringLiteral("quote"), QStringLiteral("section"), QStringLiteral("importance")}),
        function(kCorrect,
                 QStringLiteral("Fixes the spelling of one sentence of the person's profile, when they ask for it or "
                                "point out the mistake."),
                 {{QStringLiteral("sentence"),
                   text(QStringLiteral("The whole sentence, well written: the same words, in the same order."))}},
                 {QStringLiteral("sentence")}),
        function(kForget,
                 QStringLiteral("Deletes one sentence from the person's profile, when they ask for it or say that it "
                                "no longer holds. It cannot be undone."),
                 {{QStringLiteral("what"), text(QStringLiteral("The sentence, copied exactly from the profile."))}},
                 {QStringLiteral("what")})};
}

QString MemoryTool::instructions() const {
    return QStringLiteral(
        "You keep a profile of the person: who they are, their habits, what they like and what they do not. When "
        "their message says something about themselves or their family that will still be true and useful in a few "
        "months, call remember, even if they did not ask. If they ask you to remember something about them, always "
        "call it. First decide whether it is worth it: the profile has little room, so most messages need no call. "
        "Do not keep the task at hand, plans for these days, passing moods, what they are only asking about, what "
        "a document or a page says, what the profile already has, or passwords and numbers of cards or documents. "
        "At most %1 notes per message. When they ask you to forget something from the profile, or say it no longer "
        "holds, call forget; if something new takes its place, call remember with replaces instead. If they say that "
        "something in it is misspelled, call correct. Never say that something was kept, corrected or deleted unless "
        "the tool said so. Afterwards answer what they asked; if they did not "
        "ask you to remember anything, do not mention the note.\n").arg(kMaxNotes);
}

ToolActivity MemoryTool::writing() const {
    return {tr("Updating what it knows about you…"), QStringLiteral("memory")};
}

ToolActivity MemoryTool::running(const ToolCall&) const {
    return writing();
}

ToolActivity MemoryTool::afterwards() const {
    return {tr("Going on with the answer…"), QStringLiteral("memory")};
}

QString MemoryTool::unavailable() const {
    return QStringLiteral("Error: the profile cannot be changed in this message. Do not say that anything was kept "
                          "or deleted.");
}

void MemoryTool::run(const ToolCall& call, const ToolContext& context) {
    using Outcome = memory::NoteAnswer::Outcome;
    if (!context.memory || context.message == 0) {
        emit finished(failure(call, unavailable()));
        return;
    }
    const memory::PersonMessage from{context.userText, context.conversation, context.message};
    memory::NoteAnswer answer;
    if (call.name == kCorrect) {
        answer = context.memory->fixNote(firstOf(call.arguments, {"sentence", "fixed", "quote", "text"}), from);
    } else if (call.name == kForget) {
        answer = context.memory->dropNote(firstOf(call.arguments, {"what", "quote", "sentence", "note"}), from);
    } else if (m_kept >= kMaxNotes) {
        answer = {Outcome::Skipped, QStringLiteral("Not kept: %1 notes per message is the most. Answer the person now.")
                                        .arg(kMaxNotes)};
    } else {
        memory::Note note;
        note.quote = firstOf(call.arguments, {"quote", "sentence", "fact", "text", "note"});
        note.section = memory::sectionFromName(firstOf(call.arguments, {"section", "category"}));
        note.important = firstOf(call.arguments, {"importance", "priority"})
                             .startsWith(QLatin1String("important"), Qt::CaseInsensitive);
        note.replaces = firstOf(call.arguments, {"replaces"});
        answer = context.memory->takeNote(note, from);
        if (answer.outcome == Outcome::Done)
            ++m_kept;
    }
    ToolResult result = answer.outcome == Outcome::Failed ? failure(call, answer.text) : resultFor(call);
    result.text = answer.text;
    result.declined = answer.outcome == Outcome::Skipped;
    emit finished(result);
}

}
