// Los archivos que lee y guarda un comando en PowerShell 5.1: cada uno conserva
// su codificación, y uno nuevo sale en UTF-8 sin marca. Con el PowerShell de
// verdad, en una carpeta temporal.
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "../core/src/powershell_script.hpp"

using hexcore::detail::encodedPowershell;
using hexcore::detail::powershellScript;

namespace {

const QByteArray kMark = QByteArrayLiteral("\xEF\xBB\xBF");

struct Folder {
    QTemporaryDir dir;

    void put(const QString& name, const QByteArray& bytes) {
        QFile file(dir.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(bytes);
    }
    // Con los finales de línea como `\n`.
    QByteArray get(const QString& name) {
        QFile file(dir.filePath(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll().replace("\r\n", "\n") : QByteArray("(no está)");
    }
    // Lo que escribe; `exit`, su código de salida.
    QString run(const QString& command, int* exit = nullptr) {
        QProcess process;
        process.setWorkingDirectory(dir.path());
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(QStringLiteral("powershell.exe"),
                      {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-OutputFormat"),
                       QStringLiteral("Text"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
                       QStringLiteral("-EncodedCommand"), encodedPowershell(powershellScript(command))});
        process.waitForFinished(60000);
        if (exit)
            *exit = process.exitCode();
        return QString::fromUtf8(process.readAll()).remove(QChar(0xFEFF)).trimmed();
    }
};

}

class PowershellScriptTest : public QObject {
    Q_OBJECT
private slots:
    // Lo que pasó: quitar una entrada de un JSON rompía los acentos de lo demás.
    void quitarUnaEntradaDejaLoDemasIgual() {
        Folder f;
        f.put("ajustes.json", QStringLiteral("{\"servidores\":{\"viejo\":1,\"otro\":2},\"nombre\":\"Lucía — año\"}").toUtf8());
        int exit = -1;
        const QString said = f.run(
            QStringLiteral("$a = Get-Content ajustes.json -Raw | ConvertFrom-Json\n"
                           "$a.servidores.PSObject.Properties.Remove('viejo')\n"
                           "$a | ConvertTo-Json -Depth 100 | Set-Content ajustes.json -Encoding UTF8"),
            &exit);
        QVERIFY2(exit == 0, qPrintable(said));
        const QByteArray saved = f.get("ajustes.json");
        QVERIFY(saved.startsWith('{'));
        QVERIFY(saved.contains(QStringLiteral("Lucía — año").toUtf8()));
        QVERIFY(!saved.contains("viejo") && saved.contains("otro"));
    }

    void cadaArchivoConservaLaSuya() {
        Folder f;
        f.put("ansi.txt", "a\xF1o");
        f.put("marca.txt", kMark + "a\xC3\xB1o");
        f.put("ancho.txt", QByteArray("\xFF\xFE" "a\0\xF1\0o\0", 8));
        const QString said = f.run(QStringLiteral(
            "foreach ($n in 'ansi.txt', 'marca.txt', 'ancho.txt') { $t = Get-Content $n -Raw; $t; Set-Content $n $t -NoNewline }"));
        QCOMPARE(said.split(QRegularExpression("\\s+")), QStringList({"año", "año", "año"}));
        QCOMPARE(f.get("ansi.txt"), QByteArray("a\xF1o"));
        QCOMPARE(f.get("marca.txt"), kMark + "a\xC3\xB1o");
        QCOMPARE(f.get("ancho.txt"), QByteArray("\xFF\xFE" "a\0\xF1\0o\0", 8));
    }

    void losNuevosSinMarca() {
        Folder f;
        int exit = -1;
        const QString said = f.run(QStringLiteral("$v = 'variable.txt'\n"
                                                  "Set-Content uno.txt 'año'\n"
                                                  "'año' | Out-File $v -Encoding utf8\n"
                                                  "'año' | Out-File -Append $v\n"
                                                  "'año' > flecha.txt\n"
                                                  "'año' >> flecha.txt\n"
                                                  "Add-Content otro.txt 'año'\n"
                                                  "Add-Content otro.txt 'año'\n"
                                                  "Set-Content tabla.csv 'año'\n"
                                                  "Set-Content guion.ps1 'año'\n"
                                                  "Set-Content env:HEXPRUEBA 'año'; $env:HEXPRUEBA"),
                                   &exit);
        QVERIFY2(exit == 0, qPrintable(said));
        QCOMPARE(said, QStringLiteral("año"));
        const QByteArray line = QStringLiteral("año\n").toUtf8();
        QCOMPARE(f.get("uno.txt"), line);
        QCOMPARE(f.get("variable.txt"), line + line);
        QCOMPARE(f.get("flecha.txt"), line + line);
        QCOMPARE(f.get("otro.txt"), line + line);
        // Estos la necesitan: PowerShell 5.1 y Excel.
        QCOMPARE(f.get("tabla.csv"), kMark + line);
        QCOMPARE(f.get("guion.ps1"), kMark + line);
    }

    // El comando más largo que se admite (4000) cabe en la línea de Windows.
    void elMasLargoCabe() {
        Folder f;
        const QString start = QStringLiteral("Set-Content largo.txt 'año'; ''.Length #");
        int exit = -1;
        const QString said = f.run(start + QString(4000 - start.size(), QLatin1Char('\'')), &exit);
        QVERIFY2(exit == 0 && said == QLatin1String("0"), qPrintable(said));
        QCOMPARE(f.get("largo.txt"), QStringLiteral("año\n").toUtf8());
    }

    // Un comando que trae su propio texto literal (@' … '@) llega entero.
    void conSuPropioTextoLiteral() {
        Folder f;
        const QString said = f.run(QStringLiteral("@'\nd'año\n'@ | Set-Content literal.txt; 'l''fin'"));
        QCOMPARE(said, QStringLiteral("l'fin"));
        QCOMPARE(f.get("literal.txt"), QStringLiteral("d'año\n").toUtf8());
    }

    // Lo de siempre sigue igual: tuberías, opciones, bytes y los fallos.
    void loDemasComoSiempre() {
        Folder f;
        f.put("lista.txt", "1\n2\n3\n");
        int exit = -1;
        QCOMPARE(f.run(QStringLiteral("(Get-Content lista.txt -Tail 2) -join ','; (gc lista.txt | Select-Object -First 1); "
                                      "(Get-Item lista.txt | Get-Content | Measure-Object -Sum).Sum; "
                                      "@(Get-Content lista.txt -Encoding Byte).Count"),
                       &exit)
                     .split(QRegularExpression("\\s+")),
                 QStringList({"2,3", "1", "6", "6"}));
        QCOMPARE(exit, 0);
        f.run(QStringLiteral("Get-Content no-existe.txt"), &exit);
        QCOMPARE(exit, 1);
        f.run(QStringLiteral("Set-Content no\\existe\\a.txt 'x'"), &exit);
        QCOMPARE(exit, 1);
        f.run(QStringLiteral("cmd /c exit 3"), &exit);
        QCOMPARE(exit, 3);
        f.run(QStringLiteral("if ("), &exit);
        QCOMPARE(exit, 1);
    }
};

QTEST_GUILESS_MAIN(PowershellScriptTest)
#include "test_powershell_script.moc"
