#include "hexcore/program_closer.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QVariantMap>

namespace hexcore {

namespace {

// Más de una vez, la persona ya no lee la lista. godot-ai abierto desde seis
// sesiones eran 21 procesos (2026-12-12).
const int kMaxPrograms = 40;

QString native(const QString& path) {
    return QDir::toNativeSeparators(path);
}

// Los números de proceso: una lista (de números o de textos) o un texto con
// ellos separados por comas o espacios.
QList<qint64> pidsOf(const QJsonValue& given) {
    QList<qint64> pids;
    const auto add = [&](const QString& text) {
        static const QRegularExpression number(QStringLiteral("\\d+"));
        for (auto it = number.globalMatch(text); it.hasNext();)
            pids.append(it.next().captured().toLongLong());
    };
    if (given.isArray()) {
        for (const QJsonValue& value : given.toArray())
            value.isDouble() ? pids.append(qint64(value.toDouble())) : add(value.toString());
    } else if (given.isDouble()) {
        pids.append(qint64(given.toDouble()));
    } else {
        add(given.toString());
    }
    pids.removeAll(0);
    return pids;
}

// Para comparar un nombre con un ejecutable: sin tildes, en minúsculas y solo
// letras y números. «Rust Desk» y «RustDesk.exe» quedan los dos «rustdesk».
QString squeezed(const QString& text) {
    QString out;
    for (const QChar c : text.normalized(QString::NormalizationForm_KD))
        if (c.isLetterOrNumber())
            out += c.toLower();
    return out;
}

// Los que se llaman así: los de ese ejecutable y, si no hay ninguno, los que
// lo llevan dentro («word» es WINWORD.EXE) o cuyo nombre va dentro de lo
// pedido («google chrome» es chrome.exe). La persona ve la lista antes.
QList<RunningProgram> programsCalled(const QList<RunningProgram>& running, const QString& asked) {
    const QString wanted = squeezed(asked);
    QList<RunningProgram> same, near;
    if (wanted.isEmpty())
        return same;
    for (const RunningProgram& program : running) {
        const QString name = squeezed(QFileInfo(program.name).completeBaseName());
        if (name.isEmpty())
            continue;
        if (name == wanted)
            same.append(program);
        else if ((wanted.size() >= 3 && name.contains(wanted)) || (name.size() >= 4 && wanted.contains(name)))
            near.append(program);
    }
    return same.isEmpty() ? near : same;
}

}

ProgramCloser::ProgramCloser(QObject* parent) : ConfirmedTool(parent) {
    m_finder = programsUsing;
    m_lister = runningPrograms;
    // Entre la pregunta y el sí pueden pasar minutos, y el número de un proceso
    // se reutiliza: se mira otra vez qué hay ahora con ese número. Si ya es
    // otro programa (u otro arranque del mismo), o es de los que no se cierran
    // nunca, no se toca.
    m_closer = [](const RunningProgram& program, QString* why) {
        RunningProgram now;
        if (!runningProgram(program.pid, &now))
            return true;
        if (!sameProgram(program, now)) {
            *why = QStringLiteral("that process number now belongs to another program, so it was left alone");
            return false;
        }
        const QString refusal = closeRefusal(now);
        if (!refusal.isEmpty()) {
            *why = refusal + QStringLiteral(", so it was left alone");
            return false;
        }
        return closeProgram(program, why);
    };
}

ToolInfo ProgramCloser::info() const {
    return {QStringLiteral("close_programs"), tr("Close programs"),
            tr("Closes the programs you ask for by name, and the ones that keep a file open when that stops it "
               "from being deleted or moved. It shows you which programs first and closes nothing until you accept."),
            true, QStringLiteral("open_programs"), QStringLiteral("power")};
}

QJsonArray ProgramCloser::declarations() const {
    const QJsonObject properties{
        {QStringLiteral("path"),
         QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                     {QStringLiteral("description"),
                      QStringLiteral("A full path of a file or folder: the programs that have it, or something "
                                     "inside it, open are closed.")}}},
        {QStringLiteral("pids"),
         QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                     {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}},
                     {QStringLiteral("description"),
                      QStringLiteral("Process ids (pid) that a tool reported, instead of a path.")}}},
        {QStringLiteral("name"),
         QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                     {QStringLiteral("description"),
                      QStringLiteral("The name of a program to close, as the person calls it (\"RustDesk\", "
                                     "\"Chrome\"), instead of a path or pids.")}}}};
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{{QStringLiteral("name"), QStringLiteral("close_programs")},
                     {QStringLiteral("description"),
                      QStringLiteral("Closes programs: the ones the person names, or the ones that keep files "
                                     "open so that those files can be deleted or moved. Give name, path or pids. When you call it, the app asks the person for "
                                     "permission and tells you whether they gave it: call it directly, without "
                                     "asking them yourself first.")},
                     {QStringLiteral("parameters"),
                      QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                  {QStringLiteral("properties"), properties},
                                  {QStringLiteral("required"), QJsonArray{}}}}}}}};
}

QString ProgramCloser::instructions() const {
    return QStringLiteral(
        "You can close programs with close_programs. Use it when the person asks you to close a program (give "
        "its name), or when a tool reported that something the person wants deleted or moved is in use by "
        "programs and the person wants it done; never on your own for anything else. For files in use, give "
        "the same path, or the pids the tool reported. The person sees the list and decides; anything unsaved in those programs is lost. If "
        "they allow it for something in use, try the deletion or move again afterwards.\n");
}

ToolActivity ProgramCloser::writing() const {
    return {tr("Looking for the programs that use it…"), QStringLiteral("disk")};
}

ToolActivity ProgramCloser::running(const ToolCall&) const {
    return writing();
}

ToolActivity ProgramCloser::afterwards() const {
    return {tr("Looking at the result…"), QStringLiteral("disk")};
}

QString ProgramCloser::unavailable() const {
    return QStringLiteral("Error: programs cannot be closed in this conversation: the person has not turned that "
                          "on. Tell them which programs to close.");
}

bool ProgramCloser::prepare(const ToolCall& call, const Work&, ToolPermission* ask, QString* error) {
    m_asked.clear();
    m_byName = false;
    const QString path = QDir::cleanPath(QDir::fromNativeSeparators(
        call.arguments.value(QLatin1String("path")).toString().trimmed()));
    const QList<qint64> pids = pidsOf(call.arguments.value(QLatin1String("pids")));
    QList<RunningProgram> found;
    QStringList notes;
    if (!pids.isEmpty()) {
        for (const qint64 pid : pids) {
            RunningProgram program;
            if (runningProgram(pid, &program))
                found.append(program);
            else
                notes.append(QStringLiteral("pid %1: it is not running").arg(pid));
        }
    } else if (!path.isEmpty() && path != QLatin1String(".")) {
        const QFileInfo info(path);
        if (!info.isAbsolute() || !info.exists()) {
            *error = QStringLiteral("Error: %1 is not a full path that exists. Give the same path the other tool "
                                    "reported, or the pids.").arg(native(path));
            return false;
        }
        found = m_finder({path});
        if (found.isEmpty()) {
            *error = QStringLiteral("No program has %1, or anything inside it, open now: try again what failed. If "
                                    "it fails again, it is protected (read-only, or it needs administrator "
                                    "rights), not in use.").arg(native(path));
            return false;
        }
    } else if (const QString asked = call.arguments.value(QLatin1String("name")).toString().trimmed();
               !asked.isEmpty()) {
        found = programsCalled(m_lister(), asked);
        m_byName = true;
        if (found.isEmpty()) {
            *error = QStringLiteral("No running program is called «%1»: it may be closed already. Tell the person; "
                                    "if they see it open, ask how it is called.").arg(asked);
            return false;
        }
    } else {
        *error = QStringLiteral("Error: give name (the program to close), path (the file or folder that is in "
                                "use) or pids.");
        return false;
    }
    int over = 0;
    for (const RunningProgram& program : std::as_const(found)) {
        const QString why = closeRefusal(program);
        if (!why.isEmpty())
            notes.append(QStringLiteral("%1 (pid %2): %3, so it is not closed").arg(program.name).arg(program.pid).arg(why));
        else if (m_asked.size() < kMaxPrograms)
            m_asked.append(program);
        else
            ++over;
    }
    if (over > 0)
        notes.append(QStringLiteral("%1 more programs use it and were not included this time: call again afterwards "
                                    "for them").arg(over));
    if (m_asked.isEmpty()) {
        *error = QStringLiteral("Nothing to close:\n%1\nTell the person.").arg(notes.join(QLatin1Char('\n')));
        return false;
    }
    for (const RunningProgram& program : std::as_const(m_asked))
        ask->items.append(QVariantMap{{QStringLiteral("path"), program.path.isEmpty() ? program.name : native(program.path)},
                                      {QStringLiteral("size"), tr("process %1").arg(program.pid)},
                                      {QStringLiteral("folder"), false},
                                      {QStringLiteral("files"), 0}});
    ask->permanent = true;
    ask->title = m_asked.size() == 1 ? tr("Close this program?") : tr("Close these programs?");
    ask->text = tr("The agent wants to close them so it can carry on. Anything not saved in them is lost.");
    ask->accept = m_asked.size() == 1 ? tr("Close it") : tr("Close them");
    ask->decline = tr("Do not close anything");
    m_notes = notes;
    return true;
}

QString ProgramCloser::perform(const ToolCall&, const Work& work, bool* failed) {
    work.say(tr("Closing programs…"));
    QStringList closed, open;
    for (const RunningProgram& program : std::as_const(m_asked)) {
        QString why;
        if (m_closer(program, &why))
            closed.append(QStringLiteral("%1 (pid %2)").arg(program.name).arg(program.pid));
        else
            open.append(QStringLiteral("%1 (pid %2): %3").arg(program.name).arg(program.pid).arg(why));
    }
    *failed = closed.isEmpty();
    QString text;
    if (!closed.isEmpty())
        text += QStringLiteral("Closed (%1): %2.%3\n")
                    .arg(closed.size())
                    .arg(closed.join(QStringLiteral(", ")), m_byName ? QString() : QStringLiteral(" Now try again what was in use."));
    if (!open.isEmpty())
        text += QStringLiteral("Could not be closed (%1):\n%2\n").arg(open.size()).arg(open.join(QLatin1Char('\n')));
    if (!m_notes.isEmpty())
        text += QStringLiteral("Left alone:\n%1\n").arg(m_notes.join(QLatin1Char('\n')));
    return text.trimmed();
}

}
