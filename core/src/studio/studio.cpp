// Studio: la cola y lo que pide la ventana. El motor, en studio_engine.cpp.
#include "hexcore/studio/studio.hpp"

#include "hexcore/image.hpp"

#include "hexcore/message_model.hpp"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>

namespace hexcore::studio {

namespace {

constexpr int kMaxPrompt = 20000;
constexpr int kMaxVariants = 8;
// Qué parte del trabajo es pintar; el resto, pasar lo pintado a imagen o a video.
constexpr double kDenoiseShare = 0.85;

QString localFile(const QString& source) {
    const QUrl url(source);
    return url.isLocalFile() ? url.toLocalFile() : source;
}

QVariantMap describe(const Result& r, const StudioStore& store) {
    return {{QStringLiteral("id"), r.id},         {QStringLiteral("state"), stateName(r.state)},
            {QStringLiteral("seed"), QString::number(r.seed)}, {QStringLiteral("path"), store.path(r.file)},
            {QStringLiteral("width"), r.width},   {QStringLiteral("height"), r.height},
            {QStringLiteral("frames"), r.frames}, {QStringLiteral("fps"), r.fps},
            {QStringLiteral("steps"), r.steps},   {QStringLiteral("bytes"), r.bytes},
            {QStringLiteral("ms"), r.ms},         {QStringLiteral("error"), r.error}};
}

}

Studio::Studio(QObject* parent) : QObject(parent) {
    m_patience.setSingleShot(true);
    m_patience.setInterval(20000);
    connectEngine();
    connectScout();
}

bool Studio::open(const QString& dataFolder) {
    m_storageError.clear();
    const bool ok = m_store.open(dataFolder, &m_storageError);
    if (!ok)
        qWarning().noquote() << "estudio: no se pudo abrir lo guardado:" << m_storageError;
    m_paused = m_store.pending() > 0;
    reload();
    emit workingChanged();
    return ok;
}

void Studio::reload() {
    m_requests.clear();
    m_pending = 0;
    for (const Request& request : m_store.requests()) {
        QVariantList results;
        for (const Result& result : request.results) {
            m_pending += result.state == Result::State::Pending;
            results.append(describe(result, m_store));
        }
        m_requests.append(QVariantMap{{QStringLiteral("id"), request.id},
                                      {QStringLiteral("kind"), request.kind},
                                      {QStringLiteral("model"), QFileInfo(request.model).fileName()},
                                      {QStringLiteral("modelPath"), request.model},
                                      {QStringLiteral("form"), request.form.toJson().toVariantMap()},
                                      {QStringLiteral("when"), request.createdAt.toLocalTime()},
                                      {QStringLiteral("period"), int(ConversationListModel::periodOf(
                                                                     request.createdAt, QDateTime::currentDateTime()))},
                                      {QStringLiteral("results"), results}});
    }
    emit requestsChanged();
}

qint64 Studio::generate(const QString& kind, const QString& model, const QVariantMap& values, int variants) {
    const Form form = Form::fromJson(QJsonObject::fromVariantMap(values));
    if (kind != QLatin1String("image") && kind != QLatin1String("video"))
        return 0;
    if (form.prompt.isEmpty() || form.prompt.size() > kMaxPrompt || model.isEmpty()) {
        emit refused(model.isEmpty() ? tr("Choose a model first.")
                     : form.prompt.isEmpty() ? tr("Write what you want to see.") : tr("The description is too long."));
        return 0;
    }
    for (const QString& input : form.inputs())
        if (!QFileInfo::exists(m_store.path(input))) {
            emit refused(tr("One of the pictures is no longer there: choose it again."));
            return 0;
        }
    if (kind == QLatin1String("video") && form.firstFrame.isEmpty() &&
        capabilities(kind, model).value(QStringLiteral("photoRequired")).toBool()) {
        emit refused(needsPhoto());
        return 0;
    }
    if (form.scene && (kind != QLatin1String("image") || form.references.isEmpty())) {
        emit refused(tr("Add the photo with what you want to take to another scene."));
        return 0;
    }
    for (const Lora& lora : form.loras)
        for (const QString& file : {lora.high, lora.low})
            if (!file.isEmpty() && file != QLatin1String("-") && !QFileInfo(file).isFile()) {
                emit refused(tr("This LoRA is no longer there: %1").arg(QFileInfo(file).fileName()));
                return 0;
            }
    QString why;
    const qint64 id = m_store.add(kind, model, form, qBound(1, variants, kMaxVariants), &why);
    if (id == 0) {
        qWarning().noquote() << "estudio: no se pudo guardar la petición:" << why;
        emit refused(tr("The request could not be saved to disk."));
        return 0;
    }
    reload();
    // Pedir algo nuevo sigue la cola si estaba parada.
    resume();
    return id;
}

QString Studio::needsPhoto() {
    return tr("This model starts from a photo: add one.");
}

qint64 Studio::addVariant(qint64 request) {
    const qint64 id = m_store.addVariant(request);
    if (id == 0)
        return 0;
    reload();
    resume();
    return id;
}

void Studio::retry(qint64 id) {
    std::optional<Result> result = m_store.result(id);
    if (!result || (result->state != Result::State::Failed && result->state != Result::State::Stopped))
        return;
    result->state = Result::State::Pending;
    result->error.clear();
    if (!m_store.update(*result))
        return;
    reload();
    resume();
}

void Studio::stop() {
    if (m_phase == Phase::None || m_phase == Phase::Closing || m_stopping) {
        // Esperando a que el chat acabe: la cola se queda parada.
        if (m_waiting) {
            setWaiting(false);
            setPaused(true);
        }
        return;
    }
    m_stopping = true;
    if (m_phase == Phase::Card)
        return;   // se ve en `cardGranted`
    report(QStringLiteral("stop"));
    if (m_phase == Phase::Generating && !m_requestId.isEmpty()) {
        m_runtime.cancel(m_requestId);
        m_patience.start();
        return;
    }
    m_runtime.shutdown();
}

void Studio::resume() {
    setPaused(false);
    next();
}

bool Studio::removeResult(qint64 id) {
    if (m_phase != Phase::None && m_result.id == id)
        return false;
    const bool ok = m_store.removeResult(id);
    if (ok)
        reload();
    return ok;
}

bool Studio::removeRequest(qint64 id) {
    if (m_phase != Phase::None && m_job.id == id && m_result.id != 0)
        return false;
    const bool ok = m_store.removeRequest(id);
    if (ok)
        reload();
    return ok;
}

QString Studio::importPicture(const QString& source) {
    const QString name = m_store.importPicture(localFile(source));
    if (name.isEmpty())
        emit refused(tr("That picture cannot be read."));
    return name;
}

QString Studio::saveCopy(qint64 id, const QUrl& target) const {
    const std::optional<Result> result = m_store.result(id);
    const QString from = result ? m_store.path(result->file) : QString();
    const QString to = target.isLocalFile() ? target.toLocalFile() : target.toString();
    if (from.isEmpty() || !QFileInfo::exists(from))
        return tr("The file is no longer there.");
    if (QFileInfo(from) == QFileInfo(to))
        return {};
    // El diálogo ya preguntó si se pisa el que hubiera.
    if (QFileInfo::exists(to) && !QFile::remove(to))
        return tr("The file could not be replaced.");
    QFile file(from);
    return file.copy(to) ? QString() : file.errorString();
}

QVariantList Studio::lorasOf(const QStringList& files) const {
    QStringList paths;
    for (const QString& file : files)
        paths.append(localFile(file));
    return lorasToJson(lorasIn(paths)).toVariantList();
}

QVariantMap Studio::capabilities(const QString& kind, const QString& model) const {
    const QJsonObject announced = m_store.announcement(model);
    const bool known = announced.value(QStringLiteral("kind")).toString() == kind;
    QVariantMap out{{QStringLiteral("known"), known}};
    if (kind == QLatin1String("video")) {
        const VideoInfo caps = VideoInfo::fromAnnouncement(announced.value(QStringLiteral("video")).toObject());
        QVariantList resolutions;
        for (const VideoInfo::Resolution& one : caps.resolutions)
            resolutions.append(one.name);
        out.insert({{QStringLiteral("resolutions"), resolutions},
                    {QStringLiteral("resolution"), caps.defaultResolution},
                    {QStringLiteral("fps"), caps.fps},
                    {QStringLiteral("minSeconds"), known ? caps.secondsOf(caps.minFrames) : 1.0},
                    {QStringLiteral("maxSeconds"), known ? caps.secondsOf(caps.maxFrames) : 5.0},
                    {QStringLiteral("seconds"), known ? caps.secondsOf(caps.defaultFrames) : 5.0},
                    {QStringLiteral("steps"), caps.defaultSteps},
                    {QStringLiteral("stepsFixed"), caps.stepsFixed},
                    {QStringLiteral("guidance"), caps.guidance},
                    {QStringLiteral("minGuidance"), caps.minGuidance},
                    {QStringLiteral("maxGuidance"), caps.maxGuidance},
                    {QStringLiteral("negative"), caps.negativePrompt},
                    {QStringLiteral("firstFrame"), caps.firstFrame},
                    {QStringLiteral("photoRequired"), caps.photoRequired},
                    {QStringLiteral("lastFrame"), caps.lastFrame},
                    {QStringLiteral("references"), caps.references},
                    // Sus ficheros son de este equipo: el motor de otro no los ve.
                    {QStringLiteral("loras"), remote() ? 0 : caps.maxLoras},
                    {QStringLiteral("transparent"), false}});
        return out;
    }
    const ImageInfo caps = ImageInfo::fromAnnouncement(announced.value(QStringLiteral("image")).toObject());
    out.insert({{QStringLiteral("steps"), caps.defaultSteps},
                {QStringLiteral("stepsFixed"), caps.stepsFixed},
                {QStringLiteral("references"), !known || caps.references ? 1 : 0},
                // Seguro, no por si acaso: para ofrecer llevar una foto a otra escena.
                {QStringLiteral("scenes"), known && caps.references},
                {QStringLiteral("transparent"), known && caps.alpha}});
    return out;
}

QVariantMap Studio::outcome(const QString& kind, const QString& model, const QVariantMap& values) const {
    const Form form = Form::fromJson(QJsonObject::fromVariantMap(values));
    const QJsonObject announced = m_store.announcement(model);
    if (announced.value(QStringLiteral("kind")).toString() != kind)
        return {};
    const QString first = kind == QLatin1String("video") ? form.firstFrame : form.references.value(0);
    const QSize picture = first.isEmpty() ? QSize() : pictureSize(m_store.path(first));
    if (kind == QLatin1String("video")) {
        const VideoInfo caps = VideoInfo::fromAnnouncement(announced.value(QStringLiteral("video")).toObject());
        const QSize size = videoSizeFor(form, caps, picture);
        const int frames = form.seconds > 0 ? caps.framesFor(form.seconds) : caps.defaultFrames;
        return {{QStringLiteral("width"), size.width()}, {QStringLiteral("height"), size.height()},
                {QStringLiteral("frames"), frames}, {QStringLiteral("fps"), caps.fps}};
    }
    const QSize size = imageSizeFor(
        form, ImageInfo::fromAnnouncement(announced.value(QStringLiteral("image")).toObject()), picture);
    return {{QStringLiteral("width"), size.width()}, {QStringLiteral("height"), size.height()}};
}

// ---- La cola ----

void Studio::setPhase(Phase phase) {
    if (phase == m_phase)
        return;
    const bool was = working();
    m_phase = phase;
    if (working() != was)
        emit workingChanged();
}

void Studio::setWaiting(bool waiting) {
    if (waiting == m_waiting)
        return;
    m_waiting = waiting;
    emit workingChanged();
}

void Studio::setPaused(bool paused) {
    if (paused == m_paused)
        return;
    m_paused = paused;
    emit workingChanged();
}

void Studio::report(const QString& phase, int step, int steps, double fraction) {
    if (phase.isEmpty()) {
        m_done = 0;
        m_current.clear();
        emit currentChanged();
        return;
    }
    const bool denoise = phase == QLatin1String("denoise");
    const double part = fraction >= 0 ? fraction : denoise && steps > 0 ? double(step) / steps : 0;
    if (denoise)
        m_done = qMax(m_done, kDenoiseShare * part);
    else if (phase == QLatin1String("decode"))
        m_done = qMax(m_done, kDenoiseShare + (1 - kDenoiseShare) * part);
    // Lo que falta, por lo que lleva; al principio no se sabe.
    int left = -1;
    if (denoise && !m_clock.isValid()) {
        m_clock.start();
        m_clockFrom = part;
    } else if (denoise && part - m_clockFrom > 0.015) {
        // A un video le queda además hacer el fichero.
        const double after = m_job.kind == QLatin1String("video") ? (1 - kDenoiseShare) / kDenoiseShare : 0;
        left = int(m_clock.elapsed() * (1 - part + after) / (part - m_clockFrom) / 1000);
    }
    // El motor cuenta los pasos acabados; con la fracción se sabe que va por el siguiente.
    const int at = denoise && fraction >= 0 && fraction < 1 ? qMin(step + 1, steps) : step;
    m_current = {{QStringLiteral("request"), m_job.id}, {QStringLiteral("result"), m_result.id},
                 {QStringLiteral("kind"), m_job.kind},  {QStringLiteral("phase"), phase},
                 {QStringLiteral("step"), at},          {QStringLiteral("steps"), steps},
                 {QStringLiteral("fraction"), fraction}, {QStringLiteral("done"), m_done},
                 {QStringLiteral("left"), left}};
    emit currentChanged();
}

// Lo siguiente que toca: pedir la tarjeta, cargar el modelo, generar o, si no
// queda nada, cerrar el motor y devolverla.
void Studio::next() {
    if (m_phase != Phase::None && m_phase != Phase::Generating)
        return;
    if (m_phase == Phase::Generating && m_result.id != 0)
        return;   // aún está con uno
    const std::optional<Result> result = m_paused ? std::nullopt : m_store.next();
    const std::optional<Request> request = result ? m_store.request(result->requestId) : std::nullopt;
    if (!request) {
        setWaiting(false);
        if (m_phase == Phase::Generating)
            closeEngine();
        return;
    }
    if (m_phase == Phase::None) {
        if (m_takeCard && !m_takeCard()) {
            setWaiting(true);
            return;
        }
        m_job = *request;
        m_result = *result;
        m_stopping = false;
        setPhase(Phase::Card);
        setWaiting(false);
        report(QStringLiteral("card"));
        if (!m_takeCard)
            cardGranted();
        return;
    }
    // Ya tiene la tarjeta: con el mismo modelo cargado, sigue; si no, lo cambia.
    m_job = *request;
    m_result = *result;
    m_stopping = false;
    launch();
}

void Studio::cardGranted() {
    if (m_phase != Phase::Card)
        return;
    if (m_stopping) {
        settle(Result::State::Stopped);
        return;
    }
    launch();
}

void Studio::tryAgain() {
    if (m_waiting && m_phase == Phase::None)
        next();
}

// Lo que se estaba haciendo ha acabado: se apunta y se sigue con lo siguiente.
void Studio::settle(Result::State state, const QString& error) {
    m_patience.stop();
    m_requestId.clear();
    const qint64 id = std::exchange(m_result.id, 0);
    Result done = m_result;
    done.id = id;
    done.state = state;
    done.error = error;
    if (!m_store.update(done))
        qWarning() << "estudio: no se pudo apuntar cómo acabó el resultado" << id;
    if (std::exchange(m_stopping, false) && m_store.pending() > 0)
        setPaused(true);
    reload();
    report({});
    emit finished(id, error);
    // Con el motor aún abierto se sigue en él; `next` lo cierra si no queda nada.
    if (m_runtime.running()) {
        setPhase(Phase::Generating);
        next();
    } else {
        setPhase(Phase::None);
        emit cardReleased();
        next();
    }
}

}
