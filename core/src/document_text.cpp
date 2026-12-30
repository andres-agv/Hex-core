#include "document_content.hpp"

#include <QRegularExpression>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextTable>

#include "hexcore/document_writer.hpp"
#include "hexcore/markdown_features.hpp"

// Lo que se hace mirando las líneas tal como las escribió el modelo, y no el
// documento ya leído por Qt: Markdown junta las líneas seguidas en un párrafo, y
// ahí se pierden los saltos.

namespace hexcore::detail {

namespace {

// Un espacio raro que marca, al final de una línea, que ahí había un salto. Tiene
// que ser un espacio: detrás de «**Zona:**» una letra dejaría la negrita sin cerrar.
constexpr QChar kBreak(0x205F);

// Dentro de un bloque de código o en una de sus vallas.
class Fence {
public:
    enum Where { Outside, Mark, Inside };
    Where step(const QString& line) {
        static const QRegularExpression fence(QStringLiteral("^\\s*(?:>\\s?)*\\s*(?:(?:[-*+]|\\d+[.)])\\s+)?(`{3,}|~{3,})(.*)$"));
        const QRegularExpressionMatch match = fence.match(line);
        if (m_open.isEmpty()) {
            if (!match.hasMatch() || (match.captured(1).startsWith(QLatin1Char('`')) && match.captured(2).contains(QLatin1Char('`'))))
                return Outside;
            m_open = match.captured(1);
            return Mark;
        }
        if (match.hasMatch() && match.captured(1).startsWith(m_open) && match.captured(2).trimmed().isEmpty()) {
            m_open.clear();
            return Mark;
        }
        return Inside;
    }

private:
    QString m_open;
};

// La sangría y las marcas de cita que lleva delante una línea.
QString leading(const QString& line) {
    static const QRegularExpression quote(QStringLiteral("^\\s*(?:>\\s?)*\\s*"));
    return quote.match(line).captured(0);
}

QStringList splitCells(const QString& line) {
    QString row = line.mid(leading(line).size()).trimmed();
    if (row.startsWith(QLatin1Char('|')))
        row.remove(0, 1);
    QStringList cells(1);
    for (qsizetype i = 0; i < row.size(); ++i) {
        if (row.at(i) == QLatin1Char('\\') && i + 1 < row.size() && row.at(i + 1) == QLatin1Char('|')) {
            cells.last() += QLatin1Char('|');
            ++i;
        } else if (row.at(i) == QLatin1Char('|')) {
            if (i + 1 < row.size())
                cells.append(QString());
        } else {
            cells.last() += row.at(i);
        }
    }
    for (QString& cell : cells)
        cell = cell.trimmed();
    return cells;
}

// Lo que ocupa en una letra de ancho fijo: los acentos sueltos, nada; el chino, el
// japonés y los emojis, dos.
int displayWidth(const QString& text) {
    int width = 0;
    for (const uint c : text.toUcs4()) {
        const QChar::Category category = QChar::category(c);
        if (category == QChar::Mark_NonSpacing || category == QChar::Mark_Enclosing || category == QChar::Other_Format)
            continue;
        const bool wide = (c >= 0x1100 && c <= 0x115F) || (c >= 0x2E80 && c <= 0xA4CF) || (c >= 0xAC00 && c <= 0xD7A3) ||
                          (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF00 && c <= 0xFF60) || (c >= 0x1F300 && c <= 0x1FAFF);
        width += wide ? 2 : 1;
    }
    return width;
}

}

// El texto de una línea sin las marcas de Markdown. Solo se lee como Markdown la
// que lleva alguna que lo sea sin duda: «5*3*2», «mi_fichero_1» o una ruta con
// barras se quedan como están.
QString withoutMarks(const QString& text) {
    static const QRegularExpression marks(QStringLiteral(
        "\\*\\*(?=[^\\s*]).*?[^\\s*]\\*\\*|(?<![\\w_])__(?=[^\\s_]).*?[^\\s_]__(?![\\w_])|~~(?=[^\\s~]).*?[^\\s~]~~|`[^`]+`|"
        "\\[[^\\]]+\\]\\([^)\\s]+[^)]*\\)|"
        "(?<![\\w*\\\\])\\*(?=[^\\s*])[^*]*[^\\s*\\\\]\\*(?![\\w*])|(?<![\\w_\\\\])_(?=[^\\s_])[^_]*[^\\s_\\\\]_(?![\\w_])"));
    static const QRegularExpression path(QStringLiteral("[A-Za-z]:\\\\|\\\\\\\\"));
    static const QRegularExpression escape(QStringLiteral("\\\\([*_#`~|])"));
    if (!marks.match(text).hasMatch())
        return path.match(text).hasMatch() ? text : QString(text).replace(escape, QStringLiteral("\\1"));
    // Con algo delante no puede ser un título, una lista ni una raya.
    const QList<Item> items = readDocument(QStringLiteral("x ") + text);
    if (items.size() != 1 || items.first().table)
        return text;
    QString plain;
    for (const Run& run : items.first().para.runs) {
        plain += run.text;
        if (!run.link.isEmpty() && !run.link.endsWith(run.text) && !run.link.startsWith(QLatin1Char('#')))
            plain += QStringLiteral(" (%1)").arg(run.link);
    }
    return plain.mid(2);
}

namespace {

QStringList alignedTable(const SourceTable& table) {
    QList<QStringList> rows;
    QList<int> widths(table.columns.size(), 0);
    for (const QStringList& source : table.rows) {
        QStringList row;
        for (qsizetype c = 0; c < widths.size(); ++c) {
            row.append(withoutMarks(source.value(c)));
            widths[c] = qMax(widths[c], displayWidth(row.last()));
        }
        rows.append(row);
    }
    QStringList out;
    for (qsizetype r = 0; r < rows.size(); ++r) {
        QStringList cells, rule;
        for (qsizetype c = 0; c < widths.size(); ++c) {
            const int spare = widths[c] - displayWidth(rows[r][c]);
            const int before = table.columns[c] == Qt::AlignRight ? spare : table.columns[c] == Qt::AlignHCenter ? spare / 2 : 0;
            cells.append(QString(before, QLatin1Char(' ')) + rows[r][c] + QString(spare - before, QLatin1Char(' ')));
            rule.append(QString(widths[c], QLatin1Char('-')));
        }
        QString line = table.prefix + cells.join(QStringLiteral(" | "));
        while (line.endsWith(QLatin1Char(' ')))
            line.chop(1);
        out.append(line);
        if (r == 0)
            out.append(table.prefix + rule.join(QStringLiteral("-+-")));
    }
    return out;
}

}

QList<SourceTable> findTables(const QStringList& lines) {
    static const QRegularExpression separator(QStringLiteral("^\\|?\\s*:?-+:?\\s*(\\|\\s*:?-+:?\\s*)*\\|?$"));
    QList<SourceTable> tables;
    Fence fence;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (fence.step(lines[i]) != Fence::Outside || i == 0 || (!tables.isEmpty() && i <= tables.last().last))
            continue;
        const QString rule = lines[i].mid(leading(lines[i]).size()).trimmed();
        // Una raya «---» suelta no es una tabla: hacen falta columnas y su cabecera encima.
        if (!rule.contains(QLatin1Char('|')) || !separator.match(rule).hasMatch() || !lines[i - 1].contains(QLatin1Char('|')) ||
            (!tables.isEmpty() && i - 1 <= tables.last().last))
            continue;
        const QStringList dashes = splitCells(lines[i]);
        SourceTable table;
        table.rows.append(splitCells(lines[i - 1]));
        if (table.rows.first().size() != dashes.size())
            continue;
        for (const QString& dash : dashes)
            table.columns.append(!dash.endsWith(QLatin1Char(':'))     ? Qt::AlignLeft
                                 : dash.startsWith(QLatin1Char(':')) ? Qt::AlignHCenter
                                                                     : Qt::AlignRight);
        table.prefix = leading(lines[i - 1]);
        table.first = i - 1;
        table.last = i;
        while (table.last + 1 < lines.size() && lines[table.last + 1].contains(QLatin1Char('|')))
            table.rows.append(splitCells(lines[++table.last]));
        tables.append(table);
    }
    return tables;
}

void loadMarkdown(QTextDocument* document, const QString& markdown) {
    static const QRegularExpression apart(QStringLiteral(
        "^\\s{0,3}(?:#{1,6}(?:\\s|$)|[-=*_\\s]+$|\\[[^\\]]+\\]:)"));   // títulos, rayas y direcciones de enlaces
    static const QRegularExpression hardBreak(QStringLiteral("(?:\\s+|(?<!\\\\)\\\\)$"));
    const QStringList lines = QString(markdown).replace(QStringLiteral("\r\n"), QStringLiteral("\n"))
                                  .replace(kBreak, QLatin1Char(' ')).split(QLatin1Char('\n'));
    const QList<SourceTable> tables = findTables(lines);
    QStringList out;
    Fence fence;
    qsizetype next = 0;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (next < tables.size() && i == tables[next].first) {
            // Qt solo ve la tabla si empieza y acaba con una línea en blanco.
            const SourceTable& table = tables[next++];
            const QString blank = table.prefix.trimmed();
            if (i > 0 && !lines[i - 1].trimmed().isEmpty())
                out.append(blank);
            out.append(lines.mid(table.first, table.last - table.first + 1));
            i = table.last;
            if (i + 1 < lines.size() && !lines[i + 1].trimmed().isEmpty())
                out.append(blank);
            continue;
        }
        QString line = lines[i];
        const bool prose = fence.step(line) == Fence::Outside && !line.trimmed().isEmpty() && !apart.match(line).hasMatch();
        if (prose && i + 1 < lines.size() && !lines[i + 1].trimmed().isEmpty())
            line = line.remove(hardBreak) + kBreak;
        out.append(line);
    }
    document->setMarkdown(out.join(QLatin1Char('\n')), markdownFeatures());
    // Qt puso un espacio en cada salto; donde el párrafo se acabó, la marca sobra.
    for (QTextCursor mark = document->find(QString(kBreak)); !mark.isNull(); mark = document->find(QString(kBreak), mark)) {
        const bool inside = !mark.atBlockEnd();
        if (inside)
            mark.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        mark.insertText(inside ? QString(QChar::LineSeparator) : QString());
    }
    // Qt alinea las celdas y no la cabecera, que va como su columna.
    for (QTextFrame* frame : document->rootFrame()->childFrames()) {
        auto* table = qobject_cast<QTextTable*>(frame);
        for (int c = 0; table && table->rows() > 1 && c < table->columns(); ++c) {
            QTextBlockFormat column;
            column.setAlignment(table->cellAt(1, c).firstCursorPosition().blockFormat().alignment());
            table->cellAt(0, c).firstCursorPosition().mergeBlockFormat(column);
        }
    }
}

QString plainText(const QString& markdown) {
    QString source = QString(markdown).replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    // Entero dentro de una valla de código: es lo de dentro, sin más.
    if (const QString inner = codeText(source); inner != source) {
        static const QRegularExpression asMarkdown(QStringLiteral("^\\s*[`~]+\\s*(?:md|markdown)\\s*\\n"),
                                                   QRegularExpression::CaseInsensitiveOption);
        if (!asMarkdown.match(source).hasMatch())
            return inner + QLatin1Char('\n');
        source = inner;
    }
    static const QRegularExpression heading(QStringLiteral("^\\s{0,3}(#{1,6})\\s+(.+?)(?:\\s+#+)?\\s*$"));
    static const QRegularExpression marker(QStringLiteral("^\\s*(?:>\\s?)*\\s*(?:(?:[-*+]|\\d+[.)])\\s+)?"));
    const QStringList lines = source.split(QLatin1Char('\n'));
    const QList<SourceTable> tables = findTables(lines);
    QStringList out;
    Fence fence;
    qsizetype next = 0;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (next < tables.size() && i == tables[next].first) {
            out.append(alignedTable(tables[next]));
            i = tables[next++].last;
            continue;
        }
        const QString& line = lines[i];
        const Fence::Where where = fence.step(line);
        if (where == Fence::Mark)
            continue;
        if (where == Fence::Inside) {
            out.append(line.isEmpty() ? line : QStringLiteral("    ") + line);
        } else if (const QRegularExpressionMatch match = heading.match(line); match.hasMatch()) {
            const QString text = withoutMarks(match.captured(2));
            out.append(text);
            if (match.captured(1).size() <= 2)
                out.append(QString(qBound(3, displayWidth(text), 80),
                                   match.captured(1).size() == 1 ? QLatin1Char('=') : QLatin1Char('-')));
        } else {
            const QString before = marker.match(line).captured(0);
            out.append(before + withoutMarks(line.mid(before.size())));
        }
    }
    const QString text = out.join(QLatin1Char('\n'));
    return text.endsWith(QLatin1Char('\n')) ? text : text + QLatin1Char('\n');
}

}
