// Studio: el motor que hace las imágenes y los videos, y lo que devuelve.
#include "hexcore/studio/studio.hpp"

#include "hexcore/image.hpp"

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QSaveFile>

namespace hexcore::studio {

void Studio::connectEngine() {
    connect(&m_runtime, &RuntimeClient::eventReceived, this, [this](const QJsonObject& event) {
        // Lo que admite el modelo se guarda: con ello se pinta el formulario la
        // próxima vez, sin cargarlo.
        if (event.value(QStringLiteral("type")).toString() == QLatin1String("ready") && m_phase == Phase::Loading)
            m_store.keepAnnouncement(m_job.model, event.value(QStringLiteral("model")).toObject());
    });
    connect(&m_runtime, &RuntimeClient::ready, this, [this] {
        if (m_phase == Phase::Loading)
            send();
    });
    connect(&m_runtime, &RuntimeClient::generationProgress, this,
            [this](const QString& id, const QString& phase, int step, int steps, double fraction) {
        if (!id.isEmpty() && id == m_requestId && !m_stopping)
            report(phase, step, steps, fraction);
    });
    connect(&m_runtime, &RuntimeClient::imageReceived, this, &Studio::received);
    connect(&m_runtime, &RuntimeClient::videoReceived, this, &Studio::received);
    connect(&m_runtime, &RuntimeClient::requestFailed, this,
            [this](const QString& id, const QString& code, const QString& message, const QJsonObject&) {
        if (id.isEmpty() || id != m_requestId)
            return;
        if (code == QLatin1String("cancelled") || m_stopping)
            settle(Result::State::Stopped);
        else if (code == QLatin1String("insufficient_vram"))
            settle(Result::State::Failed,
                   m_job.kind == QLatin1String("video")
                       ? tr("It does not fit in the graphics card. Try a lower quality or a shorter video.")
                       : tr("It does not fit in the graphics card. Try a lower quality."));
        else if (code == QLatin1String("insufficient_ram"))
            settle(Result::State::Failed,
                   tr("There is not enough free memory (RAM) in this computer. Close what you are not using and try again."));
        else if (code == QLatin1String("invalid_lora"))
            settle(Result::State::Failed, tr("One of the LoRA files cannot be used with this model: %1").arg(message));
        else
            settle(Result::State::Failed, message.isEmpty() ? code : message);
    });
    // Si ni siquiera arrancó no habrá `stopped`: se mira en la vuelta siguiente.
    connect(&m_runtime, &RuntimeClient::failed, this, [this](const QString& reason) {
        m_engineError = reason;
        QTimer::singleShot(0, this, &Studio::lost);
    });
    connect(&m_runtime, &RuntimeClient::stopped, this, &Studio::lost);
    connect(&m_runtime, &RuntimeClient::diagnostic, this,
            [](const QString& line) { qInfo().noquote() << "motor del Estudio:" << line; });
    // Se pidió cancelar y no contesta: se corta.
    connect(&m_patience, &QTimer::timeout, &m_runtime, &RuntimeClient::abort);
}

// Carga el modelo de lo que toca; si ya es el que hay, a generar.
void Studio::launch() {
    // Mirar un modelo no es motivo para hacer esperar.
    if (m_scout.running())
        m_scout.abort();
    if (m_runtime.running()) {
        if (m_loadedModel == m_job.model && m_loadedRuntime == m_runtimePath) {
            send();
            return;
        }
        // Se cierra este y, al pararse, `lost` lanza el otro.
        setPhase(Phase::Loading);
        report(QStringLiteral("load"));
        m_loadedModel.clear();
        m_runtime.shutdown();
        return;
    }
    setPhase(Phase::Loading);
    report(QStringLiteral("load"));
    m_result.state = Result::State::Running;
    m_store.update(m_result);
    reload();
    m_loadedModel = m_job.model;
    m_loadedRuntime = m_runtimePath;
    m_engineError.clear();
    m_runtime.start(m_runtimePath, {QStringLiteral("--model"), m_job.model});
}

void Studio::closeEngine() {
    setPhase(Phase::Closing);
    m_loadedModel.clear();
    m_runtime.shutdown();
}

// El motor se cerró o falló: porque se le pidió (al acabar la cola, al cambiar
// de modelo o al parar) o porque se cayó.
void Studio::lost() {
    // Tras un fallo puede seguir en marcha un momento: `stopped` lo dirá.
    if (m_phase == Phase::None || m_phase == Phase::Card || m_runtime.running())
        return;
    if (m_phase == Phase::Closing) {
        setPhase(Phase::None);
        emit cardReleased();
        // Por si se pidió algo mientras se cerraba.
        next();
        return;
    }
    if (m_result.id == 0)
        return;
    if (m_phase == Phase::Loading && m_loadedModel.isEmpty() && !m_stopping) {
        launch();
        return;
    }
    if (m_stopping) {
        settle(Result::State::Stopped);
        return;
    }
    // Se cayó: lo que quede en la cola espera a que la persona diga, para no
    // caer una vez detrás de otra.
    const QString reason = m_engineError.isEmpty() ? tr("The engine stopped.") : m_engineError;
    if (m_store.pending() > 0)
        setPaused(true);
    settle(Result::State::Failed, reason);
}

bool Studio::attach(const QString& name, const char* key, QJsonObject* params, QString* why) {
    if (name.isEmpty())
        return true;
    RgbImage image;
    const bool keepAlpha = m_job.kind == QLatin1String("image") && m_runtime.model().image.alpha;
    if (!loadRgbImage(m_store.path(name), &image, why, keepAlpha))
        return false;
    const QString id = m_runtime.sendImage(image.pixels, image.width, image.height, image.stride, image.alpha);
    if (key) {
        params->insert(QLatin1String(key), id);
    } else {
        QJsonArray ids = params->value(QStringLiteral("attachment_ids")).toArray();
        ids.append(id);
        params->insert(QStringLiteral("attachment_ids"), ids);
    }
    return true;
}

void Studio::send() {
    const ModelInfo& model = m_runtime.model();
    const Form& form = m_job.form;
    const bool video = m_job.kind == QLatin1String("video");
    // El catálogo puede no conocer el fichero: lo que es de verdad lo dice el motor.
    if (model.kind != m_job.kind) {
        setPhase(Phase::Generating);
        settle(Result::State::Failed, video ? tr("That model does not create videos.") : tr("That model does not create images."));
        return;
    }
    const QString first = video ? form.firstFrame : form.references.value(0);
    const QSize picture = first.isEmpty() ? QSize() : pictureSize(m_store.path(first));
    const QSize size = video ? videoSizeFor(form, model.video, picture) : imageSizeFor(form, model.image, picture);
    // La semilla la elige Hex si no la pone la persona: así se sabe aunque falle.
    if (m_result.seed < 0)
        m_result.seed = QRandomGenerator::global()->bounded(qint64(0), qint64(1) << 31);
    QJsonObject params{{QStringLiteral("prompt"), form.enginePrompt()},
                       {QStringLiteral("width"), size.width()},
                       {QStringLiteral("height"), size.height()},
                       {QStringLiteral("seed"), m_result.seed}};
    // Los pasos de una escena son los del video que vendrá.
    if (form.steps > 0 && !form.scene && !(video ? model.video.stepsFixed : model.image.stepsFixed))
        params.insert(QStringLiteral("steps"), form.steps);
    QString why;
    bool ok = true;
    if (video) {
        params.insert(QStringLiteral("frames"),
                      form.seconds > 0 ? model.video.framesFor(form.seconds) : model.video.defaultFrames);
        if (form.guidance >= 0 && model.video.maxGuidance > 0)
            params.insert(QStringLiteral("guidance"),
                          qBound(model.video.minGuidance, form.guidance, model.video.maxGuidance));
        if (model.video.negativePrompt && !form.negativePrompt.isEmpty())
            params.insert(QStringLiteral("negative_prompt"), form.negativePrompt);
        if ((!form.firstFrame.isEmpty() && !model.video.firstFrame) || (!form.lastFrame.isEmpty() && !model.video.lastFrame)) {
            why = tr("That model cannot start or end on a picture.");
            ok = false;
        } else if (model.video.photoRequired && form.firstFrame.isEmpty()) {
            // Al pedirlo aún no se sabía qué admite.
            why = needsPhoto();
            ok = false;
        }
        // El que siempre parte de una foto la espera como único adjunto.
        ok = ok && attach(form.firstFrame, model.video.photoRequired ? nullptr : "first_frame", &params, &why) &&
             attach(form.lastFrame, "last_frame", &params, &why);
        if (ok && !form.loras.isEmpty()) {
            // Con el motor de otro equipo las rutas serían de allí.
            ok = model.video.maxLoras > 0 && !remote();
            if (ok) {
                params.insert(QStringLiteral("loras"), lorasToJson(form.loras.mid(0, model.video.maxLoras)));
            } else {
                why = remote() ? tr("LoRA files only work with the engine of this computer.")
                               : tr("That model does not take LoRA files.");
            }
        }
        for (int i = 0; ok && i < qMin<int>(form.references.size(), model.video.references); ++i)
            ok = attach(form.references.at(i), nullptr, &params, &why);
    } else {
        if (form.transparent && model.image.alpha)
            params.insert(QStringLiteral("alpha"), true);
        if (!form.references.isEmpty() && !model.image.references) {
            why = tr("That model cannot start from a picture.");
            ok = false;
        }
        for (const QString& one : form.references)
            ok = ok && attach(one, nullptr, &params, &why);
    }
    setPhase(Phase::Generating);
    if (!ok) {
        settle(Result::State::Failed, why);
        return;
    }
    m_result.state = Result::State::Running;
    m_store.update(m_result);
    reload();
    m_clock.invalidate();
    m_took.start();
    report(QStringLiteral("encode"));
    m_requestId = video ? m_runtime.requestVideo(params) : m_runtime.requestImage(params);
}

void Studio::received(const QString& id, const QJsonObject& event, const QByteArray& bytes) {
    if (id.isEmpty() || id != m_requestId)
        return;
    const bool video = m_job.kind == QLatin1String("video");
    // La extensión la pone Hex: lo que diga el motor de otro equipo no decide
    // el nombre de un fichero.
    m_result.file = m_store.nameFor(m_result, video ? QStringLiteral("mp4") : QStringLiteral("png"));
    const QString path = m_store.path(m_result.file);
    bool ok = false;
    if (video) {
        QSaveFile file(path);
        ok = !bytes.isEmpty() && file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
    } else {
        const QImage picture = imageFromEngine(event, bytes);
        ok = !picture.isNull() && picture.save(path, "PNG");
    }
    if (!ok) {
        QFile::remove(path);
        m_result.file.clear();
        settle(Result::State::Failed, tr("The result could not be saved to disk."));
        return;
    }
    const auto number = [&event](const char* key, int most) {
        return qBound(0, event.value(QLatin1String(key)).toInt(), most);
    };
    m_result.width = number("width", 1 << 16);
    m_result.height = number("height", 1 << 16);
    m_result.frames = video ? number("frames", 1 << 14) : 0;
    m_result.fps = video ? number("fps", 240) : 0;
    m_result.steps = number("steps", 1000);
    m_result.seed = event.value(QStringLiteral("seed")).toInteger(m_result.seed);
    m_result.bytes = QFileInfo(path).size();
    m_result.ms = m_took.elapsed();
    settle(Result::State::Done);
}

}
