#include "plan_tool.hpp"

namespace hexcore::detail {

namespace {
const QLatin1String kName("update_plan");
// Más pasos y la lista ya no se lee; mejor partirlos.
const int kMaxSteps = 30;
const QStringList kStatuses{QStringLiteral("pending"), QStringLiteral("in_progress"), QStringLiteral("done"),
                            QStringLiteral("blocked")};

QJsonObject param(const char* type, const QString& description) {
    return {{QStringLiteral("type"), QLatin1String(type)}, {QStringLiteral("description"), description}};
}
}

// Los modelos no siempre llaman igual: la lista como texto JSON o con otro
// nombre, un paso como texto suelto o con otra clave, y el estado con otras
// palabras. Se acepta lo que se entiende sin dudas; lo demás, con su error.
namespace {

QJsonArray givenSteps(const QJsonObject& arguments) {
    for (const char* key : {"steps", "plan", "tasks"}) {
        const QJsonValue value = arguments.value(QLatin1String(key));
        if (value.isArray())
            return value.toArray();
        if (value.isString())
            if (const QJsonDocument parsed = QJsonDocument::fromJson(value.toString().toUtf8()); parsed.isArray())
                return parsed.array();
    }
    return {};
}

QString textOf(const QJsonValue& item) {
    if (item.isString())
        return item.toString().simplified();
    const QJsonObject object = item.toObject();
    for (const char* key : {"step", "text", "title", "task", "description", "name"})
        if (const QString text = object.value(QLatin1String(key)).toString().simplified(); !text.isEmpty())
            return text;
    return {};
}

QString statusOf(const QString& given) {
    QString status = given.trimmed().toLower();
    status.replace(QLatin1Char(' '), QLatin1Char('_')).replace(QLatin1Char('-'), QLatin1Char('_'));
    if (status.isEmpty() || status == QLatin1String("todo") || status == QLatin1String("not_started") ||
        status == QLatin1String("waiting"))
        return QStringLiteral("pending");
    if (status == QLatin1String("completed") || status == QLatin1String("complete") ||
        status == QLatin1String("finished") || status == QLatin1String("success"))
        return QStringLiteral("done");
    if (status == QLatin1String("active") || status == QLatin1String("doing") || status == QLatin1String("running") ||
        status == QLatin1String("current") || status == QLatin1String("started"))
        return QStringLiteral("in_progress");
    if (status == QLatin1String("failed") || status == QLatin1String("stuck"))
        return QStringLiteral("blocked");
    return status;
}

}

QList<PlanTool::Step> PlanTool::parse(const QJsonObject& arguments, QString* why) {
    const QJsonArray given = givenSteps(arguments);
    if (given.isEmpty()) {
        *why = QStringLiteral("Error: steps is empty. Give the whole plan: every step, in order.");
        return {};
    }
    if (given.size() > kMaxSteps) {
        *why = QStringLiteral("Error: %1 steps are too many; the limit is %2. Join small steps into bigger ones.")
                   .arg(given.size())
                   .arg(kMaxSteps);
        return {};
    }
    QList<Step> steps;
    for (qsizetype i = 0; i < given.size(); ++i) {
        const QJsonObject item = given.at(i).toObject();
        Step step;
        step.text = textOf(given.at(i));
        step.check = item.value(QLatin1String("check")).toString().simplified();
        step.status = statusOf(item.value(QLatin1String("status")).toString());
        step.result = item.value(QLatin1String("result")).toString().simplified();
        if (step.text.isEmpty()) {
            *why = QStringLiteral("Error: step %1 has no text. Every step needs \"step\", with what it does, next to \"status\" and \"check\"; give "
                                  "the whole plan again with it.").arg(i + 1);
            return {};
        }
        if (!kStatuses.contains(step.status)) {
            *why = QStringLiteral("Error: step %1 has status \"%2\"; it must be pending, in_progress, done or blocked.")
                       .arg(i + 1)
                       .arg(step.status);
            return {};
        }
        // Hecho sin decir qué se comprobó es justo lo que no tiene que pasar.
        if (step.status == QLatin1String("done") && step.result.isEmpty()) {
            *why = QStringLiteral("Error: step %1 (\"%2\") is marked done without result. Check that it worked "
                                  "(exit code, the file is there, the tests passed…) and put what you saw in result; "
                                  "if you have not checked it yet, leave it in_progress and check it now.")
                       .arg(i + 1)
                       .arg(step.text);
            return {};
        }
        if (step.status == QLatin1String("blocked") && step.result.isEmpty()) {
            *why = QStringLiteral("Error: step %1 is blocked without result. Say in result why you cannot go on "
                                  "without the person.")
                       .arg(i + 1);
            return {};
        }
        steps.append(step);
    }
    return steps;
}

void PlanTool::resume(const QJsonArray& rounds) {
    for (const QJsonValue& round : rounds)
        for (const QJsonValue& call : round.toArray()) {
            if (call[QLatin1String("name")].toString() != kName || call[QLatin1String("failed")].toBool())
                continue;
            QString why;
            const ToolCall made = typed({{}, kName, call[QLatin1String("arguments")].toObject()});
            const QList<Step> steps = parse(made.arguments, &why);
            if (!steps.isEmpty())
                m_steps = steps;
        }
}

bool PlanTool::unfinished() const {
    bool open = false;
    for (const Step& step : m_steps) {
        if (step.status == QLatin1String("blocked"))
            return false;
        if (step.status != QLatin1String("done"))
            open = true;
    }
    return open;
}

bool PlanTool::onlyLastLeft() const {
    if (m_steps.isEmpty() || m_steps.last().status == QLatin1String("blocked"))
        return false;
    for (qsizetype i = 0; i + 1 < m_steps.size(); ++i)
        if (m_steps.at(i).status != QLatin1String("done"))
            return false;
    return m_steps.last().status != QLatin1String("done");
}

QVariantMap PlanTool::finishLast(const QString& result) {
    m_steps.last().status = QStringLiteral("done");
    m_steps.last().result = result;
    return card().toVariantMap();
}

QJsonObject PlanTool::card() const {
    QJsonArray shown;
    for (const Step& step : m_steps)
        shown.append(QJsonObject{{QStringLiteral("text"), step.text},
                                 {QStringLiteral("status"), step.status},
                                 {QStringLiteral("result"), step.result}});
    return {{QStringLiteral("kind"), QStringLiteral("plan")}, {QStringLiteral("steps"), shown}};
}

QString PlanTool::remaining() const {
    QStringList lines;
    for (qsizetype i = 0; i < m_steps.size(); ++i)
        if (m_steps.at(i).status != QLatin1String("done"))
            lines.append(QStringLiteral("%1. %2").arg(i + 1).arg(m_steps.at(i).text));
    return lines.join(QLatin1Char('\n'));
}

QJsonArray PlanTool::declarations() const {
    const QJsonObject step{
        {QStringLiteral("type"), QStringLiteral("object")},
        {QStringLiteral("properties"),
         QJsonObject{
             {QStringLiteral("step"), param("string", QStringLiteral("What this step does, short."))},
             {QStringLiteral("check"),
              param("string", QStringLiteral("How you will check that it worked (exit code 0, a file exists, the "
                                             "tests pass, the program answers…)."))},
             {QStringLiteral("status"),
              QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                          {QStringLiteral("enum"), QJsonArray::fromStringList(kStatuses)}}},
             {QStringLiteral("result"),
              param("string", QStringLiteral("For done: what you checked and saw. For blocked: why you cannot go on "
                                             "without the person."))}}},
        {QStringLiteral("required"), QJsonArray{QStringLiteral("step"), QStringLiteral("status")}}};
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{
             {QStringLiteral("name"), kName},
             {QStringLiteral("description"),
              QStringLiteral("Writes or updates the plan of a task with several steps. Give the whole list every "
                             "time, in order, with the status of each step. The person sees it as a checklist.")},
             {QStringLiteral("parameters"),
              QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                          {QStringLiteral("properties"),
                           QJsonObject{{QStringLiteral("steps"),
                                        QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                                    {QStringLiteral("items"), step}}}}},
                          {QStringLiteral("required"), QJsonArray{QStringLiteral("steps")}}}}}}}};
}

QString PlanTool::instructions() const {
    if (m_use == Use::Documents)
        return QStringLiteral(
            "For a task with several steps over the desk files (for example: revise every chapter, keep a name or a "
            "fact consistent across the book, write a new chapter from the notes, reorganise the documentation), "
            "first look at the index and read what you need, then write a plan with update_plan: the steps in order "
            "and, for each, how you will check it (reading the changed part again, a word that no longer appears), "
            "written in the language the person writes in. A single change (one paragraph, one fix) needs no plan. "
            "Keep the step you are on in_progress and do the whole task yourself, step after step, without stopping "
            "to ask whether to go on: the person asked for all of it. Mark a step done only once you have checked "
            "it, and say in result what you saw. Call update_plan again whenever a step starts or ends. If something "
            "is for the person to decide, mark that step blocked with the question and ask them. Answer the person "
            "only when every step is done or blocked: say briefly what changed and where.\n");
    return QStringLiteral(
        "For a task that takes several steps (for example: get a project, see whether this computer can build it, "
        "install what is missing, build it, fix the errors, run its tests and find out how to try it), first look "
        "at what there is, then write a plan with update_plan: the steps in order and, for each, how you will check "
        "that it worked, written in the language the person writes in. Keep the step you are on in_progress. Then "
        "do the whole task yourself, step after step, without stopping to ask whether to go "
        "on: the person asked for all of it. Check every tool result: a command that ended with an error, or a file "
        "that is not where it should be, means the step is not done; read the error, fix its cause and try again, "
        "or try another way. Mark a step done only once you have checked it, and say in result what you saw. Call "
        "update_plan again whenever a step starts or ends, and add steps when you find more work. Before the last "
        "step is done, look again at the whole of what the person asked for, as it is now, not only at your last "
        "command. If you removed, stopped or turned off something, find out what started it or put it there (the "
        "program that opened it, a service, a scheduled task, start-up, the settings of other programs) and deal "
        "with that too, or it will come back. If you changed a file that was already there, keep a copy first, "
        "change only what is needed, and then compare it with the copy: it still opens and nothing else changed. "
        "To see whether a "
        "project can be built, read its README and its build files and check that the tools it needs are installed "
        "(asking each one for its version). Installing something changes the computer: do it with its tool or "
        "command, and the person will be asked. If you cannot go on without the person (they declined something, "
        "or you need something only they can give), mark that step blocked with the reason and tell them. Answer "
        "the person only when every step is done or blocked: say what was done, what you checked and what is "
        "left.\n");
}

ToolActivity PlanTool::writing() const {
    return {tr("Planning the steps…"), QStringLiteral("plan")};
}

ToolActivity PlanTool::running(const ToolCall&) const {
    return {tr("Planning the steps…"), QStringLiteral("plan")};
}

ToolActivity PlanTool::afterwards() const {
    return {tr("Going on with the next step…"), QStringLiteral("plan")};
}

QString PlanTool::unavailable() const {
    return QStringLiteral("Error: update_plan is not available in this message.");
}

void PlanTool::run(const ToolCall& call, const ToolContext&) {
    QString why;
    const QList<Step> steps = parse(call.arguments, &why);
    if (steps.isEmpty()) {
        emit finished(failure(call, why));
        return;
    }
    m_steps = steps;
    QJsonArray shown;
    int done = 0;
    const Step* next = nullptr;
    const Step* blocked = nullptr;
    for (const Step& step : m_steps) {
        shown.append(QJsonObject{{QStringLiteral("text"), step.text},
                                 {QStringLiteral("status"), step.status},
                                 {QStringLiteral("result"), step.result}});
        if (step.status == QLatin1String("done"))
            ++done;
        else if (step.status == QLatin1String("blocked"))
            blocked = blocked ? blocked : &step;
        else if (!next)
            next = &step;
    }
    ToolResult result = resultFor(call);
    result.extra.insert(QStringLiteral("card"), card());
    QString text = QStringLiteral("Plan saved: %1 steps, %2 done.").arg(m_steps.size()).arg(done);
    if (blocked)
        text += QStringLiteral(" A step is blocked (%1): tell the person what you need from them, and what was "
                               "done so far.")
                    .arg(blocked->text);
    else if (next)
        text += QStringLiteral(" Go on now with: %1%2")
                    .arg(next->text,
                         next->check.isEmpty() ? QString() : QStringLiteral(" (check: %1)").arg(next->check));
    else
        text += QStringLiteral(" Every step is done: answer the person now with what was done and what you "
                               "checked.");
    result.text = text;
    emit finished(result);
}

}
