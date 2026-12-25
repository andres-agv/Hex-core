#include "video_thumbs.hpp"

#include <QFileInfo>
#include <QImage>
#include <QMediaPlayer>
#include <QUrl>
#include <QVideoFrame>
#include <QVideoSink>

namespace hexui {

namespace {
QString thumbOf(const QString& video) { return video + QStringLiteral(".jpg"); }
}

VideoThumbs::VideoThumbs(QObject* parent) : QObject(parent) {
    m_patience.setSingleShot(true);
    m_patience.setInterval(10000);
    connect(&m_patience, &QTimer::timeout, this, &VideoThumbs::finish);
}

VideoThumbs::~VideoThumbs() = default;

QString VideoThumbs::of(const QString& video) {
    if (video.isEmpty())
        return {};
    if (QFileInfo::exists(thumbOf(video)))
        return thumbOf(video);
    if (video != m_current && !m_queue.contains(video) && !m_failed.contains(video) && QFileInfo::exists(video)) {
        m_queue.append(video);
        QTimer::singleShot(0, this, &VideoThumbs::next);
    }
    return {};
}

void VideoThumbs::forget(const QString& video) {
    m_queue.removeAll(video);
    if (video == m_current && m_player)
        m_player->setSource({});
}

void VideoThumbs::next() {
    if (!m_current.isEmpty() || m_queue.isEmpty())
        return;
    m_current = m_queue.takeFirst();
    if (!m_player) {
        m_player = std::make_unique<QMediaPlayer>();
        m_sink = std::make_unique<QVideoSink>();
        m_player->setVideoSink(m_sink.get());
        connect(m_sink.get(), &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame& frame) {
            if (m_current.isEmpty() || !frame.isValid() || QFileInfo::exists(thumbOf(m_current)))
                return;
            const QImage image = frame.toImage();
            if (image.isNull())
                return;
            image.scaled(320, 320, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                .convertToFormat(QImage::Format_RGB888).save(thumbOf(m_current), "JPG", 85);
            // Fuera de su propia señal: ahí no se puede parar el reproductor.
            QTimer::singleShot(0, this, &VideoThumbs::finish);
        });
        connect(m_player.get(), &QMediaPlayer::errorOccurred, this,
                [this] { QTimer::singleShot(0, this, &VideoThumbs::finish); });
    }
    m_patience.start();
    m_player->setSource(QUrl::fromLocalFile(m_current));
    m_player->play();
}

void VideoThumbs::finish() {
    if (m_current.isEmpty())
        return;
    m_patience.stop();
    m_player->stop();
    m_player->setSource({});
    const QString done = std::exchange(m_current, {});
    if (QFileInfo::exists(thumbOf(done)))
        emit made(done);
    else
        m_failed.insert(done);
    next();
}

}
