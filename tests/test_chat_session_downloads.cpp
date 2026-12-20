// Descargar programas de la web: lo que se lee de GitHub, la tarjeta (de dónde
// viene, en rojo si no es https), la huella comprobada, y que abrir lo bajado
// sale en rojo. Lo de verdad, contra GitHub: si no hay red, se salta.
#include "chat_session_fixture.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>

#include "hexcore/command_runner.hpp"
#include "hexcore/program_downloader.hpp"
#include "hexcore/program_installer.hpp"
#include "hexcore/web_fetch.hpp"

using hexcore::GitHubRelease;
using hexcore::ProgramDownloader;
using hexcore::ToolCall;
using hexcore::ToolPermission;
using hexcore::ToolResult;

namespace {

ToolCall callOf(const QString& name, const QJsonObject& arguments) {
    ToolCall call;
    call.id = QStringLiteral("c1");
    call.name = name;
    call.arguments = arguments;
    return call;
}

}

class ChatSessionDownloadsTest : public QObject {
    Q_OBJECT

private slots:
    // Lo que se escribe para nombrar un repositorio, y lo que da su API.
    void gitHubSeLee() {
        QCOMPARE(hexcore::gitHubRepo(QStringLiteral("obsproject/obs-studio")), QStringLiteral("obsproject/obs-studio"));
        QCOMPARE(hexcore::gitHubRepo(QStringLiteral("https://github.com/obsproject/obs-studio/releases")),
                 QStringLiteral("obsproject/obs-studio"));
        QCOMPARE(hexcore::gitHubRepo(QStringLiteral("github.com/jqlang/jq.git")), QStringLiteral("jqlang/jq"));
        QVERIFY(hexcore::gitHubRepo(QStringLiteral("https://gitlab.com/a/b")).isEmpty());
        QVERIFY(hexcore::gitHubRepo(QStringLiteral("solo-un-nombre")).isEmpty());
        QVERIFY(hexcore::gitHubRepo(QStringLiteral("a/b; rm -rf")).isEmpty());

        const auto asset = hexcore::gitHubAssetUrl(
            QUrl(QStringLiteral("https://github.com/jqlang/jq/releases/download/jq-1.8.1/jq-windows-amd64.exe")));
        QVERIFY(asset.valid());
        QCOMPARE(asset.repo, QStringLiteral("jqlang/jq"));
        QCOMPARE(asset.tag, QStringLiteral("jq-1.8.1"));
        QCOMPARE(asset.name, QStringLiteral("jq-windows-amd64.exe"));
        QVERIFY(!hexcore::gitHubAssetUrl(QUrl(QStringLiteral("https://github.com/jqlang/jq/releases"))).valid());

        const GitHubRelease release = hexcore::parseGitHubRelease(QJsonObject{
            {"tag_name", "v2.0"}, {"name", "Dos"}, {"published_at", "2026-12-01T10:00:00Z"},
            {"assets", QJsonArray{QJsonObject{{"name", "app.exe"}, {"size", 1048576}, {"download_count", 1234},
                                              {"browser_download_url", "https://github.com/a/b/releases/download/v2.0/app.exe"},
                                              {"digest", "sha256:ABCDEF"}}}}});
        QCOMPARE(release.tag, QStringLiteral("v2.0"));
        QCOMPARE(release.assets.size(), 1);
        QCOMPARE(release.assets.first().size, 1048576);
        QCOMPARE(release.assets.first().downloads, 1234);
        QCOMPARE(release.assets.first().sha256, QStringLiteral("abcdef"));
        const auto repo = hexcore::parseGitHubRepo(QJsonObject{
            {"full_name", "a/b"}, {"stargazers_count", 4200}, {"archived", true},
            {"license", QJsonObject{{"spdx_id", "NOASSERTION"}, {"name", "Other"}}}});
        QCOMPARE(repo.stars, 4200);
        QVERIFY(repo.archived);
        QCOMPARE(repo.license, QStringLiteral("Other"));
    }

    // El nombre con que se guarda: sin carpetas ni signos raros, y sin pisar.
    void elNombreNoPisaNada() {
        QCOMPARE(ProgramDownloader::cleanName(QStringLiteral("../../setup.exe")), QStringLiteral("setup.exe"));
        QCOMPARE(ProgramDownloader::cleanName(QStringLiteral("a:b?.zip")), QStringLiteral("a_b_.zip"));
        QCOMPARE(ProgramDownloader::cleanName(QString()), QStringLiteral("download"));
        QTemporaryDir dir;
        QCOMPARE(QFileInfo(ProgramDownloader::freeName(dir.path(), QStringLiteral("x.tar.gz"))).fileName(),
                 QStringLiteral("x.tar.gz"));
        QFile taken(dir.filePath(QStringLiteral("x.tar.gz")));
        QVERIFY(taken.open(QIODevice::WriteOnly));
        taken.close();
        QCOMPARE(QFileInfo(ProgramDownloader::freeName(dir.path(), QStringLiteral("x.tar.gz"))).fileName(),
                 QStringLiteral("x (1).tar.gz"));
        // Con puntos en el nombre, el número va antes de la extensión.
        QFile maven(dir.filePath(QStringLiteral("apache-maven-3.9.9-bin.zip")));
        QVERIFY(maven.open(QIODevice::WriteOnly));
        maven.close();
        QCOMPARE(QFileInfo(ProgramDownloader::freeName(dir.path(), QStringLiteral("apache-maven-3.9.9-bin.zip"))).fileName(),
                 QStringLiteral("apache-maven-3.9.9-bin (1).zip"));
    }

    // Abrir lo que se acaba de bajar sale en rojo: nunca va solo.
    void abrirLoBajadoSaleEnRojo() {
        QVERIFY(hexcore::CommandRunner::danger(QStringLiteral("Start-Process .\\instalador-raro.exe")).isEmpty());
        hexcore::noteDownloaded(QDir::temp().filePath(QStringLiteral("instalador-raro.exe")));
        QVERIFY(!hexcore::CommandRunner::danger(QStringLiteral("Start-Process .\\Instalador-Raro.exe")).isEmpty());
        QVERIFY(hexcore::CommandRunner::danger(QStringLiteral("Get-Date")).isEmpty());
    }

    // Ni de casa ni lo que no es web: se dice que no antes de preguntar.
    void deCasaNoSeBaja() {
        QTemporaryDir dir;
        ProgramDownloader tool;
        tool.setFolder(dir.path());
        ToolResult got;
        bool done = false;
        bool asked = false;
        connect(&tool, &ProgramDownloader::finished, this, [&](const ToolResult& r) { got = r; done = true; });
        connect(&tool, &ProgramDownloader::permissionNeeded, this, [&](const ToolPermission&) { asked = true; });
        for (const char* url : {"http://localhost:8080/x.exe", "http://192.168.1.10/x.exe", "ftp://example.com/x.exe"}) {
            done = false;
            tool.run(callOf(QStringLiteral("download_file"), {{"url", QString::fromLatin1(url)}}), {});
            QTRY_VERIFY_WITH_TIMEOUT(done, 20000);
            QVERIFY2(got.failed, url);
            QVERIFY(!asked);
        }
        QVERIFY(QDir(dir.path()).entryList(QDir::Files).isEmpty());
    }

    // De verdad: lo que ofrece la última versión de jq en GitHub, y bajar su
    // archivo más pequeño con la tarjeta, comprobando la huella que publica.
    void deGitHubDeVerdad() {
        QString why;
        const QJsonObject latest = hexcore::gitHubApi(QStringLiteral("repos/jqlang/jq/releases/latest"), &why);
        if (latest.isEmpty())
            QSKIP(qPrintable(QStringLiteral("Sin GitHub ahora: ") + why));
        const GitHubRelease release = hexcore::parseGitHubRelease(latest);
        hexcore::GitHubAsset smallest;
        for (const auto& asset : release.assets)
            if (!asset.sha256.isEmpty() && (smallest.url.isEmpty() || asset.size < smallest.size))
                smallest = asset;
        if (smallest.url.isEmpty())
            QSKIP("La versión no trae huellas.");

        hexcore::ProgramFinder finder;
        ToolResult found;
        bool listed = false;
        connect(&finder, &hexcore::ProgramFinder::finished, this, [&](const ToolResult& r) { found = r; listed = true; });
        finder.run(callOf(QStringLiteral("github_release"), {{"repo", "https://github.com/jqlang/jq"}}), {});
        QTRY_VERIFY_WITH_TIMEOUT(listed, 60000);
        QVERIFY2(found.text.contains(QStringLiteral("Repository jqlang/jq")), qPrintable(found.text));
        QVERIFY2(found.text.contains(smallest.url), qPrintable(found.text));

        QTemporaryDir dir;
        ProgramDownloader tool;
        tool.setFolder(dir.path());
        ToolResult got;
        ToolPermission asked;
        bool done = false;
        connect(&tool, &ProgramDownloader::finished, this, [&](const ToolResult& r) { got = r; done = true; });
        connect(&tool, &ProgramDownloader::permissionNeeded, this, [&](const ToolPermission& p) { asked = p; });
        tool.run(callOf(QStringLiteral("download_file"), {{"url", smallest.url}}), {});
        QTRY_VERIFY_WITH_TIMEOUT(!asked.title.isEmpty() || done, 60000);
        QVERIFY2(!done, qPrintable(got.text));
        QCOMPARE(asked.command, smallest.url);
        QVERIFY(asked.danger.isEmpty());
        QVERIFY2(asked.text.contains(QStringLiteral("jqlang/jq")) && asked.text.contains(QStringLiteral("★")),
                 qPrintable(asked.text));
        QVERIFY(asked.text.contains(smallest.name));
        QVERIFY(!asked.safe);
        tool.permit(true);
        QTRY_VERIFY_WITH_TIMEOUT(done, 120000);
        QVERIFY2(!got.failed, qPrintable(got.text));
        QVERIFY2(got.text.contains(QStringLiteral("matches")), qPrintable(got.text));
        const QString saved = dir.filePath(smallest.name);
        QVERIFY(QFileInfo::exists(saved));
        QCOMPARE(QFileInfo(saved).size(), smallest.size);
        QVERIFY(!QFileInfo::exists(saved + QStringLiteral(".part")));
        QCOMPARE(QUrl(got.extra.value(QStringLiteral("file")).toObject().value(QStringLiteral("url")).toString()).toLocalFile(),
                 saved);
        // Y abrirlo, en rojo.
        QVERIFY(!hexcore::CommandRunner::danger(QStringLiteral("& '%1'").arg(saved)).isEmpty());
    }
};

QTEST_MAIN(ChatSessionDownloadsTest)
#include "test_chat_session_downloads.moc"
