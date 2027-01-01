#include "desk_tool.hpp"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#include "code_outline.hpp"
#include "desk_text.hpp"
#include "hexcore/desk.hpp"
#include "hexcore/file_preview.hpp"

namespace hexcore::detail {

namespace {

const QLatin1String kRead("desk_read");
const QLatin1String kEdit("desk_edit");
const QLatin1String kWrite("desk_write");
const QLatin1String kCreate("desk_create");

// Lo más que se lee de una vez, y lo menos aunque el contexto vaya justo.
const int kMaxRead = 12000;
const int kMinRead = 1500;
// Lo que se guarda de cada lado de un cambio, para enseñarlo.
const int kShownChange = 2000;
// Los que se nombran cuando pide uno que no está.
const int kNamed = 60;

QJsonObject param(const char* type, const QString& description) {
    return {{QStringLiteral("type"), QLatin1String(type)}, {QStringLiteral("description"), description}};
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

QString argument(const ToolCall& call, const char* name) {
    const QJsonValue value = call.arguments.value(QLatin1String(name));
    return value.isDouble() ? QString::number(qint64(value.toDouble())) : value.toString();
}

bool code(const QString& path) {
    const QString language = FilePreview::language(path);
    return !language.isEmpty() && language != QLatin1String("markdown");
}

int number(const ToolCall& call, const char* name) {
    const QJsonValue value = call.arguments.value(QLatin1String(name));
    return value.isDouble() ? int(value.toDouble()) : value.toString().trimmed().toInt();
}

// El modelo copia a veces las líneas como se las dio desk_read, con su número
// delante («12| …»): si todas lo llevan, se le quita.
QString withoutNumbers(const QString& text) {
    static const QRegularExpression prefix(QStringLiteral("^\\d+\\| ?"), QRegularExpression::MultilineOption);
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString& line : lines)
        if (!prefix.match(line).hasMatch())
            return text;
    return QString(text).remove(prefix);
}

}

QJsonArray DeskTool::declarations() const {
    const QJsonObject file = param("string", QStringLiteral("The file, by its name on the desk."));
    QJsonArray tools{
        function(kRead,
                 QStringLiteral("Reads a file of the desk, with the number of each line. Give section (a title, or the name of a function or class, to "
                                "read that part), or from_line and to_line, or find (a word or phrase, to see the "
                                "lines that have it). With none, it reads from the start."),
                 {{QStringLiteral("file"), file},
                  {QStringLiteral("section"), param("string", QStringLiteral("A title, function or class of the file."))},
                  {QStringLiteral("from_line"), param("integer", QStringLiteral("First line to read."))},
                  {QStringLiteral("to_line"), param("integer", QStringLiteral("Last line to read."))},
                  {QStringLiteral("find"), param("string", QStringLiteral("A word or phrase to look for."))}},
                 {QStringLiteral("file")}),
        function(kEdit,
                 QStringLiteral("Changes one piece of a desk file: old_text, copied exactly from the file and long "
                                "enough to appear only once, is replaced by new_text. Everything else stays as it "
                                "is. To rewrite a long passage, do not copy it whole: give its first words in "
                                "old_text and its last words in old_end, and everything between them is replaced "
                                "too. With old_text empty, new_text is added at the end. The previous version is "
                                "kept, and the person can undo the change."),
                 {{QStringLiteral("file"), file},
                  {QStringLiteral("old_text"),
                   param("string", QStringLiteral("The exact text to replace, without the line numbers."))},
                  {QStringLiteral("old_end"),
                   param("string", QStringLiteral("Only for a long passage: its last words, copied exactly. Then "
                                                  "old_text is only its first words."))},
                  {QStringLiteral("new_text"),
                   param("string", QStringLiteral("The text that goes in its place, and only that: what is before and "
                                                  "after stays in the file, so do not write it again."))}},
                 {QStringLiteral("file"), QStringLiteral("old_text"), QStringLiteral("new_text")}),
        function(kWrite,
                 QStringLiteral("Replaces the whole text of a desk file with content. Only when the person asks to "
                                "rewrite most of the file: for a piece, use desk_edit. The previous version is kept, "
                                "and the person can undo the change."),
                 {{QStringLiteral("file"), file},
                  {QStringLiteral("content"), param("string", QStringLiteral("The whole new text of the file."))}},
                 {QStringLiteral("file"), QStringLiteral("content")})};
    if (!m_agent)
        tools.append(function(kCreate,
                 QStringLiteral("Creates a new file next to the desk files and puts it on the desk. For a new "
                                "chapter, a summary or a document made from the others."),
                 {{QStringLiteral("name"),
                   param("string", QStringLiteral("The file name, in the person's language; .md if it has none."))},
                  {QStringLiteral("content"), param("string", QStringLiteral("All its text, in Markdown."))}},
                 {QStringLiteral("name"), QStringLiteral("content")}));
    return tools;
}

QString DeskTool::instructions() const {
    if (m_agent)
        return QStringLiteral(
            "The files of the work are kept on a desk, which the app shows the person beside the chat as \"Desk\" (in "
            "Spanish, \"Mesa\"), so call it that. They are files of this computer, in their own folder: what you create "
            "with create_file goes there too, and a command that changes one changes it on the desk. You get the desk index "
            "with the person's message whenever the desk changes: the files, their words and their titles, not their text. To "
            "change a file of the desk use desk_edit on the piece that changes, copying old_text exactly from what you read "
            "with desk_read, and desk_write only to rewrite most of it; not a command, and do not create it again. Those "
            "changes need no permission, the previous version is kept and the person can undo them. Keep the person's "
            "style and everything you were not asked to change. When you are done, say briefly what you changed and where.\n");
    return QStringLiteral(
        "The person keeps files on a desk to work on them with you (a book by chapters, documentation, notes); "
        "the app shows it beside the chat as \"Desk\" (in Spanish, \"Mesa\"), so call it that. "
        "You get the desk index with the person's message whenever the desk changes (the latest one is how it is "
        "now; without any, the desk is empty): the files, their words and their titles, not their text. Read "
        "what you need with desk_read before you talk about it or change it. To change a file, use desk_edit on "
        "the piece that changes, copying old_text exactly from what you read; never rewrite or paste the whole "
        "file, and keep the person's style and everything you were not asked to change. Make one desk_edit per "
        "piece; when you rewrite a whole scene or several paragraphs, mark all of it with old_text and old_end, or "
        "the old version stays in the file under the new one. Only when the person asks to rewrite most of a file, use desk_write with its whole new text: it "
        "does not need old_text, so it is half as long. When you are done, say briefly what you changed and where; do not paste the new text in your "
        "answer unless the person asks for it. If they only ask for ideas or an opinion, answer without changing "
        "the files.\n");
}

ToolActivity DeskTool::writing() const {
    return {tr("Working on the documents…"), QStringLiteral("document")};
}

ToolActivity DeskTool::running(const ToolCall& call) const {
    const QString file = argument(call, call.name == kCreate ? "name" : "file").trimmed();
    if (call.name == kEdit)
        return {tr("Changing %1…").arg(file), QStringLiteral("document")};
    if (call.name == kCreate)
        return {tr("Writing %1…").arg(file), QStringLiteral("document")};
    if (call.name == kWrite)
        return {tr("Rewriting %1…").arg(file), QStringLiteral("document")};
    return {tr("Reading %1…").arg(file), QStringLiteral("document")};
}

ToolActivity DeskTool::preparing(const ToolCall& partial) const {
    const QString file = argument(partial, partial.name == kCreate ? "name" : "file").trimmed();
    if (file.isEmpty())
        return writing();
    return partial.name == kEdit ? ToolActivity{tr("Writing the change in %1…").arg(file), QStringLiteral("document")}
                                 : running(partial);
}

ToolActivity DeskTool::reading(const QList<ToolCall>& calls) const {
    QStringList read, changed;
    for (const ToolCall& call : calls) {
        QStringList& list = call.name == kRead ? read : changed;
        const QString file = argument(call, call.name == kCreate ? "name" : "file").trimmed();
        if (!list.contains(file))
            list.append(file);
    }
    const QStringList& files = read.isEmpty() ? changed : read;
    QString names = files.mid(0, 3).join(QStringLiteral(", "));
    if (files.size() > 3)
        names += QStringLiteral("…");
    return {(read.isEmpty() ? tr("Checking how %1 is now…") : tr("Reading %1…")).arg(names), QStringLiteral("document")};
}

ToolActivity DeskTool::afterwards() const {
    return {tr("Going on with the documents…"), QStringLiteral("document")};
}

// El 9B, si no, pasaba el PDF a la mesa como texto, cambiaba eso y daba por cambiado el PDF.
const QString DeskTool::kRemake =
    QStringLiteral(" A PDF, a Word document or a spreadsheet that you created is not changed here: call create_document "
                   "again with the same name and format and the whole document.");

QString DeskTool::remake() const {
    return m_agent ? QStringLiteral(" A file that is on this computer goes on the desk with desk_add; a new one is made with "
                                    "create_file.") : kRemake;
}

QString DeskTool::unavailable() const {
    if (m_agent)
        return QStringLiteral("Error: the desk is empty, there is nothing to read or change.") + remake();
    return QStringLiteral("Error: the desk is empty, there is nothing to read or change. Put files on it "
                          "with to_desk (files you created here, or a ZIP the person attached) and call this again.") + kRemake;
}

bool DeskTool::repeatable(const ToolCall& call) const { return call.name == kRead; }

QString DeskTool::wanted(const QString& name) {
    // Con sus carpetas, primero el que es de verdad: en un proyecto hay muchos con el
    // mismo nombre, y en la mesa puede estar otro.
    const bool placed = QDir::fromNativeSeparators(name).contains(QLatin1Char('/'));
    QString path = m_agent && m_reach && placed ? m_reach(name) : QString();
    if (path.isEmpty())
        path = m_desk->find(name);
    if (path.isEmpty() && m_agent && m_reach && !placed)
        path = m_reach(name);
    if (!path.isEmpty() && !m_desk->has(path))
        m_desk->addAll({path});
    return m_desk->has(path) ? path : QString();
}

void DeskTool::run(const ToolCall& call, const ToolContext& context) {
    if (m_agent && call.name == kCreate) {
        emit finished(failure(call, QStringLiteral("Error: desk_create is not available here.") + remake()));
        return;
    }
    if (call.name == kCreate) {
        emit finished(create(call));
        return;
    }
    const QString name = argument(call, "file").trimmed();
    const QString path = wanted(name);
    if (path.isEmpty() && m_desk->isEmpty()) {
        emit finished(failure(call, unavailable()));
        return;
    }
    if (path.isEmpty()) {
        QStringList names;
        for (const QString& file : m_desk->files())
            names.append(m_desk->label(file));
        // En un proyecto grande serían más que la respuesta.
        const qsizetype others = names.size() - kNamed;
        names = names.mid(0, kNamed);
        if (others > 0)
            names.append(QStringLiteral("and %1 more").arg(others));
        emit finished(failure(call, QStringLiteral("Error: \"%1\" is not on the desk. The files on it are: %2.")
                                        .arg(name, names.join(QStringLiteral(", "))) + remake()));
        return;
    }
    if (call.name == kEdit)
        emit finished(edit(call, path));
    else if (call.name == kWrite)
        emit finished(write(call, path));
    else
        emit finished(read(call, path, qBound(kMinRead, context.room - 400, kMaxRead)));
}

ToolResult DeskTool::read(const ToolCall& call, const QString& path, int room) const {
    const QString name = m_desk->label(path);
    QString text, why;
    if (!m_desk->read(path, &text, &why))
        return failure(call, QStringLiteral("Error: %1 could not be read: %2.").arg(name, why));
    ToolResult result = resultFor(call);
    const int total = lineCount(text);
    const QString find = argument(call, "find").trimmed();
    if (!find.isEmpty()) {
        const QStringList found = matching(text, find, room);
        result.text = found.isEmpty()
                          ? QStringLiteral("No line of %1 has \"%2\".").arg(name, find)
                          : QStringLiteral("Lines of %1 with \"%2\" (%3 found):\n%4")
                                .arg(name, find).arg(found.size()).arg(found.join(QLatin1Char('\n')));
        return result;
    }
    int from = 1, to = total;
    const QString title = argument(call, "section").trimmed();
    if (!title.isEmpty() && !section(text, title, &from, &to) && !outlined(text, title, &from, &to)) {
        const QStringList titles = (code(path) ? outline(text) : headings(text)).mid(0, 80);
        result.text = QStringLiteral("%1 has no section called \"%2\". Its titles are: %3")
                          .arg(name, title, titles.isEmpty() ? QStringLiteral("none") : titles.join(QStringLiteral(" · ")));
        result.failed = true;
        return result;
    }
    if (title.isEmpty()) {
        from = number(call, "from_line") > 0 ? number(call, "from_line") : 1;
        // `max_lines` es de read_text_file, pero lo piden también aquí.
        const int most = number(call, "max_lines");
        to = number(call, "to_line") > 0 ? number(call, "to_line") : most > 0 ? qMin(total, from + qMin(most, total) - 1) : total;
    }
    if (from > total) {
        result.text = QStringLiteral("%1 has only %2 lines.").arg(name).arg(total);
        result.failed = true;
        return result;
    }
    int last = from;
    const QString lines = numbered(text, from, to, room, &last);
    result.text = QStringLiteral("%1, lines %2-%3 of %4 (the numbers and \"| \" are not part of the text):\n%5")
                      .arg(name).arg(from).arg(last).arg(total).arg(lines);
    if (last < qMin(to, total))
        result.text += QStringLiteral("[… it goes on: desk_read with from_line %1 reads more]").arg(last + 1);
    return result;
}

ToolResult DeskTool::edit(const ToolCall& call, const QString& path) {
    const QString name = m_desk->label(path);
    if (!m_desk->editable(path))
        return failure(call, QStringLiteral("Error: %1 can only be read. To work on its text, make a new file with "
                                            "%2.").arg(name, m_agent ? QStringLiteral("create_file") : QString(kCreate)));
    if (!call.arguments.contains(QLatin1String("new_text")))
        return failure(call, QStringLiteral("Error: new_text is missing: the text that goes in place of old_text."));
    QString text, why;
    if (!m_desk->read(path, &text, &why))
        return failure(call, QStringLiteral("Error: %1 could not be read: %2.").arg(name, why));
    const QString oldText = withoutNumbers(argument(call, "old_text"));
    const QString newText = withoutNumbers(argument(call, "new_text"));
    Span span{text.size(), 0};
    if (!oldText.trimmed().isEmpty()) {
        const QList<Span> found = locate(text, oldText);
        if (found.isEmpty()) {
            const QStringList near = nearest(text, oldText, 3);
            return failure(call, QStringLiteral("Error: old_text is not in %1, so nothing was changed. Read the part "
                                                "again with desk_read and copy old_text exactly.%2")
                                     .arg(name, near.isEmpty() ? QString()
                                                               : QStringLiteral(" The closest lines are:\n") +
                                                                     near.join(QLatin1Char('\n'))));
        }
        if (found.size() > 1) {
            QStringList where;
            for (const Span& s : found)
                where.append(QString::number(lineOf(text, s.at)));
            return failure(call, QStringLiteral("Error: old_text is in %1 %2 times (lines %3), so nothing was "
                                                "changed. Add the words around it so that it appears only once.")
                                     .arg(name).arg(found.size()).arg(where.join(QStringLiteral(", "))));
        }
        span = found.first();
        // Un pasaje largo, por su principio y su final.
        const QString oldEnd = withoutNumbers(argument(call, "old_end"));
        if (!oldEnd.trimmed().isEmpty()) {
            const qsizetype from = span.at;
            const QString rest = text.mid(from);
            const QList<Span> ends = locate(rest, oldEnd);
            if (ends.size() != 1)
                return failure(call, QStringLiteral("Error: old_end is %1 in %2 after old_text, so nothing was changed. Copy "
                                                    "the last words of the passage exactly, enough of them to appear only "
                                                    "once.").arg(ends.isEmpty() ? QStringLiteral("not") : QStringLiteral("more than once"), name));
            span.size = ends.first().at + ends.first().size;
            // Llevarse un título entero es que el final estaba en otro sitio.
            // En código, «# …» es un comentario.
            const QStringList kept = headings(newText);
            for (const QString& title : code(path) ? QStringList() : headings(text.mid(span.at, span.size)))
                if (!kept.contains(title))
                    return failure(call, QStringLiteral("Error: from old_text to old_end there is a title, \"%1\", that is not "
                                                        "in new_text, so nothing was changed. Check old_end, or keep the "
                                                        "title in new_text.").arg(title));
        }
    }
    QString changed = text;
    QString added = newText;
    // Al final, en su propia línea.
    if (span.size == 0 && !text.isEmpty() && !text.endsWith(QLatin1Char('\n')))
        added.prepend(QLatin1Char('\n'));
    changed.replace(span.at, span.size, added);
    if (changed == text)
        return failure(call, QStringLiteral("Error: new_text is the same as what is there: nothing changed."));
    if (const QString twice = repeats(name, text, changed,
                                      QStringLiteral("new_text repeats paragraphs that are already in the file outside "
                                                     "old_text. If you are rewriting that passage, mark all of it: its first "
                                                     "words in old_text and its last words in old_end. If not, leave those "
                                                     "paragraphs out of new_text. To move a passage, take it out first."));
        !twice.isEmpty())
        return failure(call, twice);
    QString version;
    if (!m_desk->write(path, changed, &version, &why))
        return failure(call, QStringLiteral("Error: %1 could not be changed: %2.").arg(name, why));
    const int line = lineOf(changed, span.at + (added.startsWith(QLatin1Char('\n')) ? 1 : 0));
    const int end = qMax(line, lineOf(changed, span.at + added.size()));
    ToolResult result = resultFor(call);
    result.text = QStringLiteral("Changed %1: the new text is at lines %2-%3. The previous version is kept.")
                      .arg(name).arg(line).arg(end);
    result.extra.insert(QStringLiteral("card"), changeCard(path, line, text.mid(span.at, span.size), newText, version));
    result.extra.insert(QStringLiteral("made"), true);   // parar no lo deshace: ya está escrito
    return result;
}

ToolResult DeskTool::write(const ToolCall& call, const QString& path) {
    const QString name = m_desk->label(path);
    if (!m_desk->editable(path))
        return failure(call, QStringLiteral("Error: %1 can only be read. To work on its text, make a new file with "
                                            "%2.").arg(name, m_agent ? QStringLiteral("create_file") : QString(kCreate)));
    const QString content = withoutNumbers(argument(call, "content"));
    if (content.trimmed().isEmpty())
        return failure(call, QStringLiteral("Error: content is empty: give the whole new text of the file."));
    QString text, why;
    if (!m_desk->read(path, &text, &why))
        return failure(call, QStringLiteral("Error: %1 could not be read: %2.").arg(name, why));
    if (content == text)
        return failure(call, QStringLiteral("Error: content is the same as what is there: nothing changed."));
    if (const QString twice = repeats(name, text, content, QStringLiteral("content has the same passage twice. Write the "
                                                                          "whole text again with each scene only once."));
        !twice.isEmpty())
        return failure(call, twice);
    QString version;
    if (!m_desk->write(path, content, &version, &why))
        return failure(call, QStringLiteral("Error: %1 could not be changed: %2.").arg(name, why));
    ToolResult result = resultFor(call);
    result.text = QStringLiteral("Rewrote %1: it has %2 lines now. The previous version is kept.")
                      .arg(name).arg(lineCount(content));
    result.extra.insert(QStringLiteral("card"), changeCard(path, 1, text, content, version));
    result.extra.insert(QStringLiteral("made"), true);
    return result;
}

QString DeskTool::repeats(const QString& name, const QString& before, const QString& after, const QString& how) {
    // En código es normal que dos trozos se parezcan.
    if (!FilePreview::language(name).isEmpty())
        return {};
    const QList<Repeated> twice = newlyRepeated(before, after);
    if (twice.isEmpty())
        return {};
    QStringList starts;
    for (const Repeated& one : twice.mid(0, 4))
        starts.append(QStringLiteral("- \"%1…\"").arg(one.start));
    return QStringLiteral("Error: nothing was changed, because %1 would have the same text twice: %2 These would be "
                          "repeated (%3):\n%4")
        .arg(name, how, QString::number(twice.size()), starts.join(QLatin1Char('\n')));
}

// La ficha del cambio en el chat (DeskChanges.qml), con lo que hace falta para
// verlo y deshacerlo.
QJsonObject DeskTool::changeCard(const QString& path, int line, const QString& removed, const QString& added,
                                 const QString& version) const {
    return {{QStringLiteral("kind"), QStringLiteral("desk")},
            {QStringLiteral("action"), QStringLiteral("edit")},
            {QStringLiteral("path"), path},
            {QStringLiteral("name"), m_desk->label(path)},
            {QStringLiteral("line"), line},
            {QStringLiteral("removed"), removed.left(kShownChange)},
            {QStringLiteral("added"), added.left(kShownChange)},
            {QStringLiteral("version"), version}};
}

ToolResult DeskTool::create(const ToolCall& call) {
    const QString content = argument(call, "content");
    if (content.trimmed().isEmpty())
        return failure(call, QStringLiteral("Error: content is empty: give the whole text of the new file."));
    if (const QString twice = repeats(argument(call, "name"), {}, content,
                                      QStringLiteral("content has the same passage twice. Write it only once."));
        !twice.isEmpty())
        return failure(call, twice);
    QString path, why;
    if (!m_desk->create(argument(call, "name"), content, m_project(), &path, &why))
        return failure(call, QStringLiteral("Error: the file could not be created: %1.").arg(why));
    const QString name = m_desk->label(path);
    ToolResult result = resultFor(call);
    result.text = QStringLiteral("Created %1 (%2 words), and it is on the desk now.").arg(name).arg(wordCount(content));
    result.extra.insert(QStringLiteral("card"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("desk")},
                                                            {QStringLiteral("action"), QStringLiteral("create")},
                                                            {QStringLiteral("path"), path},
                                                            {QStringLiteral("name"), name}});
    return result;
}

}
