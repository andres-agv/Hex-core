#include "hexcore/program_downloader.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QStandardPaths>

namespace hexcore {

namespace {

// Lo más grande que se baja.
const qint64 kMaxBytes = 8LL * 1024 * 1024 * 1024;

QMutex g_downloadedMutex;
QStringList g_downloaded;

QString sizeText(qint64 bytes) {
    if (bytes < 0)
        return QStringLiteral("?");
    return QLocale::system().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

QString count(qint64 n) {
    return QLocale::system().toString(n);
}

QString urlArgument(const ToolCall& call) {
    return call.arguments.value(QLatin1String("url")).toString().trimmed();
}

}

void noteDownloaded(const QString& path) {
    QMutexLocker lock(&g_downloadedMutex);
    if (!g_downloaded.contains(path))
        g_downloaded.append(path);
}

QStringList downloadedFiles() {
    QMutexLocker lock(&g_downloadedMutex);
    return g_downloaded;
}

ProgramDownloader::ProgramDownloader(QObject* parent) : ConfirmedTool(parent) {
    m_folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
}

ToolInfo ProgramDownloader::info() const {
    return {QStringLiteral("download_programs"), tr("Download from the web"),
            tr("Downloads a program from GitHub or its official website, or from an address you paste, into your "
               "Downloads folder. First it shows you the file, its size and where it comes from, with a ▶ button: "
               "it always asks, and it does not run anything."),
            true, QStringLiteral("find_programs"), QStringLiteral("download")};
}

QJsonArray ProgramDownloader::declarations() const {
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{{QStringLiteral("name"), QStringLiteral("download_file")},
                     {QStringLiteral("description"),
                      QStringLiteral("Downloads one file from the web into the person's Downloads folder. The person "
                                     "sees the file, its size and its source and downloads it with a button, so call "
                                     "it directly, without asking them yourself first.")},
                     {QStringLiteral("parameters"),
                      QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                  {QStringLiteral("properties"),
                                   QJsonObject{{QStringLiteral("url"),
                                                QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                                            {QStringLiteral("description"),
                                                             QStringLiteral("The exact address of the file: a GitHub "
                                                                            "release asset from github_release, a "
                                                                            "link from the official website, or the "
                                                                            "one the person gave.")}}}}},
                                  {QStringLiteral("required"), QJsonArray{QStringLiteral("url")}}}}}}}};
}

QString ProgramDownloader::instructions() const {
    return QStringLiteral(
        "You can download a file with download_file into the person's Downloads folder. Prefer the system's "
        "catalog (install_program) when it has the program. Otherwise use the program's GitHub releases "
        "(github_release) or a link on its official website; if the person gives you an address, use it as is: "
        "they are responsible for it. Pick the right file for this computer (operating system and processor; "
        "on Windows an .exe or .msi installer, or a portable .zip). The person is asked with a card, so do not "
        "write a question like \"shall I download it?\" first. Downloading does not run anything: to install or "
        "open the file afterwards, use run_command, which asks again.\n");
}

ToolActivity ProgramDownloader::writing() const {
    return {tr("Preparing the download…"), QStringLiteral("programs")};
}

ToolActivity ProgramDownloader::running(const ToolCall& call) const {
    return {tr("Looking at %1…").arg(QUrl(urlArgument(call)).host()), QStringLiteral("programs")};
}

ToolActivity ProgramDownloader::afterwards() const {
    return {tr("Looking at the result…"), QStringLiteral("programs")};
}

QString ProgramDownloader::unavailable() const {
    return QStringLiteral("Error: files cannot be downloaded in this conversation: the person has not turned that on.");
}

QString ProgramDownloader::declined() const {
    return QStringLiteral("The person chose not to download it: nothing was downloaded. Do not propose it again "
                          "unless they ask.");
}

QString ProgramDownloader::cleanName(const QString& name) {
    // Lo de después de la última barra, sin mirar unidades («a:» no lo es).
    QString clean = name.mid(qMax(name.lastIndexOf(QLatin1Char('/')), name.lastIndexOf(QLatin1Char('\\'))) + 1);
    static const QRegularExpression bad(QStringLiteral(R"([<>:"/\\|?*\x00-\x1f])"));
    clean.replace(bad, QStringLiteral("_"));
    clean = clean.trimmed();
    while (clean.endsWith(QLatin1Char('.')))
        clean.chop(1);
    if (clean.isEmpty() || clean == QLatin1String(".."))
        clean = QStringLiteral("download");
    return clean.left(180);
}

QString ProgramDownloader::freeName(const QString& folder, const QString& name) {
    const QDir dir(folder);
    if (!dir.exists(name) && !dir.exists(name + QStringLiteral(".part")))
        return dir.filePath(name);
    // La extensión es lo de tras el último punto, o las dos últimas en los
    // comprimidos dobles («setup.tar.gz»): «maven-3.9.9-bin (1).zip», no
    // «maven-3 (1).9.9-bin.zip».
    static const QRegularExpression extension(QStringLiteral(R"((\.tar)?\.[A-Za-z0-9]{1,5}$)"));
    const QRegularExpressionMatch found = extension.match(name);
    const qsizetype at = found.hasMatch() && found.capturedStart() > 0 ? found.capturedStart() : name.size();
    const QString base = name.left(at);
    const QString suffix = name.mid(at);
    for (int n = 1; n < 1000; ++n) {
        const QString candidate = QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(suffix);
        if (!dir.exists(candidate) && !dir.exists(candidate + QStringLiteral(".part")))
            return dir.filePath(candidate);
    }
    return dir.filePath(name);
}

bool ProgramDownloader::prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) {
    m_url = QUrl(urlArgument(call), QUrl::StrictMode);
    m_name.clear();
    m_size = -1;
    m_expectedSha.clear();
    m_repo.clear();
    m_savedPath.clear();
    m_saved = {};
    if (!m_url.isValid() || (m_url.scheme() != QLatin1String("https") && m_url.scheme() != QLatin1String("http"))
        || m_url.host().isEmpty()) {
        *error = QStringLiteral("Error: download_file needs the full http or https address of a file.");
        return false;
    }
    QStringList lines;
    QStringList dangers;
    if (m_url.scheme() == QLatin1String("http"))
        dangers.append(tr("The address is not https: what downloads could be changed on the way."));

    // De una versión de GitHub: el repositorio, la versión y el archivo, de su API.
    const GitHubAssetUrl asset = gitHubAssetUrl(m_url);
    QString gitHubLine;
    if (asset.valid()) {
        QString why;
        const GitHubRepoInfo repo = parseGitHubRepo(gitHubApi(QStringLiteral("repos/") + asset.repo, &why, work.stop));
        const GitHubRelease release = parseGitHubRelease(
            gitHubApi(QStringLiteral("repos/%1/releases/tags/%2").arg(asset.repo, QString::fromUtf8(QUrl::toPercentEncoding(asset.tag))),
                      &why, work.stop));
        m_repo = repo.fullName.isEmpty() ? asset.repo : repo.fullName;
        for (const GitHubAsset& file : release.assets)
            if (file.name == asset.name) {
                m_name = file.name;
                m_size = file.size;
                m_expectedSha = file.sha256;
                gitHubLine = tr("GitHub: %1 · ★ %2 · version %3 · downloaded %4 times")
                                 .arg(m_repo, count(repo.stars), release.tag, count(file.downloads));
            }
        if (gitHubLine.isEmpty())
            gitHubLine = tr("GitHub: %1 · version %2 (GitHub does not list this file)").arg(m_repo, asset.tag);
        if (repo.archived)
            dangers.append(tr("The repository is archived: nobody maintains it any more."));
    }

    // Lo que contesta la dirección: adónde lleva y qué es, sin bajarlo.
    const WebAnswer probe = webGet(m_url, 0, {}, work.stop);
    if (!probe.error.isEmpty() && probe.error != QLatin1String("stopped")) {
        *error = QStringLiteral("Error: the file could not be reached (%1). Nothing was downloaded.").arg(probe.error);
        return false;
    }
    if (probe.contentType == QLatin1String("text/html") || probe.contentType == QLatin1String("application/xhtml+xml")) {
        *error = QStringLiteral("Error: that address is a web page, not a file: nothing was downloaded. Read the page "
                                "or use github_release, and use the address of the file itself.");
        return false;
    }
    if (probe.downgraded)
        dangers.append(tr("It redirects from https to plain http on the way."));
    if (m_name.isEmpty())
        m_name = !probe.fileName.isEmpty() ? probe.fileName : probe.url.fileName(QUrl::FullyDecoded);
    m_name = cleanName(m_name);
    if (m_size < 0)
        m_size = probe.length;
    if (m_size > kMaxBytes) {
        *error = QStringLiteral("Error: the file is %1, more than the 8 GB that can be downloaded here.").arg(sizeText(m_size));
        return false;
    }
    m_savedPath = freeName(m_folder, m_name);

    ask->title = tr("Download this file?");
    lines.append(QStringLiteral("%1 · %2").arg(m_name, m_size >= 0 ? sizeText(m_size) : tr("size unknown")));
    QString from = tr("From: %1").arg(m_url.host());
    QStringList hosts = probe.hops;
    hosts.removeDuplicates();
    hosts.removeAll(m_url.host());
    if (!hosts.isEmpty())
        from += QStringLiteral(" → ") + hosts.join(QStringLiteral(" → "));
    lines.append(from);
    if (!gitHubLine.isEmpty())
        lines.append(gitHubLine);
    lines.append(tr("It is saved in %1. Nothing is run.").arg(QDir::toNativeSeparators(QFileInfo(m_savedPath).absolutePath())));
    ask->text = lines.join(QLatin1Char('\n'));
    ask->command = m_url.toString();
    ask->danger = dangers.join(QLatin1Char(' '));
    ask->accept = tr("▶ Download");
    ask->decline = tr("Do not download");
    return true;
}

QString ProgramDownloader::perform(const ToolCall&, const Work& work, bool* failed) {
    const QString name = m_name;
    int shown = -1;
    work.say(tr("Downloading %1…").arg(name));
    m_saved = webSave(m_url, m_savedPath, kMaxBytes, work.stop, [&](qint64 done, qint64 total) {
        const qint64 whole = total > 0 ? total : m_size;
        if (whole <= 0)
            return;
        const int percent = int(done * 100 / whole);
        if (percent != shown) {
            shown = percent;
            work.say(tr("Downloading %1… %2%").arg(name).arg(percent));
        }
    });
    if (m_saved.stopped) {
        *failed = true;
        return QStringLiteral("The person stopped the download of %1: nothing was kept.").arg(name);
    }
    if (!m_saved.error.isEmpty()) {
        *failed = true;
        return QStringLiteral("Error: %1 could not be downloaded (%2). Nothing was kept.").arg(name, m_saved.error);
    }
    if (!m_expectedSha.isEmpty() && QString::fromLatin1(m_saved.sha256) != m_expectedSha) {
        QFile::remove(m_savedPath);
        *failed = true;
        m_saved.error = QStringLiteral("checksum");
        return QStringLiteral("Error: the downloaded %1 does not match the SHA-256 that GitHub publishes for it, so "
                              "it was deleted. Tell the person; do not try other copies of it.").arg(name);
    }
    noteDownloaded(m_savedPath);
    QString text = QStringLiteral("Downloaded %1 (%2) to %3.\nSHA-256: %4")
                       .arg(name, sizeText(m_saved.size), QDir::toNativeSeparators(m_savedPath), QString::fromLatin1(m_saved.sha256));
    text += m_expectedSha.isEmpty() ? QStringLiteral(" (the source publishes no checksum to compare with).")
                                    : QStringLiteral(" (it matches the one GitHub publishes).");
    text += QStringLiteral("\nThe person sees the file under your answer. It has not been run: to install or open it, "
                           "use run_command if the person wants, which asks them again.");
    return text;
}

void ProgramDownloader::performed(const ToolCall&, ToolResult* result) {
    if (result->failed || m_saved.size <= 0)
        return;
    result->extra.insert(QStringLiteral("file"),
                         QJsonObject{{QStringLiteral("url"), QUrl::fromLocalFile(m_savedPath).toString()},
                                     {QStringLiteral("name"), QFileInfo(m_savedPath).fileName()},
                                     {QStringLiteral("size"), double(m_saved.size)},
                                     {QStringLiteral("type"), QString()}});
}

}
