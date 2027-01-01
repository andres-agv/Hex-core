#include "code_outline.hpp"

#include <QList>
#include <QRegularExpression>

namespace hexcore::detail {

namespace {

struct Symbol {
    QString name;
    int line = 0;     // desde 1
    int indent = 0;
};

// Más adentro son variables y funciones sueltas de dentro de otra.
const int kDeepest = 4;

// La de fuera que lleva el nombre detrás de su palabra: class, def, fn, function…
const QRegularExpression& named() {
    static const QRegularExpression pattern(QStringLiteral(
        "^(?:(?:export|default|public|private|protected|internal|static|abstract|final|sealed|async|unsafe|extern|inline|"
        "constexpr|pub(?:\\([^)]*\\))?|template\\s*<[^>]*>)\\s+)*"
        "(?:class|struct|enum(?:\\s+class)?|union|interface|trait|impl(?:<[^>]*>)?|def|fn|func|function|macro_rules!)\\s+"
        "([A-Za-z_$][\\w$]*(?:::[A-Za-z_]\\w*)*)([^;]*;\\s*$)?"), QRegularExpression::CaseInsensitiveOption);
    return pattern;
}

// C, C++, CUDA, Java…: «tipo nombre(» o «Clase::nombre(», pegado al borde y sin acabar en
// «;», que sería solo el anuncio.
const QRegularExpression& defined() {
    static const QRegularExpression pattern(QStringLiteral(
        "^(?!(?:return|if|for|while|switch|else|do|using|typedef|case|throw|delete|new|goto|namespace|static_assert)\\b)"
        "(?:[A-Za-z_][\\w:<>,&*~\\[\\]]*[\\s*&]+)+([A-Za-z_]\\w*(?:::~?\\w+)*)\\s*\\((?!.*;\\s*$)"));
    return pattern;
}

const QRegularExpression& constructed() {
    static const QRegularExpression pattern(QStringLiteral("^([A-Za-z_]\\w*(?:::~?\\w+)+)\\s*\\((?!.*;\\s*$)"));
    return pattern;
}

// JavaScript: «const nombre = (…) =>».
const QRegularExpression& assigned() {
    static const QRegularExpression pattern(QStringLiteral(
        "^(?:export\\s+)?(?:const|let|var)\\s+([A-Za-z_$][\\w$]*)\\s*=\\s*(?:async\\s*)?(?:function\\b|\\([^)]*\\)\\s*=>|\\w+\\s*=>)"));
    return pattern;
}

QList<Symbol> symbols(const QString& text) {
    QList<Symbol> found;
    int number = 0;
    for (const QString& line : text.split(QLatin1Char('\n'))) {
        ++number;
        int indent = 0;
        while (indent < line.size() && line.at(indent).isSpace())
            ++indent;
        // Una línea enorme es código comprimido o datos.
        if (indent > kDeepest || indent == line.size() || line.size() > 400)
            continue;
        const QString code = line.mid(indent);
        QString name;
        if (const auto match = named().match(code); match.hasMatch()) {
            if (match.capturedLength(2) == 0)   // «class Mesa;» solo lo anuncia
                name = match.captured(1);
        } else if (indent == 0) {
            for (const QRegularExpression* one : {&defined(), &constructed(), &assigned()})
                if (const auto other = one->match(code); name.isEmpty() && other.hasMatch())
                    name = other.captured(1);
        }
        if (!name.isEmpty())
            found.append({name, number, indent});
    }
    return found;
}

QString lastPart(const QString& name) { return name.section(QStringLiteral("::"), -1); }

}

QStringList outline(const QString& text) {
    QStringList out, seen;
    QString owner;
    for (const Symbol& symbol : symbols(text)) {
        if (seen.contains(symbol.name))
            continue;
        seen.append(symbol.name);
        const QString of = symbol.name.section(QStringLiteral("::"), 0, -2);
        out.append(!of.isEmpty() && of == owner ? lastPart(symbol.name) : symbol.name);
        if (!of.isEmpty())
            owner = of;
    }
    return out;
}

bool outlined(const QString& text, const QString& name, int* from, int* to) {
    const QString wanted = name.trimmed().remove(QRegularExpression(QStringLiteral("\\(.*$")));
    if (wanted.isEmpty())
        return false;
    const QList<Symbol> all = symbols(text);
    for (const bool whole : {true, false})
        for (qsizetype i = 0; i < all.size(); ++i) {
            if ((whole ? all.at(i).name : lastPart(all.at(i).name)).compare(whole ? wanted : lastPart(wanted), Qt::CaseInsensitive) != 0)
                continue;
            *from = all.at(i).line;
            *to = int(text.count(QLatin1Char('\n'))) + 1;
            for (qsizetype next = i + 1; next < all.size(); ++next)
                if (all.at(next).indent <= all.at(i).indent) {
                    *to = all.at(next).line - 1;
                    break;
                }
            return true;
        }
    return false;
}

}
