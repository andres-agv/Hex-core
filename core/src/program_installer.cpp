#include "hexcore/program_installer.hpp"

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QLocale>
#include <QUrl>

#include "hexcore/web_fetch.hpp"

namespace hexcore {

namespace {

// Lo que tarda como mucho buscar o mirar una ficha, e instalar.
const qint64 kAskMs = 90 * 1000;
const qint64 kInstallMs = 30 * 60 * 1000;
// Cuántos resultados de una búsqueda.
const int kMaxHits = 15;
// Cuánto del final de lo que escribe el instalador.
const int kTailChars = 4000;

QString noManager() {
#ifdef Q_OS_WIN
    return QStringLiteral("Error: winget is not on this computer, so programs cannot be searched or installed "
                          "from here. Tell the person to install \"App Installer\" from the Microsoft Store.");
#else
    return QStringLiteral("Error: flatpak is not on this computer, so programs cannot be searched or installed "
                          "from here. Tell the person to install flatpak with their system's package manager.");
#endif
}

QString catalogName(const QString& manager) {
    return manager == QLatin1String("flatpak") ? QStringLiteral("Flathub") : QStringLiteral("winget");
}

CatalogRun details(const QString& manager, const QString& id, const std::shared_ptr<std::atomic_bool>& stop) {
    if (manager == QLatin1String("flatpak"))
        return runCatalog(QStringLiteral("flatpak"), {QStringLiteral("remote-info"), QStringLiteral("flathub"), id}, kAskMs, stop);
    return runCatalog(QStringLiteral("winget"),
                      {QStringLiteral("show"), QStringLiteral("--id"), id, QStringLiteral("--exact"),
                       QStringLiteral("--accept-source-agreements"), QStringLiteral("--disable-interactivity")},
                      kAskMs, stop);
}

PackageInfo parsed(const QString& manager, const QString& output) {
    return manager == QLatin1String("flatpak") ? parseFlatpakInfo(output) : parseWingetShow(output);
}

QString hostOf(const QString& url) {
    const QString host = QUrl(url).host();
    return host.isEmpty() ? url : host;
}

// La ficha como la lee el modelo.
QString describe(const PackageInfo& info, const QString& manager) {
    QString text = QStringLiteral("%1 [%2], version %3, in %4.\n")
                       .arg(info.name, info.id, info.version.isEmpty() ? QStringLiteral("?") : info.version,
                            catalogName(manager));
    if (!info.publisher.isEmpty())
        text += QStringLiteral("Publisher: %1\n").arg(info.publisher);
    if (!info.homepage.isEmpty())
        text += QStringLiteral("Website: %1\n").arg(info.homepage);
    if (!info.license.isEmpty())
        text += QStringLiteral("License: %1\n").arg(info.license);
    if (!info.installerUrl.isEmpty())
        text += QStringLiteral("Downloads from: %1\n").arg(hostOf(info.installerUrl));
    if (!info.description.isEmpty())
        text += QStringLiteral("Description: %1\n").arg(info.description.left(800));
    return text.trimmed();
}

// Lo que ofrece la última versión de un proyecto de GitHub, para el modelo.
QString gitHubText(const QString& asked, const std::shared_ptr<std::atomic_bool>& stop, bool* failed) {
    const QString repoName = gitHubRepo(asked);
    if (repoName.isEmpty()) {
        *failed = true;
        return QStringLiteral("Error: «%1» is not a GitHub repository. Give it as owner/name or its github.com address.").arg(asked);
    }
    QString why;
    const QJsonObject repoJson = gitHubApi(QStringLiteral("repos/") + repoName, &why, stop);
    if (repoJson.isEmpty()) {
        *failed = true;
        return QStringLiteral("Error: the repository %1 could not be read (%2).").arg(repoName, why);
    }
    const GitHubRepoInfo repo = parseGitHubRepo(repoJson);
    const QLocale c = QLocale::c();
    QString text = QStringLiteral("Repository %1: %2\nStars: %3. License: %4. Last change: %5.%6%7\n")
                       .arg(repo.fullName, repo.description.isEmpty() ? QStringLiteral("(no description)") : repo.description,
                            c.toString(repo.stars), repo.license.isEmpty() ? QStringLiteral("none stated") : repo.license,
                            repo.pushed.left(10),
                            repo.homepage.isEmpty() ? QString() : QStringLiteral(" Website: ") + repo.homepage + QLatin1Char('.'),
                            repo.archived ? QStringLiteral(" ARCHIVED: nobody maintains it any more.") : QString());
    const QJsonObject releaseJson = gitHubApi(QStringLiteral("repos/%1/releases/latest").arg(repo.fullName), &why, stop);
    if (releaseJson.isEmpty()) {
        text += QStringLiteral("It has no published release (%1): there is no ready-made file to download; it "
                               "would have to be built from its source code.").arg(why);
        return text;
    }
    const GitHubRelease release = parseGitHubRelease(releaseJson);
    text += QStringLiteral("Latest release: %1%2, published %3.\n")
                .arg(release.tag, release.name.isEmpty() || release.name == release.tag ? QString() : QStringLiteral(" (") + release.name + QLatin1Char(')'),
                     release.published.left(10));
    if (release.assets.isEmpty()) {
        text += QStringLiteral("It has no files attached, only its source code.");
        return text;
    }
    text += QStringLiteral("| file | size | downloads | address |\n|---|---|---|---|\n");
    for (const GitHubAsset& asset : release.assets)
        text += QStringLiteral("| %1 | %2 | %3 | %4 |\n")
                    .arg(asset.name, c.formattedDataSize(asset.size, 1, QLocale::DataSizeTraditionalFormat),
                         c.toString(asset.downloads), asset.url);
    text += QStringLiteral("To download one, use download_file with its address.");
    return text;
}

QString idArgument(const ToolCall& call) {
    return call.arguments.value(QLatin1String("id")).toString().trimmed();
}

}

// ---- Buscar ----

ProgramFinder::ProgramFinder(QObject* parent) : AsyncTool(parent) {}

ToolInfo ProgramFinder::info() const {
    return {QStringLiteral("find_programs"), tr("Search programs"),
            tr("Finds programs to install in the system's catalog (winget on Windows, Flathub on Linux) and tells "
               "where each one comes from: publisher, website and license. It only reads."),
            false, QString(), QStringLiteral("package")};
}

QJsonArray ProgramFinder::declarations() const {
    const auto function = [](const char* name, const QString& description, const char* argument,
                             const QString& argumentDescription) {
        return QJsonObject{
            {QStringLiteral("type"), QStringLiteral("function")},
            {QStringLiteral("function"),
             QJsonObject{{QStringLiteral("name"), QLatin1String(name)},
                         {QStringLiteral("description"), description},
                         {QStringLiteral("parameters"),
                          QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                      {QStringLiteral("properties"),
                                       QJsonObject{{QLatin1String(argument),
                                                    QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                                                {QStringLiteral("description"), argumentDescription}}}}},
                                      {QStringLiteral("required"), QJsonArray{QLatin1String(argument)}}}}}}};
    };
    return {function("search_programs",
                     QStringLiteral("Searches the system's catalog of programs to install (winget on Windows, "
                                    "Flathub on Linux). Returns name, id, version and source of each match."),
                     "query", QStringLiteral("The program's name, as its makers call it (usually in English): "
                                             "\"vlc\", \"obs studio\", \"7-zip\".")),
            function("program_details",
                     QStringLiteral("The catalog's card of one program: publisher, website, license, where the "
                                    "installer downloads from, and description."),
                     "id", QStringLiteral("The exact id that search_programs gave, such as VideoLAN.VLC.")),
            function("github_release",
                     QStringLiteral("The latest release of a program on GitHub: the repository (description, stars, "
                                    "license, last change) and the files of its latest version, with size, "
                                    "downloads and address."),
                     "repo", QStringLiteral("The repository as owner/name (such as obsproject/obs-studio) or its "
                                            "GitHub address."))};
}

QString ProgramFinder::instructions() const {
    return QStringLiteral(
        "You can search programs to install with search_programs and see where one comes from with "
        "program_details. The catalog has many programs with similar names: pick the official one (its id "
        "usually starts with the maker's name, like VideoLAN.VLC or OBSProject.OBSStudio) and, if unsure, check "
        "program_details before offering it. Say which one it is and who publishes it. To install it, use "
        "install_program if you have it; never download installers from the web when the catalog has the "
        "program. When it is not in the catalog, github_release tells what the latest version of a GitHub "
        "project offers: check that the repository is the official one (the owner is the maker, it has many "
        "stars) before offering its files.\n");
}

ToolActivity ProgramFinder::writing() const {
    return {tr("Looking in the catalog…"), QStringLiteral("programs")};
}

ToolActivity ProgramFinder::running(const ToolCall& call) const {
    if (call.name == QLatin1String("program_details"))
        return {tr("Reading the card of %1…").arg(idArgument(call)), QStringLiteral("programs")};
    if (call.name == QLatin1String("github_release"))
        return {tr("Looking at GitHub…"), QStringLiteral("programs")};
    return {tr("Searching programs…"), QStringLiteral("programs")};
}

ToolActivity ProgramFinder::afterwards() const {
    return {tr("Looking at the result…"), QStringLiteral("programs")};
}

QString ProgramFinder::unavailable() const {
    return QStringLiteral("Error: programs cannot be searched in this conversation: the person has not turned that on.");
}

void ProgramFinder::run(const ToolCall& call, const ToolContext&) {
    const Stop stop = begin();
    const Back back = backToTool();
    work([this, back, call, stop] {
        ToolResult result = resultFor(call);
        const QString manager = packageManager();
        if (call.name == QLatin1String("github_release")) {
            result.text = gitHubText(call.arguments.value(QLatin1String("repo")).toString(), stop, &result.failed);
        } else if (manager.isEmpty()) {
            result.failed = true;
            result.text = noManager();
        } else if (call.name == QLatin1String("program_details")) {
            const QString id = idArgument(call);
            if (!ProgramInstaller::validId(id)) {
                result.failed = true;
                result.text = QStringLiteral("Error: «%1» is not an id. Use the exact id that search_programs gave.").arg(id);
            } else {
                const CatalogRun run = details(manager, id, stop);
                const PackageInfo info = parsed(manager, run.output);
                if (info.id.isEmpty()) {
                    result.failed = true;
                    result.text = QStringLiteral("Error: %1 has no program with the id %2. Search it with "
                                                 "search_programs and use the id it gives.")
                                      .arg(catalogName(manager), id);
                } else {
                    result.text = describe(info, manager);
                }
            }
        } else {
            const QString query = call.arguments.value(QLatin1String("query")).toString().trimmed();
            if (query.isEmpty()) {
                result.failed = true;
                result.text = QStringLiteral("Error: query is empty. Put the program's name in query.");
            } else {
                const CatalogRun run =
                    manager == QLatin1String("flatpak")
                        ? runCatalog(QStringLiteral("flatpak"),
                                     {QStringLiteral("search"), QStringLiteral("--columns=name,application,version,remotes"), query},
                                     kAskMs, stop)
                        : runCatalog(QStringLiteral("winget"),
                                     {QStringLiteral("search"), query, QStringLiteral("--accept-source-agreements"),
                                      QStringLiteral("--disable-interactivity")},
                                     kAskMs, stop);
                const QList<PackageHit> hits =
                    manager == QLatin1String("flatpak") ? parseFlatpakSearch(run.output) : parseWingetSearch(run.output);
                if (!run.started) {
                    result.failed = true;
                    result.text = QStringLiteral("Error: %1 could not start: %2.").arg(manager, run.error);
                } else if (hits.isEmpty()) {
                    result.text = QStringLiteral("No program found for «%1» in %2. Try another name: the product's "
                                                 "own name, usually in English.")
                                      .arg(query, catalogName(manager));
                } else {
                    result.text = QStringLiteral("Programs found in %1 for «%2»%3:\n| name | id | version | source |\n|---|---|---|---|\n")
                                      .arg(catalogName(manager), query,
                                           hits.size() > kMaxHits ? QStringLiteral(" (the first %1 of %2)").arg(kMaxHits).arg(hits.size())
                                                                  : QString());
                    for (qsizetype i = 0; i < hits.size() && i < kMaxHits; ++i)
                        result.text += QStringLiteral("| %1 | %2 | %3 | %4 |\n")
                                           .arg(hits.at(i).name, hits.at(i).id, hits.at(i).version, hits.at(i).source);
                }
            }
        }
        back([this, result] { emit finished(result); });
    });
}

// ---- Instalar ----

ProgramInstaller::ProgramInstaller(QObject* parent) : ConfirmedTool(parent) {}

ToolInfo ProgramInstaller::info() const {
    return {QStringLiteral("install_programs"), tr("Install programs"),
            tr("Installs the program you choose from the system's catalog. First it shows you which one, who "
               "publishes it and where it downloads from, with a ▶ button: it always asks."),
            true, QStringLiteral("find_programs"), QStringLiteral("package")};
}

QJsonArray ProgramInstaller::declarations() const {
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{{QStringLiteral("name"), QStringLiteral("install_program")},
                     {QStringLiteral("description"),
                      QStringLiteral("Installs a program from the system's catalog by its exact id. The person sees "
                                     "which one and where it comes from and installs it with a button, so call it "
                                     "directly, without asking them yourself first.")},
                     {QStringLiteral("parameters"),
                      QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                  {QStringLiteral("properties"),
                                   QJsonObject{{QStringLiteral("id"),
                                                QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                                            {QStringLiteral("description"),
                                                             QStringLiteral("The exact id from search_programs.")}}}}},
                                  {QStringLiteral("required"), QJsonArray{QStringLiteral("id")}}}}}}}};
}

QString ProgramInstaller::instructions() const {
    return QStringLiteral(
        "You can install programs with install_program, by the exact id from search_programs. One program per "
        "call. The person is asked with a card that shows the program and an Install button, so when they want "
        "it installed, call install_program right away: do not write a question like \"shall I install it?\" "
        "first, and do not say it is installed before the result comes back. When it finishes, say whether it "
        "installed; if it failed, say why from its output.\n");
}

ToolActivity ProgramInstaller::writing() const {
    return {tr("Preparing the installation…"), QStringLiteral("programs")};
}

ToolActivity ProgramInstaller::running(const ToolCall& call) const {
    return {tr("Reading the card of %1…").arg(idArgument(call)), QStringLiteral("programs")};
}

ToolActivity ProgramInstaller::afterwards() const {
    return {tr("Looking at the result…"), QStringLiteral("programs")};
}

QString ProgramInstaller::unavailable() const {
    return QStringLiteral("Error: programs cannot be installed in this conversation: the person has not turned that on.");
}

QString ProgramInstaller::declined() const {
    return QStringLiteral("The person chose not to install it: nothing was installed. Do not propose it again "
                          "unless they ask.");
}

bool ProgramInstaller::validId(const QString& id) {
    static const QRegularExpression pattern(QStringLiteral(R"(^[A-Za-z0-9][A-Za-z0-9._+\-]{0,127}$)"));
    return pattern.match(id).hasMatch();
}

QStringList ProgramInstaller::installCommand(const QString& manager, const QString& id) {
    if (manager == QLatin1String("flatpak"))
        return {QStringLiteral("flatpak"), QStringLiteral("install"), QStringLiteral("--user"), QStringLiteral("-y"),
                QStringLiteral("--noninteractive"), QStringLiteral("flathub"), id};
    return {QStringLiteral("winget"), QStringLiteral("install"), QStringLiteral("--id"), id, QStringLiteral("--exact"),
            QStringLiteral("--silent"), QStringLiteral("--accept-package-agreements"),
            QStringLiteral("--accept-source-agreements"), QStringLiteral("--disable-interactivity")};
}

bool ProgramInstaller::prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) {
    const QString id = idArgument(call);
    m_manager = packageManager();
    if (m_manager.isEmpty()) {
        *error = noManager();
        return false;
    }
    if (!validId(id)) {
        *error = QStringLiteral("Error: «%1» is not an id. Use the exact id that search_programs gave.").arg(id);
        return false;
    }
    const CatalogRun run = details(m_manager, id, work.stop);
    m_info = parsed(m_manager, run.output);
    if (m_info.id.isEmpty()) {
        *error = QStringLiteral("Error: %1 has no program with the id %2: nothing was installed. Search it with "
                                "search_programs and use the id it gives.")
                     .arg(catalogName(m_manager), id);
        return false;
    }
    m_command = installCommand(m_manager, m_info.id);
    ask->title = tr("Install this program?");
    QStringList lines;
    lines.append(QStringLiteral("%1 %2").arg(m_info.name, m_info.version).trimmed() +
                 (m_info.publisher.isEmpty() ? QString() : QStringLiteral(" · ") + m_info.publisher));
    if (!m_info.homepage.isEmpty())
        lines.append(tr("Website: %1").arg(m_info.homepage));
    if (!m_info.license.isEmpty())
        lines.append(tr("License: %1").arg(m_info.license));
    if (!m_info.installerUrl.isEmpty())
        lines.append(tr("Downloads from: %1").arg(hostOf(m_info.installerUrl)));
#ifdef Q_OS_WIN
    lines.append(tr("If the installer needs administrator rights, Windows will ask you."));
#endif
    ask->text = lines.join(QLatin1Char('\n'));
    ask->command = m_command.join(QLatin1Char(' '));
    ask->accept = tr("▶ Install");
    ask->decline = tr("Do not install");
    return true;
}

QString ProgramInstaller::perform(const ToolCall&, const Work& work, bool* failed) {
    m_output.clear();
    m_exitCode = -1;
    m_ended.clear();
    const QString name = m_info.name;
    int shown = -2;
    work.say(tr("Installing %1…").arg(name));
    const CatalogRun run = runCatalog(m_command.first(), m_command.mid(1), kInstallMs, work.stop,
                                      [&](const QString& chunk) {
                                          const int percent = progressPercent(chunk);
                                          if (percent >= 0 && percent != shown) {
                                              shown = percent;
                                              work.say(tr("Installing %1… %2%").arg(name).arg(percent));
                                          }
                                      });
    m_output = run.output.size() > kTailChars ? QStringLiteral("…") + run.output.right(kTailChars) : run.output;
    m_exitCode = run.exitCode;
    if (!run.started) {
        m_ended = QStringLiteral("error");
        *failed = true;
        return QStringLiteral("Error: the installer could not start: %1. Nothing was installed.").arg(run.error);
    }
    m_ended = run.stopped ? QStringLiteral("stopped") : run.timedOut ? QStringLiteral("timeout") : QString();
    *failed = run.stopped || run.timedOut || run.exitCode != 0;
    QString text;
    if (run.stopped)
        text = QStringLiteral("The person stopped the installation of %1 before it finished; it may be half done.").arg(name);
    else if (run.timedOut)
        text = QStringLiteral("The installation of %1 was stopped after %2 minutes without finishing.").arg(name).arg(kInstallMs / 60000);
    else if (run.exitCode == 0)
        text = QStringLiteral("%1 was installed (exit code 0).").arg(name);
    else
        text = QStringLiteral("The installation of %1 ended with exit code %2: it did not install, or it was "
                              "already installed. Read its output.")
                   .arg(name)
                   .arg(run.exitCode);
    text += m_output.isEmpty() ? QString() : QStringLiteral(" Its output:\n```\n%1\n```").arg(m_output);
    text += QStringLiteral("\nThe person sees the command and its output in the chat.");
    return text;
}

void ProgramInstaller::performed(const ToolCall&, ToolResult* result) {
    QJsonObject command{{QStringLiteral("command"), m_command.join(QLatin1Char(' '))},
                        {QStringLiteral("output"), m_output},
                        {QStringLiteral("exit"), m_exitCode},
                        {QStringLiteral("failed"), result->failed}};
    if (!m_ended.isEmpty())
        command.insert(QStringLiteral("ended"), m_ended);
    result->extra.insert(QStringLiteral("command"), command);
}

}
