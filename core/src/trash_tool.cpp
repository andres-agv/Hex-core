#include "hexcore/trash_tool.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QVariantMap>

#include "disk_walk.hpp"
#include "hexcore/disk_tools.hpp"
#include "hexcore/own_folders.hpp"
#include "hexcore/running_programs.hpp"

#include <QSettings>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shellapi.h>
#endif

#include <filesystem>
#include <system_error>

namespace hexcore {

using namespace detail;

namespace {

// Cuántas cosas de una vez: con más, la persona ya no lee la lista.
const int kMaxPaths = 40;
// Lo que se tarda como mucho en medir lo que se va a mandar.
const int kMeasureMs = 20000;

QString clean(const QString& path) {
    return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

// Adonde lleva de verdad una ruta, con sus enlaces y uniones resueltos; vacío
// si no se puede saber. (`QFileInfo::canonicalFilePath` no sigue las uniones
// de Windows.)
QString realPath(const QString& path) {
    std::error_code error;
    const std::filesystem::path real = std::filesystem::canonical(std::filesystem::path(path.toStdWString()), error);
    if (error)
        return {};
    QString out = QString::fromStdWString(real.wstring());
    if (out.startsWith(QLatin1String("\\\\?\\")))
        out.remove(0, 4);
    return clean(out);
}

bool same(const QString& a, const QString& b) {
#ifdef Q_OS_WIN
    return a.compare(b, Qt::CaseInsensitive) == 0;
#else
    return a == b;
#endif
}

// `path` es `folder` o está dentro.
bool within(const QString& path, const QString& folder) {
    if (folder.isEmpty())
        return false;
    const QString base = folder.endsWith(QLatin1Char('/')) ? folder : folder + QLatin1Char('/');
    return same(path, folder) || same(path.left(base.size()), base);
}

// Quién tiene abierto lo que no se pudo quitar, para que el modelo lo diga en
// vez de suponerlo, y pueda ofrecer cerrarlo.
QString heldBy(const QStringList& paths) {
    const QList<RunningProgram> programs = programsUsing(paths);
    if (programs.isEmpty())
        return QStringLiteral("No program has it open: it is protected (read-only, or it needs administrator "
                              "rights).");
    return QStringLiteral("It is in use by these programs: %1. Once they are closed it can be removed: if the "
                          "person wants, close them with close_programs (if you have it; the person is asked "
                          "first), or tell them which programs to close.").arg(programList(programs));
}

QString env(const char* name) {
    const QString value = qEnvironmentVariable(name);
    return value.isEmpty() ? QString() : clean(value);
}

}

TrashTool::TrashTool(QObject* parent, Mode mode) : ConfirmedTool(parent), m_mode(mode) {
    m_bin = &TrashTool::systemBin;
    if (forGood()) {
        m_mover = [](const QString& path, QString* why) {
            const bool folder = QFileInfo(path).isDir();
            int left = 0;
            QString first;
            QStringList stuck;
            removeTree(toFs(path), &left, &first, &stuck);
            if (left == 0)
                return true;
            *why = (folder ? QStringLiteral("%1 things in it could not be deleted, the first one %2; the rest of it is "
                                            "gone. ").arg(left).arg(native(first))
                           : QStringLiteral("it could not be deleted. ")) +
                   heldBy(stuck);
            return false;
        };
        return;
    }
    m_mover = [](const QString& path, QString* why) {
        QFile file(path);
        if (file.moveToTrash())
            return true;
        *why = file.errorString() + QStringLiteral(". ") + heldBy({path});
        return false;
    };
}

// En Windows cada disco tiene su papelera con un tope (en el registro, en MB;
// sin tocar, el 10 % de los primeros 40 GB y el 5 % del resto) y puede estar
// quitada. En los demás sistemas no se conoce un tope.
TrashTool::Bin TrashTool::systemBin(const QString& path) {
    Bin bin;
    // En un USB, una tarjeta o una carpeta de red no hay papelera: lo que se
    // manda a ella se borra del todo (o el sistema se niega).
    if (driveKind(path) != QLatin1String("fixed")) {
        bin.off = true;
        return bin;
    }
#ifdef Q_OS_WIN
    const QStorageInfo volume(path);
    // De una letra hecha con `subst` Qt no sabe decir el volumen: su raíz es la
    // letra, y lo que mide el disco se le pregunta a Windows, que sí lo sabe.
    QString root = QDir::toNativeSeparators(volume.rootPath());
    qint64 total = volume.bytesTotal();
    const QString clean = QDir::toNativeSeparators(QDir::cleanPath(path));
    if ((root.isEmpty() || total <= 0) && clean.size() >= 2 && clean.at(1) == QLatin1Char(':')) {
        root = clean.left(2) + QLatin1Char('\\');
        ULARGE_INTEGER size = {};
        if (GetDiskFreeSpaceExW(reinterpret_cast<const wchar_t*>(root.utf16()), nullptr, &size, nullptr))
            total = qint64(size.QuadPart);
    }
    const qint64 gb = 1024LL * 1024 * 1024;
    // Sin nada dicho en el registro, el tope de siempre de Windows. También si
    // no se llega a saber qué volumen es (esa letra de `subst`, un montaje
    // raro): sin tope conocido no se miraría si cabe. Si ni el tamaño se
    // sabe, el tope queda sin conocer (-1) en vez de en cero.
    if (total > 0)
        bin.limit = qMin(total, 40 * gb) / 10 + qMax<qint64>(0, total - 40 * gb) / 20;
    wchar_t name[64] = {};
    if (GetVolumeNameForVolumeMountPointW(reinterpret_cast<const wchar_t*>(root.utf16()), name, 64)) {
        // «\\?\Volume{guid}\» → «{guid}»
        const QString whole = QString::fromWCharArray(name);
        const QString guid = whole.mid(whole.indexOf(QLatin1Char('{')), whole.indexOf(QLatin1Char('}')) - whole.indexOf(QLatin1Char('{')) + 1);
        const QSettings saved(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\"
                                             "Explorer\\BitBucket\\Volume\\") + guid, QSettings::NativeFormat);
        bin.off = saved.value(QStringLiteral("NukeOnDelete")).toInt() != 0;
        if (saved.contains(QStringLiteral("MaxCapacity")))
            bin.limit = saved.value(QStringLiteral("MaxCapacity")).toLongLong() * 1024 * 1024;
    }
    SHQUERYRBINFO info = {};
    info.cbSize = sizeof(info);
    if (SHQueryRecycleBinW(reinterpret_cast<const wchar_t*>(root.utf16()), &info) == S_OK)
        bin.used = info.i64Size;
#else
    Q_UNUSED(path);
#endif
    return bin;
}

TrashTool::~TrashTool() {
    stopWork();
}

bool TrashTool::insideSystem(const QString& given) {
    const QString path = clean(given);
    QStringList system{env("SystemRoot")};
#ifndef Q_OS_WIN
    system += {QStringLiteral("/usr"), QStringLiteral("/etc"), QStringLiteral("/bin"), QStringLiteral("/sbin"),
               QStringLiteral("/lib"), QStringLiteral("/lib64"), QStringLiteral("/boot"), QStringLiteral("/proc"),
               QStringLiteral("/sys"), QStringLiteral("/dev"), QStringLiteral("/System"), QStringLiteral("/Library")};
#endif
    return std::any_of(system.cbegin(), system.cend(), [&](const QString& folder) { return within(path, folder); });
}

bool TrashTool::landsInSystem(const QString& given) {
    const QString path = clean(given);
    if (insideSystem(path))
        return true;
    // Lo más cercano que ya exista dice adónde va a parar el resto.
    QString existing = path;
    while (!QFileInfo::exists(existing) && !QFileInfo(existing).isSymLink()) {
        const QString up = QFileInfo(existing).absolutePath();
        if (up == existing)
            return false;
        existing = up;
    }
    const QString real = realPath(existing);
    return !real.isEmpty() && insideSystem(real + path.mid(existing.size()));
}

QString TrashTool::refusal(const QString& given) {
    const QString path = clean(given);
    const QFileInfo info(path);
    if (given.trimmed().isEmpty() || !info.isAbsolute())
        return QStringLiteral("it is not a full path");
    if (!info.exists() && !info.isSymLink())
        return QStringLiteral("it does not exist");
    // Y adonde de verdad lleva: por una unión o un enlace, «C:\\x\\docs» puede
    // ser Documentos entero con otro nombre. Lo que no se puede con su nombre
    // tampoco se puede con ese.
    const QString real = realPath(path);
    if (!real.isEmpty() && !same(real, path)) {
        const QString why = protectedWhy(real);
        if (!why.isEmpty())
            return QStringLiteral("it leads to %1, and %2").arg(QDir::toNativeSeparators(real), why);
    }
    return protectedWhy(path);
}

// Por qué no se toca esa ruta (ya limpia), o vacío.
QString TrashTool::protectedWhy(const QString& path) {
    const QFileInfo info(path);
    // La raíz de un disco.
    if (info.isRoot())
        return QStringLiteral("it is a whole drive");
    for (const QStorageInfo& volume : QStorageInfo::mountedVolumes())
        if (same(path, clean(volume.rootPath())))
            return QStringLiteral("it is a whole drive");
    // El sistema: la carpeta y todo lo de dentro.
    if (insideSystem(path))
        return QStringLiteral("it is part of the operating system");
    // Carpetas que son de todos los programas o de la persona: la carpeta
    // entera no, lo de dentro sí.
    const QString home = clean(QDir::homePath());
    QStringList whole{env("ProgramFiles"), env("ProgramFiles(x86)"), env("ProgramData"), env("APPDATA"),
                      env("LOCALAPPDATA"), home};
#ifndef Q_OS_WIN
    whole += {QStringLiteral("/home"), QStringLiteral("/var"), QStringLiteral("/opt"), QStringLiteral("/root"),
              QStringLiteral("/Users"), QStringLiteral("/Applications")};
#endif
    for (const auto where : {QStandardPaths::DesktopLocation, QStandardPaths::DocumentsLocation,
                             QStandardPaths::DownloadLocation, QStandardPaths::PicturesLocation,
                             QStandardPaths::MoviesLocation, QStandardPaths::MusicLocation,
                             QStandardPaths::TempLocation, QStandardPaths::GenericDataLocation,
                             QStandardPaths::GenericCacheLocation})
        whole.append(clean(QStandardPaths::writableLocation(where)));
    for (const QString& folder : std::as_const(whole))
        if (!folder.isEmpty() && same(path, folder))
            return QStringLiteral("it is a folder that programs or the person need as a whole (what is inside "
                                  "it can be sent, one thing at a time)");
    // Lo que contiene la carpeta de la persona (C:\Users, /home).
    if (within(home, path))
        return QStringLiteral("it contains the person's own folder");
    // Lo de Hex: sus ajustes y conversaciones, los modelos, el motor y el
    // programa. Ni lo de dentro ni lo que lo contiene.
    if (touchesHex(path))
        return QStringLiteral("it belongs to Hex, the app you are running in (its settings, conversations, models, "
                              "engine or the program itself), and you never remove or move it; models are "
                              "removed by the person in Hex's settings");
    return {};
}

ToolInfo TrashTool::info() const {
    if (forGood())
        return {QStringLiteral("delete"), tr("Delete for good"),
                tr("Deletes the files and folders you approve, without the recycle bin: they cannot be restored. "
                   "It shows you the list first and does nothing until you accept."),
                true, QStringLiteral("disk_explore"), QStringLiteral("circle-x")};
    // La entrada de la papelera: con ella va también vaciarla (BinEmptier).
    return {QStringLiteral("trash"), tr("Recycle bin"),
            tr("Sends the files and folders you approve to the recycle bin, and empties it, which is what frees "
               "their space. It shows you what first and does nothing until you accept."),
            true, QStringLiteral("disk_explore"), QStringLiteral("trash-2")};
}

QJsonArray TrashTool::declarations() const {
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{
             {QStringLiteral("name"), forGood() ? QStringLiteral("delete_permanently") : QStringLiteral("move_to_trash")},
             {QStringLiteral("description"),
              forGood()
                  ? QStringLiteral("Deletes files or folders for good: they do not go to the recycle bin and cannot be "
                                   "restored. "
                                   "When you call it, the app asks the person for permission and tells you whether they gave it: "
                                    "call it directly, without asking them yourself first.")
                  : QStringLiteral("Sends files or folders to the recycle bin (they can be restored from it). "
                                   "When you call it, the app asks the person for permission and tells you whether they gave it: "
                                    "call it directly, without asking them yourself first.")},
             {QStringLiteral("parameters"),
              QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                          {QStringLiteral("properties"),
                           QJsonObject{{QStringLiteral("paths"),
                                        QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                                    {QStringLiteral("items"),
                                                     QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                                                    {QStringLiteral("description"),
                                                     QStringLiteral("Full paths of the files or folders.")}}}}},
                          {QStringLiteral("required"), QJsonArray{QStringLiteral("paths")}}}}}}}};
}

QString TrashTool::instructions() const {
    if (forGood())
        return QStringLiteral(
            "You can delete files and folders for good with delete_permanently: they cannot be restored. Call it "
            "only when the person asked you to delete those specific things for good, or agreed to it after the "
            "recycle bin could not take them; never on your own, and prefer the recycle bin when you have it and "
            "they fit. Give full paths that the tools gave you or the person wrote, in one call. The person sees "
            "the list and decides; if they do not allow it, do not ask again. Afterwards say in one or two "
            "sentences what was deleted and what was not, as the tool reports it.\n");
    return QStringLiteral(
        "You can send files and folders to the recycle bin with move_to_trash. Call it only when the person "
        "asked you to delete or remove those specific things, never on your own to free space. Give full paths that the tools "
        "gave you or the person wrote, in one call. The person sees the list and decides; if they do not "
        "allow it, do not ask again. What is in the recycle bin still takes up space until the person empties "
        "it, so never say that space was freed. Afterwards say in one or two sentences what was moved and what was "
        "not, as the tool reports it.\n");
}

ToolActivity TrashTool::writing() const {
    return {forGood() ? tr("Preparing what to delete…") : tr("Preparing what to move to the recycle bin…"),
            QStringLiteral("disk")};
}

ToolActivity TrashTool::running(const ToolCall&) const {
    return {forGood() ? tr("Measuring what would be deleted…") : tr("Measuring what would go to the recycle bin…"),
            QStringLiteral("disk")};
}

ToolActivity TrashTool::afterwards() const {
    return {tr("Looking at the result…"), QStringLiteral("disk")};
}

QString TrashTool::unavailable() const {
    if (forGood())
        return QStringLiteral("Error: nothing can be deleted for good in this conversation: the person has not turned "
                              "that tool on. Tell them what you would delete and let them do it.");
    return QStringLiteral("Error: nothing can be sent to the recycle bin in this conversation: the person has not "
                          "turned that tool on. Tell them what you would remove and let them do it.");
}

// Comprueba las rutas y mide lo que pesan, para que la persona decida viéndolo.
bool TrashTool::prepare(const ToolCall& call, const Work& work, ToolPermission* asked, QString* error) {
    ToolPermission& ask = *asked;
    // Las rutas: una lista, o una sola como texto.
    QStringList paths;
    const QJsonValue given = call.arguments.value(QLatin1String("paths"));
    if (given.isArray()) {
        for (const QJsonValue& path : given.toArray())
            paths.append(path.toString().trimmed());
    } else if (given.isString()) {
        paths.append(given.toString().trimmed());
    } else if (call.arguments.value(QLatin1String("path")).isString()) {
        paths.append(call.arguments.value(QLatin1String("path")).toString().trimmed());
    }
    paths.removeAll(QString());
    paths.removeDuplicates();
    if (paths.isEmpty()) {
        *error = QStringLiteral("Error: paths is missing. Give the full paths of the files or folders.");
        return false;
    }
    if (paths.size() > kMaxPaths) {
        *error = QStringLiteral("Error: that is %1 things at once and the limit is %2. Send a "
                                "folder instead of its files one by one, or fewer things.")
                     .arg(paths.size()).arg(kMaxPaths);
        return false;
    }
    // Si alguna no vale, no se pregunta por ninguna: la lista que ve la
    // persona es la que se mandaría entera.
    QStringList refused;
    for (QString& path : paths) {
        const QString why = refusal(path);
        if (!why.isEmpty())
            refused.append(QStringLiteral("%1: %2").arg(native(clean(path)), why));
        path = clean(path);
    }
    if (!refused.isEmpty()) {
        *error = QStringLiteral("Error: nothing was moved, because these cannot be sent to the "
                                "recycle bin or deleted:\n%1\nLeave them out or tell the person.")
                     .arg(refused.join(QLatin1Char('\n')));
        return false;
    }
    // Las que verá la persona son las que se mandarán (`perform`, en este mismo hilo).
    m_paths = paths;
    Budget budget;
    budget.stop = work.stop;
    budget.ms = kMeasureMs;
    // Sin papelera de por medio no hay tope que mirar.
    const bool permanent = forGood();
    const BinOf binOf = permanent ? BinOf([](const QString&) { return Bin{}; }) : m_bin;
    {
        budget.clock.start();
        ask.permanent = permanent;
        ask.title = permanent ? tr("Delete for good?") : tr("Move to the recycle bin?");
        ask.text = permanent ? tr("The agent wants to delete this for good. It does not go to the recycle bin and "
                                  "cannot be restored.")
                             : tr("The agent wants to send this to the recycle bin. You can restore it from there.");
        ask.accept = permanent ? tr("Delete for good") : tr("Move to the recycle bin");
        ask.decline = permanent ? tr("Do not delete anything") : tr("Do not move anything");
        qint64 total = 0;
        bool complete = true;
        // Por disco: lo que se mandaría, para ver si cabe en su papelera.
        QMap<QString, qint64> perVolume;
        QMap<QString, QStringList> rows;
        for (const QString& path : paths) {
            const QFileInfo info(path);
            const bool folder = info.isDir() && !info.isSymLink();
            qint64 bytes = 0, files = 0;
            bool whole = true;
            if (folder) {
                whole = walk(toFs(path), budget, [&](const fs::path&, const fs::directory_entry& file) {
                    bytes += sizeOf(file);
                    ++files;
                });
            } else {
                bytes = info.size();
            }
            complete = complete && whole;
            total += bytes;
            const QString volume = QStorageInfo(path).rootPath();
            perVolume[volume] += bytes;
            rows[volume].append(QStringLiteral("%1 (%2%3)").arg(native(path), whole ? QString() : QStringLiteral("at least "), sizeText(bytes)));
            ask.items.append(QVariantMap{{QStringLiteral("path"), native(path)},
                                         {QStringLiteral("folder"), folder},
                                         {QStringLiteral("files"), files},
                                         {QStringLiteral("size"), (whole ? QString() : QStringLiteral("≥ ")) + sizeText(bytes)}});
        }
        ask.total = (complete ? QString() : QStringLiteral("≥ ")) + sizeText(total);
        // Lo que no cabe en la papelera no se manda: Windows borraría del todo
        // lo más antiguo que tuviera para hacerle sitio, o no lo movería.
        QString why;
        for (auto it = perVolume.cbegin(); it != perVolume.cend() && !budget.stop->load(); ++it) {
            const Bin bin = binOf(it.key());
            const QString disk = native(it.key());
            if (bin.off)
                why += QStringLiteral("There is no recycle bin on %1 (it is turned off, or it is a USB, external or "
                                      "network drive): what is sent there would be deleted for good.\n").arg(disk);
            else if (bin.limit >= 0 && (!complete || it.value() > bin.limit - bin.used))
                why += QStringLiteral("The recycle bin of %1 has room for %2 now (it holds %3 of its %4), and this takes %5%6:\n%7\n")
                           .arg(disk, sizeText(qMax<qint64>(0, bin.limit - bin.used)), sizeText(bin.used), sizeText(bin.limit),
                                complete ? QString() : QStringLiteral("at least "), sizeText(it.value()),
                                rows.value(it.key()).join(QLatin1Char('\n')));
        }
        if (!why.isEmpty()) {
            *error = QStringLiteral(
                "Error: nothing was moved, because it cannot go to the recycle bin in a way that could be restored "
                "afterwards.\n%1Send only what fits in that room, largest first. For the rest, ask the person whether "
                "they want it deleted for good: if they do and you have delete_permanently, use it; if you do not "
                "have it, tell them to turn on \"Delete for good\" in the tools or to delete it themselves.").arg(why);
            return false;
        }
    }
    return true;
}

QString TrashTool::declined() const {
    return QStringLiteral("Nothing was moved or deleted: the person did not allow it. Do not ask again; "
                          "tell them briefly that nothing was removed.");
}

// Ya con el sí. Lo empezado se acaba aunque se pare el turno: no mira
// `work.stop`, y lo hecho se dice igual.
QString TrashTool::perform(const ToolCall&, const Work& work, bool* failed) {
    const QStringList paths = m_paths;
    const Mover mover = m_mover;
    const bool permanent = forGood();
    work.say(permanent ? tr("Deleting…") : tr("Moving to the recycle bin…"));
    QStringList moved, left;
    for (const QString& path : paths) {
        // Entre la lista que vio la persona y su sí puede haber cambiado
        // adónde lleva la ruta: se mira otra vez justo antes.
        QString why = refusal(path);
        if (why.isEmpty() && mover(path, &why))
            moved.append(native(path));
        else
            left.append(QStringLiteral("%1: %2").arg(native(path), why.isEmpty() ? QStringLiteral("it could not be moved") : why));
    }
    *failed = moved.isEmpty();
    QString text;
    if (!moved.isEmpty() && permanent)
        text = QStringLiteral("Deleted for good (%1), their space is free now:\n%2\n")
                          .arg(moved.size()).arg(moved.join(QLatin1Char('\n')));
    else if (!moved.isEmpty())
        text = QStringLiteral("Moved to the recycle bin (%1). Their space on the disk is not free yet: it is freed "
                                     "when the person empties the recycle bin. Say so.\n%2\n")
                          .arg(moved.size()).arg(moved.join(QLatin1Char('\n')));
    if (!left.isEmpty())
        text += (permanent ? QStringLiteral("Could not be deleted (%1):\n%2\n")
                                  : QStringLiteral("Could not be moved (%1), they are still where they were:\n%2\n"))
                           .arg(left.size()).arg(left.join(QLatin1Char('\n')));
    return text.trimmed();
}

}
