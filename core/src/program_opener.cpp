#include "hexcore/program_opener.hpp"

#include <QCollator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

namespace hexcore {

namespace {

// Para comparar nombres: sin tildes, en minúsculas y con solo letras y
// números, separados por un espacio. «Microsoft Word 2016» → «microsoft word 2016».
QString folded(const QString& text) {
    QString out;
    for (const QChar c : text.normalized(QString::NormalizationForm_KD)) {
        if (c.category() == QChar::Mark_NonSpacing)
            continue;
        out += c.isLetterOrNumber() ? c.toLower() : QLatin1Char(' ');
    }
    return out.simplified();
}

// Cuánto se parece el nombre de un programa a lo pedido: 4, igual; 3, empieza
// por ello («word» y «Word 2016»); 2, tiene todas sus palabras, o lo pedido
// tiene todas las del nombre («microsoft word» y «Word»); 1, cada palabra
// pedida sale dentro del nombre; 0, nada.
int likeness(const QString& name, const QString& asked) {
    const QString n = folded(name);
    const QString q = folded(asked);
    if (n.isEmpty() || q.isEmpty())
        return 0;
    if (n == q)
        return 4;
    if (n.startsWith(q + QLatin1Char(' ')))
        return 3;
    const QStringList nameWords = n.split(QLatin1Char(' '));
    const QStringList askedWords = q.split(QLatin1Char(' '));
    const auto allIn = [](const QStringList& words, const QStringList& in) {
        return std::all_of(words.cbegin(), words.cend(), [&](const QString& w) { return in.contains(w); });
    };
    if (allIn(askedWords, nameWords) || allIn(nameWords, askedWords))
        return 2;
    if (std::all_of(askedWords.cbegin(), askedWords.cend(), [&](const QString& w) { return n.contains(w); }))
        return 1;
    return 0;
}

// Lo del menú que no es un programa que abrir: desinstaladores, «léeme»,
// páginas web, documentos; y Hex mismo, que ya está abierto.
bool offered(const InstalledApp& app) {
    if (app.name.isEmpty() || app.id.isEmpty())
        return false;
    static const QRegularExpression notAProgram(QStringLiteral("uninstall|desinstal|deinstal|\\bread ?me\\b|leame|leeme"),
                                                QRegularExpression::CaseInsensitiveOption);
    if (notAProgram.match(folded(app.name)).hasMatch())
        return false;
    const QString name = folded(app.name);
    if (name == QLatin1String("hex") || name == QLatin1String("hex core"))
        return false;
    // Un enlace: los de un lanzador son juegos («steam://rungameid/1151340» es
    // Fallout 76) y se abren; los de una página web, no.
    static const QRegularExpression link(QStringLiteral("^([a-z][a-z0-9+.-]*)://"),
                                         QRegularExpression::CaseInsensitiveOption);
    if (const QRegularExpressionMatch scheme = link.match(app.id); scheme.hasMatch()) {
        static const QStringList pages{QStringLiteral("http"), QStringLiteral("https"), QStringLiteral("ftp"),
                                       QStringLiteral("file")};
        return !pages.contains(scheme.captured(1).toLower());
    }
    QString id = app.id;
    id.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const QFileInfo file(id);
    const QString base = file.completeBaseName().toLower();
    if (base == QLatin1String("hex-core") || base.startsWith(QLatin1String("helios_runtime")))
        return false;
    // Una ruta (y no el id de una app de la tienda): solo programas.
    if (id.contains(QLatin1Char('/'))) {
        static const QStringList programs{QStringLiteral("exe"), QStringLiteral("msc"), QStringLiteral("cpl"),
                                          QStringLiteral("desktop")};
        if (!programs.contains(file.suffix().toLower()))
            return false;
    }
    return true;
}

// Los nombres, sin repetir y por orden alfabético.
QStringList namesOf(const QList<InstalledApp>& apps) {
    QStringList names;
    for (const InstalledApp& app : apps)
        if (!names.contains(app.name))
            names.append(app.name);
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(names.begin(), names.end(), collator);
    return names;
}

QString cut(QString text, int room) {
    if (room > 0 && text.size() > room)
        text = text.left(text.lastIndexOf(QLatin1Char('\n'), room)) +
               QStringLiteral("\n(cut here: the rest did not fit. Give name to see only the ones called like that.)");
    return text;
}

QString listPrograms(const QList<InstalledApp>& apps, const QString& asked, int room, bool* failed) {
    QList<InstalledApp> chosen;
    for (const InstalledApp& app : apps)
        if (asked.isEmpty() || likeness(app.name, asked) > 0)
            chosen.append(app);
    const QStringList names = namesOf(chosen);
    if (names.isEmpty()) {
        *failed = asked.isEmpty();
        return asked.isEmpty() ? QStringLiteral("No installed programs were found on this computer.")
                               : QStringLiteral("No installed program is called like «%1». Call list_programs "
                                                "without name to see them all.").arg(asked);
    }
    const QString head = asked.isEmpty() ? QStringLiteral("Installed programs (%1):\n").arg(names.size())
                                         : QStringLiteral("Installed programs called like «%1» (%2):\n")
                                               .arg(asked).arg(names.size());
    return cut(head + names.join(QLatin1Char('\n')), room);
}

QString openProgram(const QList<InstalledApp>& apps, const QString& asked, const ProgramOpener::Launcher& launcher,
                    bool* failed) {
    if (asked.isEmpty()) {
        *failed = true;
        return QStringLiteral("Error: give name, the program to open as it is called in the start menu.");
    }
    int best = 0;
    QList<InstalledApp> matches;
    for (const InstalledApp& app : apps) {
        const int score = likeness(app.name, asked);
        if (score > best) {
            best = score;
            matches.clear();
        }
        if (score > 0 && score == best)
            matches.append(app);
    }
    if (matches.isEmpty()) {
        *failed = true;
        return QStringLiteral("No installed program is called «%1»; nothing was opened. Call list_programs to see "
                              "which there are, or tell the person it does not seem to be installed.").arg(asked);
    }
    const QStringList names = namesOf(matches);
    if (names.size() > 1) {
        return QStringLiteral("Several installed programs match «%1», so nothing was opened:\n%2\nCall open_program "
                              "again with the exact name of the one the person means, or ask them which one.")
            .arg(asked, names.mid(0, 20).join(QLatin1Char('\n')));
    }
    const InstalledApp& app = matches.first();
    QString why;
    if (!launcher(app, &why)) {
        *failed = true;
        return QStringLiteral("%1 could not be opened: %2.").arg(app.name, why);
    }
    return QStringLiteral("%1 is opening; it may take a few seconds to appear. You cannot see it or use it: you "
                          "only opened it.").arg(app.name);
}

}

ProgramOpener::ProgramOpener(QObject* parent)
    : AsyncTool(parent), m_lister(installedApps), m_launcher(launchApp) {}

ToolInfo ProgramOpener::info() const {
    return {QStringLiteral("open_programs"), tr("Open programs"),
            tr("Opens the programs installed on this computer when you ask for one: the same ones as in the start "
               "menu. It does not change anything."),
            false, QString(), QStringLiteral("app")};
}

QJsonArray ProgramOpener::declarations() const {
    const auto function = [](const QString& name, const QString& description, const QString& about,
                             const QJsonArray& required) {
        return QJsonObject{
            {QStringLiteral("type"), QStringLiteral("function")},
            {QStringLiteral("function"),
             QJsonObject{{QStringLiteral("name"), name},
                         {QStringLiteral("description"), description},
                         {QStringLiteral("parameters"),
                          QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                      {QStringLiteral("properties"),
                                       QJsonObject{{QStringLiteral("name"),
                                                    QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                                                {QStringLiteral("description"), about}}}}},
                                      {QStringLiteral("required"), required}}}}}};
    };
    return {function(QStringLiteral("open_program"),
                     QStringLiteral("Opens a program installed on this computer, by its name in the start menu "
                                    "(\"Calculator\", \"Steam\", \"Word\"). It cannot open files, folders or web "
                                    "pages, nor pass anything to the program."),
                     QStringLiteral("The program's name, or part of it."), QJsonArray{QStringLiteral("name")}),
            function(QStringLiteral("list_programs"),
                     QStringLiteral("Lists the programs installed on this computer, as they are called in the start "
                                    "menu."),
                     QStringLiteral("Optional: only the programs called like this."), QJsonArray{})};
}

QString ProgramOpener::instructions() const {
    return QStringLiteral(
        "You can open the programs installed on this computer with open_program, by the name they have in the "
        "start menu, and see which there are with list_programs. Open a program only when the person asks for "
        "it. You only open it: you cannot see it, type in it or press its buttons. If several programs match, "
        "nothing is opened and you get their names: choose the one the person means or ask them.\n");
}

ToolActivity ProgramOpener::writing() const {
    return {tr("Looking for the program…"), QStringLiteral("programs")};
}

ToolActivity ProgramOpener::running(const ToolCall& call) const {
    const QString name = call.arguments.value(QLatin1String("name")).toString().trimmed();
    if (call.name == QLatin1String("open_program") && !name.isEmpty())
        return {tr("Opening %1…").arg(name), QStringLiteral("programs")};
    return {tr("Looking at the installed programs…"), QStringLiteral("programs")};
}

ToolActivity ProgramOpener::afterwards() const {
    return {tr("Looking at the result…"), QStringLiteral("programs")};
}

QString ProgramOpener::unavailable() const {
    return QStringLiteral("Error: programs cannot be opened in this conversation: the person has not turned that "
                          "on. Tell them to open it themselves.");
}

void ProgramOpener::run(const ToolCall& call, const ToolContext& context) {
    begin();
    const Back back = backToTool();
    const Lister lister = m_lister;
    const Launcher launcher = m_launcher;
    const int room = context.room;
    work([this, back, call, lister, launcher, room] {
        ToolResult result = resultFor(call);
        QList<InstalledApp> apps = lister();
        apps.erase(std::remove_if(apps.begin(), apps.end(), [](const InstalledApp& app) { return !offered(app); }),
                   apps.end());
        const QString asked = call.arguments.value(QLatin1String("name")).toString().trimmed();
        if (call.name == QLatin1String("list_programs"))
            result.text = listPrograms(apps, asked, room, &result.failed);
        else
            result.text = openProgram(apps, asked, launcher, &result.failed);
        back([this, result] {
            emit finished(result);
        });
    });
}

}
