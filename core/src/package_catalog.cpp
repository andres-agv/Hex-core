#include "hexcore/package_catalog.hpp"

#include <QElapsedTimer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace hexcore {

namespace {

// Las líneas, sin `\r` sueltos (Windows) y sin las vacías del final.
QStringList lines(const QString& text) {
    return withoutProgress(text).split(QLatin1Char('\n'));
}

// Una barra o una rueda: la rueda es un solo signo (- \ | /) suelto; la barra,
// bloques. Una raya de guiones larga es la de debajo de una cabecera: se queda.
bool onlyProgress(const QString& line) {
    const QString inner = line.trimmed();
    if (inner.isEmpty())
        return false;
    static const QRegularExpression spinner(QStringLiteral(R"(^[\-\\|/]$)"));
    static const QRegularExpression bar(QStringLiteral("[\u2588\u2592\u2593\u2591]{3,}"));
    return spinner.match(inner).hasMatch() || bar.match(inner).hasMatch();
}

double megabytes(double value, const QString& unit) {
    const QString u = unit.toUpper();
    if (u.startsWith(QLatin1Char('K')))
        return value / 1024;
    if (u.startsWith(QLatin1Char('G')))
        return value * 1024;
    return u.startsWith(QLatin1Char('M')) ? value : value / (1024 * 1024);
}

}

QString packageManager() {
#ifdef Q_OS_WIN
    return QStandardPaths::findExecutable(QStringLiteral("winget")).isEmpty() ? QString() : QStringLiteral("winget");
#elif defined(Q_OS_LINUX)
    return QStandardPaths::findExecutable(QStringLiteral("flatpak")).isEmpty() ? QString() : QStringLiteral("flatpak");
#else
    return {};
#endif
}

QString withoutProgress(const QString& output) {
    QStringList kept;
    for (QString line : output.split(QLatin1Char('\n'))) {
        // Lo que se pintó encima con `\r`: vale lo último.
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        const qsizetype back = line.lastIndexOf(QLatin1Char('\r'));
        if (back >= 0)
            line = line.mid(back + 1);
        if (onlyProgress(line))
            continue;
        kept.append(line);
    }
    while (!kept.isEmpty() && kept.last().trimmed().isEmpty())
        kept.removeLast();
    while (!kept.isEmpty() && kept.first().trimmed().isEmpty())
        kept.removeFirst();
    return kept.join(QLatin1Char('\n'));
}

int progressPercent(const QString& chunk) {
    // Lo último que se pintó.
    static const QRegularExpression breaks(QStringLiteral("[\r\n]"));
    const QStringList painted = chunk.split(breaks, Qt::SkipEmptyParts);
    const QString last = painted.isEmpty() ? QString() : painted.last();
    static const QRegularExpression percent(QStringLiteral(R"((\d{1,3})\s*%)"));
    if (const auto m = percent.match(last); m.hasMatch())
        return qBound(0, m.captured(1).toInt(), 100);
    static const QRegularExpression amount(QStringLiteral(R"(([\d.,]+)\s*([KMG]?i?B)\s*/\s*([\d.,]+)\s*([KMG]?i?B))"));
    if (const auto m = amount.match(last); m.hasMatch()) {
        const double done = megabytes(m.captured(1).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(), m.captured(2));
        const double total = megabytes(m.captured(3).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(), m.captured(4));
        if (total > 0)
            return qBound(0, int(done * 100 / total), 100);
    }
    return -1;
}

QList<PackageHit> parseWingetSearch(const QString& output) {
    QList<PackageHit> hits;
    const QStringList all = lines(output);
    // La cabecera es la línea antes de la de guiones; sus palabras dicen dónde
    // empieza cada columna.
    qsizetype dashes = -1;
    for (qsizetype i = 1; i < all.size(); ++i)
        if (all.at(i).trimmed().startsWith(QLatin1String("---"))) {
            dashes = i;
            break;
        }
    if (dashes < 1)
        return hits;
    const QString header = all.at(dashes - 1);
    QList<qsizetype> starts;
    for (qsizetype i = 0; i < header.size(); ++i)
        if (!header.at(i).isSpace() && (i == 0 || header.at(i - 1).isSpace()))
            starts.append(i);
    // Nombre, Id, Versión, [Coincidencia], Origen.
    if (starts.size() < 3)
        return hits;
    const auto cell = [&](const QString& line, int column) {
        if (column >= starts.size())
            return QString();
        const qsizetype from = starts.at(column);
        const qsizetype to = column + 1 < starts.size() ? starts.at(column + 1) : line.size();
        return line.mid(from, to - from).trimmed();
    };
    const int sourceColumn = starts.size() >= 5 ? 4 : (starts.size() == 4 ? 3 : -1);
    for (qsizetype i = dashes + 1; i < all.size(); ++i) {
        const QString line = all.at(i);
        if (line.trimmed().isEmpty())
            continue;
        PackageHit hit;
        hit.name = cell(line, 0);
        hit.id = cell(line, 1);
        hit.version = cell(line, 2);
        hit.source = sourceColumn > 0 ? cell(line, sourceColumn) : QString();
        // Un id no tiene espacios: si los tiene, la tabla se descuadró (un
        // nombre con letras anchas); se toma la primera palabra.
        hit.id = hit.id.section(QLatin1Char(' '), 0, 0);
        if (!hit.id.isEmpty())
            hits.append(hit);
    }
    return hits;
}

PackageInfo parseWingetShow(const QString& output) {
    PackageInfo info;
    const QStringList all = lines(output);
    static const QRegularExpression found(QStringLiteral(R"(^\S.*?\s(.+)\s\[([^\]]+)\]\s*$)"));
    QString key;
    for (const QString& line : all) {
        if (info.id.isEmpty()) {
            if (const auto m = found.match(line); m.hasMatch()) {
                info.name = m.captured(1).trimmed();
                info.id = m.captured(2).trimmed();
                continue;
            }
        }
        const bool indented = line.startsWith(QLatin1Char(' '));
        if (indented) {
            if (key == QLatin1String("Description"))
                info.description += (info.description.isEmpty() ? QString() : QStringLiteral("\n")) + line.trimmed();
            const QString inner = line.trimmed();
            if (key == QLatin1String("Installer") && inner.startsWith(QLatin1String("Installer Url:")))
                info.installerUrl = inner.mid(14).trimmed();
            continue;
        }
        const qsizetype colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0)
            continue;
        key = line.left(colon).trimmed();
        const QString value = line.mid(colon + 1).trimmed();
        if (key == QLatin1String("Version"))
            info.version = value;
        else if (key == QLatin1String("Publisher"))
            info.publisher = value;
        else if (key == QLatin1String("Homepage"))
            info.homepage = value;
        else if (key == QLatin1String("Publisher Url") && info.homepage.isEmpty())
            info.homepage = value;
        else if (key == QLatin1String("License"))
            info.license = value;
        else if (key == QLatin1String("Description") && !value.isEmpty())
            info.description = value;
    }
    info.description = info.description.trimmed();
    return info;
}

QList<PackageHit> parseFlatpakSearch(const QString& output) {
    QList<PackageHit> hits;
    for (const QString& line : lines(output)) {
        const QStringList cells = line.split(QLatin1Char('\t'));
        if (cells.size() < 2 || !cells.at(1).contains(QLatin1Char('.')))
            continue;
        hits.append({cells.at(0).trimmed(), cells.at(1).trimmed(), cells.value(2).trimmed(),
                     cells.value(3).trimmed().section(QLatin1Char(','), 0, 0)});
    }
    return hits;
}

PackageInfo parseFlatpakInfo(const QString& output) {
    PackageInfo info;
    const QStringList all = lines(output);
    for (const QString& line : all) {
        const QString inner = line.trimmed();
        if (inner.isEmpty())
            continue;
        const qsizetype colon = inner.indexOf(QLatin1Char(':'));
        // La primera línea: «Nombre - descripción».
        if (info.name.isEmpty() && (colon < 0 || inner.indexOf(QLatin1String(" - ")) >= 0 && inner.indexOf(QLatin1String(" - ")) < colon)) {
            info.name = inner.section(QStringLiteral(" - "), 0, 0).trimmed();
            info.description = inner.section(QStringLiteral(" - "), 1).trimmed();
            continue;
        }
        if (colon <= 0)
            continue;
        const QString key = inner.left(colon).trimmed();
        const QString value = inner.mid(colon + 1).trimmed();
        if (key == QLatin1String("ID"))
            info.id = value;
        else if (key == QLatin1String("Version"))
            info.version = value;
        else if (key == QLatin1String("License"))
            info.license = value;
    }
    if (!info.id.isEmpty()) {
        info.homepage = QStringLiteral("https://flathub.org/apps/") + info.id;
        info.installerUrl = QStringLiteral("https://flathub.org");
        info.publisher = QStringLiteral("Flathub");
    }
    return info;
}

CatalogRun runCatalog(const QString& program, const QStringList& arguments, qint64 limitMs,
                      const std::shared_ptr<std::atomic_bool>& stop,
                      const std::function<void(const QString&)>& onOutput) {
    CatalogRun run;
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a) {
        a->flags |= CREATE_NO_WINDOW;
    });
#endif
    process.start(program, arguments);
    if (!process.waitForStarted(15000)) {
        run.error = process.errorString();
        return run;
    }
    run.started = true;
    process.closeWriteChannel();
    QString all;
    const auto take = [&] {
        const QString chunk = QString::fromUtf8(process.readAll());
        if (chunk.isEmpty())
            return;
        all += chunk;
        if (onOutput)
            onOutput(chunk);
    };
    QElapsedTimer clock;
    clock.start();
    while (!process.waitForFinished(200)) {
        take();
        if (process.state() == QProcess::NotRunning)
            break;
        if ((stop && *stop) || clock.elapsed() > limitMs) {
            (stop && *stop) ? run.stopped = true : run.timedOut = true;
            process.kill();
            process.waitForFinished(5000);
            break;
        }
    }
    take();
    run.exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    run.output = withoutProgress(all);
    return run;
}

}
