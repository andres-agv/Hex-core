#include "project_notes.hpp"

#include <QDate>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#include "hexcore/desk.hpp"
#include "hexcore/trash_tool.hpp"

namespace hexcore::detail {

namespace {

const QLatin1String kPlanHeading("## Plan");
// Más arriba que esto no se busca la carpeta del proyecto.
const int kMostUp = 6;

QString fresh(bool spanish) {
    return spanish ? QStringLiteral("# Plan y notas\n\nLo lleva el agente de Hex para seguir donde iba. Puedes cambiarlo.\n")
                   : QStringLiteral("# Plan and notes\n\nHex's agent keeps this to go on where it was. You can change it.\n");
}

// Dónde empieza y acaba un apartado de segundo nivel, con su título; `at` -1 si no está.
struct Part {
    qsizetype at = -1;
    qsizetype end = -1;
};

Part partOf(const QString& text, const QString& titles) {
    const QRegularExpression heading(QStringLiteral("^##[ \\t]+(?:%1)[ \\t]*$").arg(titles),
                                     QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression next(QStringLiteral("^##?[ \\t]"), QRegularExpression::MultilineOption);
    const QRegularExpressionMatch found = heading.match(text);
    if (!found.hasMatch())
        return {};
    const QRegularExpressionMatch after = next.match(text, found.capturedEnd());
    return {found.capturedStart(), after.hasMatch() ? after.capturedStart() : text.size()};
}

Part notesOf(const QString& text) { return partOf(text, QStringLiteral("Notas|Notes")); }

QString endedLine(QString text) {
    while (text.endsWith(QLatin1Char('\n')) || text.endsWith(QLatin1Char(' ')))
        text.chop(1);
    return text.isEmpty() ? text : text + QLatin1Char('\n');
}

}

QString projectFolderOf(const QString& file) {
    const QString own = QFileInfo(file).absolutePath();
    if (own.isEmpty() || !TrashTool::protectedWhy(own).isEmpty() ||
        QDir(own) == QDir(Desk::homeFolder()))   // ahí hay ficheros de muchas conversaciones
        return {};
    QDir folder(own);
    for (int up = 0; up < kMostUp && TrashTool::protectedWhy(folder.absolutePath()).isEmpty(); ++up) {
        if (folder.exists(QString(kNotesFile)) || folder.exists(QStringLiteral(".git")))
            return folder.absolutePath();
        if (!folder.cdUp())
            break;
    }
    return own;
}

QString planText(const QList<PlanTool::Step>& steps, bool spanish) {
    QString out;
    for (const PlanTool::Step& step : steps) {
        const bool done = step.status == QLatin1String("done");
        out += QStringLiteral("- [%1] %2").arg(done ? QStringLiteral("x") : QStringLiteral(" "), step.text);
        if (step.status == QLatin1String("in_progress"))
            out += spanish ? QStringLiteral(" (en curso)") : QStringLiteral(" (in progress)");
        if (step.status == QLatin1String("blocked"))
            out += spanish ? QStringLiteral(" (parado)") : QStringLiteral(" (blocked)");
        if (!step.result.isEmpty())
            out += QStringLiteral(": ") + step.result;
        else if (!done && !step.check.isEmpty())
            out += (spanish ? QStringLiteral(" (comprobar: %1)") : QStringLiteral(" (check: %1)")).arg(step.check);
        out += QLatin1Char('\n');
    }
    return out;
}

QString withPlan(const QString& text, const QString& plan) {
    const QString part = kPlanHeading + QStringLiteral("\n\n") + plan;
    const Part old = partOf(text, QStringLiteral("Plan"));
    if (old.at >= 0) {
        const QString after = text.mid(old.end);
        return text.left(old.at) + part + (after.isEmpty() ? QString() : QLatin1Char('\n') + after);
    }
    // Delante de las notas, si las hay.
    if (const Part notes = notesOf(text); notes.at >= 0)
        return text.left(notes.at) + part + QLatin1Char('\n') + text.mid(notes.at);
    return endedLine(text) + QLatin1Char('\n') + part;
}

QString withNote(const QString& text, const QString& note, bool spanish) {
    // Una nota de varias líneas sigue siendo un punto de la lista.
    const QString line = QStringLiteral("- %1: %2\n")
                             .arg(QDate::currentDate().toString(Qt::ISODate),
                                  QString(note.trimmed()).replace(QLatin1Char('\n'), QStringLiteral("\n  ")));
    const Part notes = notesOf(text);
    if (notes.at < 0)
        return endedLine(text) + (spanish ? QStringLiteral("\n## Notas\n\n") : QStringLiteral("\n## Notes\n\n")) + line;
    const QString after = text.mid(notes.end);
    QString before = endedLine(text.left(notes.end));
    if (!text.mid(notes.at, notes.end - notes.at).trimmed().contains(QLatin1Char('\n')))
        before += QLatin1Char('\n');   // el título solo: una línea en blanco debajo
    return before + line + (after.isEmpty() ? QString() : QLatin1Char('\n') + after);
}

QString shortenedNotes(const QString& text, int maxChars) {
    if (text.size() <= maxChars)
        return text;
    const Part plan = partOf(text, QStringLiteral("Plan"));
    QString head = plan.at >= 0 ? text.mid(plan.at, plan.end - plan.at) : QString();
    if (head.size() > maxChars / 2)
        head = head.left(maxChars / 2) + QStringLiteral("…\n");
    const Part notes = notesOf(text);
    const QString rest = notes.at >= 0 ? text.mid(notes.at, notes.end - notes.at) : QString();
    QString tail = rest.right(qMax(0, maxChars - int(head.size())));
    // Sin empezar a media línea.
    if (tail.size() < rest.size())
        tail = QStringLiteral("[… older notes are only in the file]\n") + tail.mid(tail.indexOf(QLatin1Char('\n')) + 1);
    return head + tail;
}

QString ProjectNotes::folder() const {
    for (const QString& file : m_desk->files())
        if (const QString folder = projectFolderOf(file); !folder.isEmpty())
            return folder;
    return {};
}

QString ProjectNotes::path() const {
    for (const QString& file : m_desk->files())
        if (QFileInfo(file).fileName() == kNotesFile)
            return file;
    const QString project = folder();
    const QString there = project.isEmpty() ? QString() : QDir(project).filePath(QString(kNotesFile));
    return !there.isEmpty() && QFileInfo(there).isFile() ? there : QString();
}

void ProjectNotes::open() {
    if (const QString there = path(); !there.isEmpty())
        m_desk->add(there);
}

QString ProjectNotes::text() const {
    QString text, why;
    return read(&text, &why) ? text : QString();
}

// false si hay fichero y no se puede leer: no se escribe encima de lo que no se ha visto.
bool ProjectNotes::read(QString* text, QString* why) const {
    const QString there = path();
    return there.isEmpty() || !QFileInfo::exists(there) || m_desk->read(there, text, why);
}

bool ProjectNotes::savePlan(const QList<PlanTool::Step>& steps, const QString& project, bool spanish, QString* why) {
    QString now;
    if (!read(&now, why))
        return false;
    return put(withPlan(now.isEmpty() ? fresh(spanish) : now, planText(steps, spanish)), project, why);
}

bool ProjectNotes::addNote(const QString& note, const QString& project, bool spanish, QString* why) {
    QString now;
    if (!read(&now, why))
        return false;
    return put(withNote(now.isEmpty() ? fresh(spanish) : now, note, spanish), project, why);
}

bool ProjectNotes::put(const QString& text, const QString& project, QString* why) {
    QString target = path();
    if (target.isEmpty()) {
        const QString own = folder();
        target = own.isEmpty() ? Desk::projectHome(project) + QLatin1Char('/') + kNotesFile
                               : QDir(own).filePath(QString(kNotesFile));
    }
    const bool saved = m_desk->put(target, text, !m_kept, why);
    m_kept = m_kept || saved;
    return saved;
}

}
