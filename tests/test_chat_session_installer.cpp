// Buscar e instalar programas del catálogo del sistema (winget, Flathub): lo
// que escriben, leído con texto real capturado, y la tarjeta de instalar, que
// enseña de dónde viene y pregunta siempre.
#include "chat_session_fixture.hpp"

#include <QJsonDocument>
#include <QJsonObject>

#include "hexcore/package_catalog.hpp"
#include "hexcore/program_installer.hpp"

using hexcore::PackageHit;
using hexcore::PackageInfo;
using hexcore::ProgramInstaller;
using hexcore::packageManager;
using hexcore::parseFlatpakInfo;
using hexcore::parseFlatpakSearch;
using hexcore::parseWingetSearch;
using hexcore::parseWingetShow;
using hexcore::progressPercent;
using hexcore::withoutProgress;

namespace {

QString callsJson(const QString& name, const QJsonObject& arguments) {
    return QString::fromUtf8(QJsonDocument(QJsonArray{QJsonObject{{"name", name}, {"arguments", arguments}}})
                                 .toJson(QJsonDocument::Compact));
}

bool agent(ChatSession& chat, const QStringList& tools, const QString& name, const QJsonObject& arguments) {
    chat.setMode(QStringLiteral("agent"));
    chat.setAgentTools(tools);
    return startReady(chat, withTools(callsJson(name, arguments)));
}

}

class ChatSessionInstallerTest : public QObject {
    Q_OBJECT

private slots:    // Lo que escribe winget, leído: la tabla de buscar (con la columna de
    // coincidencia vacía en alguna fila) y la ficha, con la barra de progreso
    // que pinta encima.
    void wingetSeLee() {
        const QString search = QStringLiteral(
            "   - \r   \\ \r\r"
            "Name                       Id                         Version    Match        Source\r\n"
            "------------------------------------------------------------------------------------\r\n"
            "VLC media player           VideoLAN.VLC               3.0.24     Moniker: vlc winget\r\n"
            "VLC media player (Nightly) VideoLAN.VLC.Nightly       4.0.0                   winget\r\n");
        const QList<PackageHit> hits = parseWingetSearch(search);
        QCOMPARE(hits.size(), 2);
        QCOMPARE(hits.at(0).name, QStringLiteral("VLC media player"));
        QCOMPARE(hits.at(0).id, QStringLiteral("VideoLAN.VLC"));
        QCOMPARE(hits.at(0).version, QStringLiteral("3.0.24"));
        QCOMPARE(hits.at(0).source, QStringLiteral("winget"));
        QCOMPARE(hits.at(1).id, QStringLiteral("VideoLAN.VLC.Nightly"));
        QCOMPARE(hits.at(1).source, QStringLiteral("winget"));

        const QString show = QStringLiteral(
            "Found VLC media player [VideoLAN.VLC]\r\nVersion: 3.0.24\r\nPublisher: VideoLAN\r\n"
            "Publisher Url: https://www.videolan.org/\r\nDescription:\r\n  VLC is a free player\r\n  that plays most files.\r\n"
            "Homepage: https://www.videolan.org/vlc/\r\nLicense: GPL-2.0\r\nTags:\r\n  dvd\r\nInstaller:\r\n"
            "  Installer Type: wix\r\n  Installer Url: https://download.videolan.org/pub/vlc-3.0.24-win64.msi\r\n");
        const PackageInfo info = parseWingetShow(show);
        QCOMPARE(info.name, QStringLiteral("VLC media player"));
        QCOMPARE(info.id, QStringLiteral("VideoLAN.VLC"));
        QCOMPARE(info.publisher, QStringLiteral("VideoLAN"));
        QCOMPARE(info.homepage, QStringLiteral("https://www.videolan.org/vlc/"));
        QCOMPARE(info.license, QStringLiteral("GPL-2.0"));
        QCOMPARE(info.installerUrl, QStringLiteral("https://download.videolan.org/pub/vlc-3.0.24-win64.msi"));
        QCOMPARE(info.description, QStringLiteral("VLC is a free player\nthat plays most files."));

        QCOMPARE(withoutProgress(QStringLiteral("Downloading x\r\n  ██████▒▒▒▒  10 MB / 40 MB\r  ██████████  40 MB / 40 MB\r\nSuccessfully installed\r\n")),
                 QStringLiteral("Downloading x\nSuccessfully installed"));
        QCOMPARE(progressPercent(QStringLiteral("  ██▒▒▒▒▒▒▒▒  10.0 MB / 40.0 MB")), 25);
        QCOMPARE(progressPercent(QStringLiteral("Installing: 60%")), 60);
        QCOMPARE(progressPercent(QStringLiteral("nada")), -1);

        // Flatpak.
        const QList<PackageHit> flat = parseFlatpakSearch(QStringLiteral("VLC\torg.videolan.VLC\t3.0.21\tflathub\n"));
        QCOMPARE(flat.size(), 1);
        QCOMPARE(flat.first().id, QStringLiteral("org.videolan.VLC"));
        const PackageInfo flatInfo = parseFlatpakInfo(QStringLiteral(
            "VLC - VLC media player, the open-source multimedia framework\n\n          ID: org.videolan.VLC\n"
            "         Ref: app/org.videolan.VLC/x86_64/stable\n     Version: 3.0.21\n     License: GPL-2.0+\n"));
        QCOMPARE(flatInfo.name, QStringLiteral("VLC"));
        QCOMPARE(flatInfo.id, QStringLiteral("org.videolan.VLC"));
        QCOMPARE(flatInfo.version, QStringLiteral("3.0.21"));
        QCOMPARE(flatInfo.homepage, QStringLiteral("https://flathub.org/apps/org.videolan.VLC"));
    }

    // Instalar: solo con un id limpio, y el comando no se puede torcer.
    void instalarSoloConUnIdLimpio() {
        QVERIFY(ProgramInstaller::validId(QStringLiteral("VideoLAN.VLC")));
        QVERIFY(ProgramInstaller::validId(QStringLiteral("org.videolan.VLC")));
        QVERIFY(ProgramInstaller::validId(QStringLiteral("9NBLGGH4NNS1")));
        QVERIFY(!ProgramInstaller::validId(QStringLiteral("vlc; rm -rf /")));
        QVERIFY(!ProgramInstaller::validId(QStringLiteral("--override x")));
        QVERIFY(!ProgramInstaller::validId(QString()));
        const QStringList win = ProgramInstaller::installCommand(QStringLiteral("winget"), QStringLiteral("VideoLAN.VLC"));
        QCOMPARE(win.first(), QStringLiteral("winget"));
        QVERIFY(win.contains(QStringLiteral("--exact")) && win.contains(QStringLiteral("--silent")));
        const QStringList flat = ProgramInstaller::installCommand(QStringLiteral("flatpak"), QStringLiteral("org.videolan.VLC"));
        QVERIFY(flat.contains(QStringLiteral("--user")) && flat.last() == QStringLiteral("org.videolan.VLC"));

        // Un id que no es se rechaza antes de preguntar nada; instalar nunca
        // va solo, ni con «Aceptar lo seguro».
        ChatSession chat;
        chat.setAcceptSafe(true);
        QVERIFY(agent(chat, {"find_programs", "install_programs"}, "install_program", {{"id", "vlc; calc"}}));
        chat.send(QStringLiteral("instala vlc"));
        QVERIFY(QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 30000));
        QVERIFY(chat.permission().isEmpty());
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("is not an id")), qPrintable(textAt(chat, 1)));
    }

#ifdef Q_OS_WIN
    // De verdad, con el winget de este equipo: buscar y la tarjeta de
    // instalar, que enseña de dónde viene y pregunta aunque esté en
    // automático. No se instala nada: se dice que no.
    void wingetDeVerdad() {
        if (packageManager().isEmpty())
            QSKIP("Sin winget en este equipo.");
        ChatSession chat;
        QVERIFY(agent(chat, {"find_programs"}, "search_programs", {{"query", "vlc"}}));
        chat.send(QStringLiteral("busca vlc"));
        QVERIFY(QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 120000));
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("| VideoLAN.VLC |")), qPrintable(textAt(chat, 1)));

        ChatSession install;
        install.setAcceptSafe(true);
        QVERIFY(agent(install, {"find_programs", "install_programs"}, "install_program", {{"id", "VideoLAN.VLC"}}));
        install.send(QStringLiteral("instala vlc"));
        QVERIFY(QTest::qWaitFor([&] { return !install.permission().isEmpty(); }, 120000));
        const QVariantMap ask = install.permission();
        QVERIFY2(ask.value("text").toString().contains(QStringLiteral("VideoLAN")), qPrintable(ask.value("text").toString()));
        QVERIFY(ask.value("text").toString().contains(QStringLiteral("download.videolan.org")));
        QVERIFY(ask.value("command").toString().startsWith(QStringLiteral("winget install --id VideoLAN.VLC")));
        install.answerPermission(false);
        QVERIFY(QTest::qWaitFor([&] { return install.state() == ChatSession::State::Ready; }, 20000));
    }
#endif
};

QTEST_MAIN(ChatSessionInstallerTest)
#include "test_chat_session_installer.moc"
