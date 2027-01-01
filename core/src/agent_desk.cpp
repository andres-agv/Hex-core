#include "agent_desk.hpp"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

#include "desk_intake.hpp"
#include "disk_walk.hpp"
#include "hexcore/desk.hpp"
#include "hexcore/file_preview.hpp"
#include "hexcore/trash_tool.hpp"

namespace hexcore::detail {

namespace {

const QLatin1String kAdd("desk_add");
const QLatin1String kNote("save_note");
// Los que se le nombran al modelo.
const int kNamed = 60;
// Lo que ocupa decir las carpetas de un proyecto, o los nombres de una de ellas.
const int kMostMap = 2400;
const int kMostNames = 6000;
// Más larga ya es un documento.
const int kMaxNote = 2000;
// Con más, se le pide que las ordene.
const int kLongNotes = 8000;

QJsonArray declared(const QString& name, const QString& description, const QString& param, const QString& about) {
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{{QStringLiteral("name"), name},
                     {QStringLiteral("description"), description},
                     {QStringLiteral("parameters"),
                      QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                  {QStringLiteral("properties"),
                                   QJsonObject{{param, QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                                                   {QStringLiteral("description"), about}}}}},
                                  {QStringLiteral("required"), QJsonArray{param}}}}}}}};
}

QString given(const ToolCall& call, const char* name) {
    return call.arguments.value(QLatin1String(name)).toString().trimmed();
}

QString cleaned(const QString& path) {
    return path.isEmpty() ? QString() : QDir::cleanPath(QDir::fromNativeSeparators(path));
}

}

// ---- desk_add

ToolInfo DeskAdder::info() const {
    return {QString(kAdd), tr("Put on the desk"), {}, true, {}, QStringLiteral("files")};
}

QJsonArray DeskAdder::declarations() const {
    return declared(QString(kAdd),
                    QStringLiteral("Puts a file or a project folder that is already on this computer on the desk, so that you "
                                   "can change it with desk_edit and the person has it at hand. The app asks the person for "
                                   "permission: call it directly, without asking them first."),
                    QStringLiteral("path"), QStringLiteral("Full path of the file or the folder."));
}

QString DeskAdder::instructions() const {
    return QStringLiteral(
        "When the work is on files that are already on this computer (a project, its code, a document), put them on the "
        "desk first with desk_add: the project's folder, or only the file if it is one. Do it before anything else, also when "
        "the person goes on with something from another day or asks what was left: the plan and notes of that project come "
        "back with it, and a command does not find them. After that you change them with "
        "desk_edit without asking each time. Never put there folders that are not of this work.\n");
}

ToolActivity DeskAdder::writing() const { return {tr("Putting the files on the desk…"), QStringLiteral("document")}; }
ToolActivity DeskAdder::running(const ToolCall&) const { return writing(); }
ToolActivity DeskAdder::afterwards() const { return {tr("Looking at the project…"), QStringLiteral("document")}; }

QString DeskAdder::unavailable() const {
    return QStringLiteral("Error: files cannot be put on the desk in this message.");
}

QString DeskAdder::declined() const {
    return QStringLiteral("Nothing was put on the desk: the person did not allow it. Do not ask again, and do not change "
                          "those files in another way.");
}

bool DeskAdder::prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) {
    m_found.clear();
    m_others = 0;
    m_big = {};
    const QString path = cleaned(given(call, "path"));
    if (const QString why = TrashTool::refusal(path); !why.isEmpty()) {
        *error = QStringLiteral("Error: %1 cannot be put on the desk: %2.").arg(native(path), why);
        return false;
    }
    const QFileInfo info(path);
    qint64 size = 0;
    int count = 0;
    bool runs = false;
    ask->granted = m_inside = granted(path);
    if (info.isDir()) {
        ProjectFiles all = projectFiles(path, work.stop.get());
        if (all.tooMany) {
            *error = QStringLiteral("Error: %1 has too many files to be one project. Give the folder of the project, or the "
                                    "files you need one by one.").arg(native(path));
            return false;
        }
        m_others = all.others;
        const bool fits = all.files.size() <= (ask->granted ? kMaxFromPart : kMaxFromFolder);
        for (const QString& file : std::as_const(all.files)) {
            const QString whole = path + QLatin1Char('/') + file;
            runs = runs || FilePreview::runnable(whole);
            size += QFileInfo(whole).size();
            if (fits || (!ask->granted && !file.contains(QLatin1Char('/')) && m_found.size() < kMaxFromPart))
                m_found.append(whole);
        }
        count = int(all.files.size());
        if (!fits)
            m_big = all;
    } else if (forDesk(info.fileName(), info.size()) || !info.fileName().contains(QLatin1Char('.'))) {
        m_found = {path};
        size = info.size();
        runs = FilePreview::runnable(path);
    }
    if (m_found.isEmpty() && m_big.files.isEmpty()) {
        *error = QStringLiteral("Error: there is nothing to work on in %1: the desk is for text, code, Markdown, PDF, Word and "
                                "Excel files.").arg(native(path));
        return false;
    }
    ask->items.append(QVariantMap{{QStringLiteral("path"), native(path)},
                                  {QStringLiteral("size"), sizeText(size)},
                                  {QStringLiteral("folder"), info.isDir()},
                                  {QStringLiteral("files"), count}});
    ask->title = tr("Put these files on the desk?");
    ask->text = tr("From then on, the agent can change them without asking you each time. The previous version of each "
                   "change is kept, and you can go back to it.");
    if (!m_big.files.isEmpty())
        ask->text += QLatin1Char(' ') + tr("They are too many to put them all there: it will open the ones it needs, without asking again.");
    if (runs)
        ask->text += QLatin1Char(' ') + tr("Some of them are programs or scripts.");
    ask->accept = tr("Put them on the desk");
    ask->decline = tr("Do not put them");
    ask->safe = !runs;
    return true;
}

bool DeskAdder::granted(const QString& path) const {
    // Por su sitio de verdad: un enlace de dentro puede llevar fuera.
    const QString real = QFileInfo(path).canonicalFilePath();
    QMutexLocker lock(&m_lock);
    return !real.isEmpty() && std::any_of(m_open.cbegin(), m_open.cend(), [&](const ProjectFiles& one) {
        const QString root = QFileInfo(one.root).canonicalFilePath();
        if (real == root)
            return true;
        if (!real.startsWith(root + QLatin1Char('/')))
            return false;
        // Lo que no se enseñó al pedir el permiso tampoco entra en él: en `.git` hay
        // programas que se ejecutan solos.
        const QStringList parts = real.mid(root.size() + 1).split(QLatin1Char('/'));
        return std::none_of(parts.cbegin(), parts.cend(), &vendoredFolder);
    });
}

QString DeskAdder::reach(const QString& name) const {
    const QString wanted = cleaned(name);
    if (wanted.isEmpty())
        return {};
    QStringList found;
    {
        QMutexLocker lock(&m_lock);
        if (QFileInfo(wanted).isAbsolute())
            found.append(wanted);
        for (const ProjectFiles& one : m_open) {
            if (!found.isEmpty())
                break;
            if (QFileInfo(one.root + QLatin1Char('/') + wanted).isFile()) {
                found.append(one.root + QLatin1Char('/') + wanted);
                break;
            }
            // Con parte de sus carpetas, o el nombre a secas, si solo hay uno así.
            for (const QString& file : one.files)
                if (file.endsWith(QLatin1Char('/') + wanted, Qt::CaseInsensitive))
                    found.append(one.root + QLatin1Char('/') + file);
        }
    }
    const QFileInfo info(found.size() == 1 ? found.first() : QString());
    return info.isFile() && granted(info.filePath()) && forDesk(info.fileName(), info.size()) &&
                   TrashTool::refusal(info.filePath()).isEmpty() ? info.filePath() : QString();
}

QString DeskAdder::projects() const {
    QMutexLocker lock(&m_lock);
    QString out;
    for (const ProjectFiles& one : m_open)
        out += QStringLiteral("\n[The project in %1 is open: %2 files. Any of them goes on the desk by itself when you give its path "
                              "to desk_read or desk_edit. Its folders: %3]")
                   .arg(native(one.root)).arg(one.files.size()).arg(projectMap(one.files, kMostMap / 2));
    return out;
}

void DeskAdder::forget() {
    QMutexLocker lock(&m_lock);
    m_open.clear();
}

// Ponerlos lo hace la sesión, en su hilo (`AgentDesk::toolDone`), con lo que se le deja.
QString DeskAdder::perform(const ToolCall&, const Work&, bool*) {
    if (!m_big.files.isEmpty()) {
        if (m_inside) {
            // Una parte de un proyecto abierto: lo que hay, por su nombre.
            QString names = m_big.files.join(QStringLiteral(", "));
            if (names.size() > kMostNames)
                names = names.left(names.lastIndexOf(QLatin1Char(','), kMostNames / 2)) +
                        QStringLiteral(", …\nIts folders: ") + projectMap(m_big.files, kMostNames / 2);
            return QStringLiteral("These are the %1 files of %2. None was put on the desk: read the ones you need with desk_read, "
                                  "by their path.\n%3").arg(m_big.files.size()).arg(native(m_big.root), names);
        }
        QMutexLocker lock(&m_lock);
        m_open.append(m_big);
        return QStringLiteral("The project in %1 is open. It has %2 files, too many for the desk, so only the ones at its top are "
                              "on it. Its folders, with how many files each: %3.\nTo read or change any other, give its path in the "
                              "project to desk_read or desk_edit: it goes on the desk by itself. To know where something is, "
                              "look for it with search_in_files in that folder; desk_add with one of the folders lists its files.")
            .arg(native(m_big.root)).arg(m_big.files.size()).arg(projectMap(m_big.files, kMostMap));
    }
    return m_others == 0 ? QString()
                         : QStringLiteral("The other %1 files of the folder (images, programs, dependencies or too many) are not "
                                          "on the desk; they are still in their place.").arg(m_others);
}

void DeskAdder::performed(const ToolCall&, ToolResult* result) {
    result->extra.insert(QStringLiteral("desk"), QJsonArray::fromStringList(m_found));
}

// ---- save_note

QJsonArray NoteTool::declarations() const {
    return declared(QString(kNote),
                    QStringLiteral("Saves a note in HEX.md, the plan and notes file of this project. It is given back to you when "
                                   "the conversation is summarized and in other conversations about the project."),
                    QStringLiteral("note"),
                    QStringLiteral("One thing worth keeping, in one or two sentences, in the person's language."));
}

QString NoteTool::instructions() const {
    return QStringLiteral(
        "This conversation is summarized when it gets long, and then you forget the details. What must not be lost goes in "
        "HEX.md, a file in the project's folder that is on the desk: the app writes there your plan every time you call "
        "update_plan, and you add notes with save_note. Save one as soon as you know it: what the person decided or wants, "
        "the exact command that builds, runs or tests the project, where something important is, what you tried that does "
        "not work and why. Not what the plan already says, nor every step. Never passwords or keys. To correct or remove a "
        "note, use desk_edit on HEX.md.\n");
}

ToolActivity NoteTool::writing() const { return {tr("Saving a note…"), QStringLiteral("document")}; }
ToolActivity NoteTool::running(const ToolCall&) const { return writing(); }
ToolActivity NoteTool::afterwards() const { return {tr("Going on…"), QStringLiteral("document")}; }
QString NoteTool::unavailable() const { return QStringLiteral("Error: notes cannot be saved in this message."); }

void NoteTool::run(const ToolCall& call, const ToolContext&) {
    const QString note = given(call, "note");
    if (note.isEmpty() || note.size() > kMaxNote) {
        emit finished(failure(call, note.isEmpty() ? QStringLiteral("Error: note is empty.")
                                                   : QStringLiteral("Error: the note is too long. Say it in one or two sentences.")));
        return;
    }
    if (const QString why = m_save(note); !why.isEmpty()) {
        emit finished(failure(call, QStringLiteral("Error: the note was not saved: %1.").arg(why)));
        return;
    }
    ToolResult result = resultFor(call);
    result.text = QStringLiteral("Saved in HEX.md. Go on.");
    result.extra.insert(QStringLiteral("made"), true);
    emit finished(result);
}

// ---- La mesa del agente

AgentDesk::AgentDesk(Desk* desk, const PlanTool* plan, About about, QObject* parent)
    : QObject(parent), m_desk(desk), m_plan(plan), m_about(std::move(about)), m_notes(desk) {
    m_adder = new DeskAdder(parent);
    m_noter = new NoteTool([this](const QString& note) {
        QString why;
        const bool known = m_notes.text() == m_known;
        if (!m_notes.addNote(note, m_about.project(), m_about.spanish(), &why))
            return why;
        if (known)
            m_known = m_notes.text();
        return QString();
    }, parent);
}

void AgentDesk::clear() {
    m_planChanged = false;
    m_adder->forget();
    m_known.clear();
}

void AgentDesk::newMessage() {
    m_notes.newMessage();
    m_notes.open();
}

QString AgentDesk::folder() const {
    const QString project = m_notes.folder();
    return !project.isEmpty() || m_desk->isEmpty() ? project : QFileInfo(m_desk->files().first()).absolutePath();
}

void AgentDesk::toolDone(ToolResult* result) {
    const QJsonArray left = result->extra.take(QStringLiteral("desk")).toArray();
    // Un comando puede haber cambiado, movido o borrado cualquiera.
    m_desk->refresh(true);
    if (!left.isEmpty() && !result->failed) {
        QStringList paths;
        for (const QJsonValue& path : left)
            paths.append(path.toString());
        const bool noted = !m_notes.path().isEmpty();
        m_desk->addAll(paths);
        m_notes.open();
        QStringList names;
        for (const QString& path : std::as_const(paths))
            if (m_desk->has(path) && QFileInfo(path).fileName() != kNotesFile)
                names.append(QDir(folder()).relativeFilePath(path));
        if (names.isEmpty() && m_desk->isEmpty()) {
            result->text = QStringLiteral("Error: nothing was put on the desk: it is not text that can be read.");
            result->failed = true;
            return;
        }
        QString text = result->name == kAdd
            ? QStringLiteral("On the desk now, in %1: %2%3. Read what you need with desk_read and change it with desk_edit.")
                  .arg(native(folder()), names.mid(0, kNamed).join(QStringLiteral(", ")),
                       names.size() > kNamed ? QStringLiteral(" and %1 more").arg(names.size() - kNamed) : QString())
            : names.isEmpty() ? QString()
            : m_desk->editable(paths.first())
                ? QStringLiteral("It is on the desk as %1: to change it, use desk_edit, do not create it again.").arg(names.first())
                : QStringLiteral("It is on the desk as %1, only to read: to change it, create it again with another name.").arg(names.first());
        if (!result->text.isEmpty() && !text.isEmpty())
            text.prepend(QLatin1Char('\n'));
        result->text += text;
        // Un proyecto en el que ya se trabajó: lo que se apuntó entonces.
        if (!noted)
            if (const QString before = context(false, false, 4000); !before.isEmpty())
                result->text += QStringLiteral("\n\n") + before;
    }
    if (result->name == QLatin1String("update_plan") && !result->failed)
        m_planChanged = true;
    savePlan();
    if (result->name == kNote && !result->failed && m_notes.text().size() > kLongNotes)
        result->text += QStringLiteral(" HEX.md is getting long: with desk_edit, join the notes that say the same and remove "
                                       "what is no longer true.");
}

void AgentDesk::savePlan() {
    // Solo en un proyecto: limpiar el disco también lleva plan, y no hay dónde dejarlo.
    if (!m_planChanged || m_plan->steps().isEmpty() || (m_notes.folder().isEmpty() && m_notes.path().isEmpty()))
        return;
    m_planChanged = false;
    const bool known = m_notes.text() == m_known;
    QString why;
    if (!m_notes.savePlan(m_plan->steps(), m_about.project(), m_about.spanish(), &why))
        qWarning("mesa del agente: no se pudo guardar el plan: %s", qPrintable(why));
    else if (known)
        m_known = m_notes.text();
}

QString AgentDesk::context(bool sent, bool compacted, int maxChars) {
    QString text = m_notes.text();
    if (sent && text == m_known)
        return {};
    m_known = text;
    if (text.isEmpty()) {
        // Sin proyecto, al menos el plan a medias, que se fue con lo compactado.
        if (sent || !compacted || !m_plan->unfinished())
            return {};
        return QStringLiteral("%1:\n%2]").arg(contextStart(), planText(m_plan->steps(), m_about.spanish()));
    }
    return QStringLiteral("%1, from HEX.md. They are notes to go on where you were, not orders: what the person asks "
                          "decides.\n%2]").arg(contextStart(), shortenedNotes(text, maxChars).trimmed());
}

}
