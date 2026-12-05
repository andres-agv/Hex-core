#include "hexcore/file_download.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include "hexcore/version.hpp"

namespace hexcore {

namespace {
// Lo ya bajado se vuelve a leer a trozos, para no parar la interfaz.
const qint64 kHashChunk = 16LL * 1024 * 1024;
}

FileDownload::FileDownload(QNetworkAccessManager* network, Spec spec, QObject* parent)
    : QObject(parent), m_network(network), m_spec(std::move(spec)) {}

FileDownload::~FileDownload() {
    close();
}

qint64 FileDownload::bytesOnDisk(const Spec& spec) {
    const QFileInfo done(spec.target);
    if (done.exists() && done.size() == spec.size)
        return spec.size;
    const QFileInfo part(spec.target + QStringLiteral(".part"));
    return part.exists() ? qMin(part.size(), spec.size) : 0;
}

void FileDownload::start() {
    if (m_state == QLatin1String("downloading") || m_state == QLatin1String("verifying"))
        return;
    m_error.clear();
    m_received = 0;
    QDir().mkpath(QFileInfo(m_spec.target).absolutePath());
    m_hash = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    // Ya está entero: solo se comprueba.
    if (const QFileInfo done(m_spec.target); done.exists() && done.size() == m_spec.size) {
        m_file = std::make_unique<QFile>(m_spec.target);
        if (!m_file->open(QIODevice::ReadOnly)) {
            fail(tr("Could not read %1: %2").arg(done.fileName(), m_file->errorString()), false);
            return;
        }
        m_state = QStringLiteral("verifying");
        emit progress();
        hashExisting(m_spec.size, true);
        return;
    }
    qint64 have = QFileInfo(partPath()).size();
    if (have > m_spec.size) {
        QFile::remove(partPath());
        have = 0;
    }
    m_file = std::make_unique<QFile>(partPath());
    if (!m_file->open(QIODevice::ReadWrite)) {
        fail(tr("Could not write %1: %2").arg(QFileInfo(m_spec.target).fileName(), m_file->errorString()), false);
        return;
    }
    m_state = have > 0 ? QStringLiteral("verifying") : QStringLiteral("downloading");
    emit progress();
    if (have > 0)
        hashExisting(have, false);
    else
        request();
}

void FileDownload::hashExisting(qint64 have, bool complete) {
    if (m_state != QLatin1String("verifying") || !m_file)
        return;
    const QByteArray chunk = m_file->read(qMin(kHashChunk, have - m_received));
    if (chunk.isEmpty()) {
        fail(tr("Could not read what was already downloaded."), false);
        return;
    }
    m_hash->addData(chunk);
    m_received += chunk.size();
    emit progress();
    if (m_received < have) {
        QTimer::singleShot(0, this, [this, have, complete] { hashExisting(have, complete); });
        return;
    }
    if (complete) {
        // El fichero final ya estaba: si no cuadra, se baja de nuevo entero.
        m_file->close();
        m_file.reset();
        if (m_hash->result().toHex() == m_spec.sha256) {
            m_state = QStringLiteral("done");
            emit progress();
            emit finished(true);
            return;
        }
        QFile::remove(m_spec.target);
        m_state = QStringLiteral("stopped");
        start();
        return;
    }
    m_state = QStringLiteral("downloading");
    emit progress();
    request();
}

void FileDownload::request() {
    if (m_received >= m_spec.size) {
        finish();
        return;
    }
    QNetworkRequest request(m_spec.url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Hex-core/%1").arg(version()));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(kStallMs);
    if (m_received > 0)
        request.setRawHeader("Range", "bytes=" + QByteArray::number(m_received) + '-');
    m_sawBody = false;
    QNetworkReply* reply = m_network->get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        if (m_reply != reply)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (!m_sawBody) {
            m_sawBody = true;
            if (status >= 400)
                return;   // se cuenta al acabar
            // El servidor no hizo caso del trozo pedido: se empieza de cero.
            if (m_received > 0 && status != 206) {
                m_file->resize(0);
                m_file->seek(0);
                m_hash->reset();
                m_received = 0;
            }
        }
        if (status >= 400)
            return;
        const QByteArray data = reply->readAll();
        if (m_file->write(data) != data.size()) {
            fail(tr("Could not write %1: %2").arg(QFileInfo(m_spec.target).fileName(), m_file->errorString()), true);
            return;
        }
        m_hash->addData(data);
        m_received += data.size();
        if (m_received > m_spec.size) {
            fail(tr("%1 is bigger than expected; it was thrown away.").arg(QFileInfo(m_spec.target).fileName()),
                 false);
            return;
        }
        emit progress();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (m_reply != reply)
            return;
        m_reply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // Se pidió desde el final: ya estaba entero.
        if (status == 416 && m_received == m_spec.size) {
            finish();
            return;
        }
        if (reply->error() != QNetworkReply::NoError || status >= 400) {
            const QString why = status >= 400 ? tr("the server answered %1").arg(status) : reply->errorString();
            fail(tr("The download stopped (%1). What was downloaded is kept; it can go on later.").arg(why), true);
            return;
        }
        if (m_received < m_spec.size) {
            fail(tr("The download ended early. What was downloaded is kept; it can go on later."), true);
            return;
        }
        finish();
    });
}

void FileDownload::finish() {
    const QByteArray sum = m_hash->result().toHex();
    m_file->close();
    if (m_received != m_spec.size || sum != m_spec.sha256) {
        fail(tr("%1 does not match what was expected, so it was thrown away. Try again.")
                 .arg(QFileInfo(m_spec.target).fileName()),
             false);
        return;
    }
    QFile::remove(m_spec.target);
    if (!m_file->rename(m_spec.target)) {
        fail(tr("Could not put %1 in its place: %2").arg(QFileInfo(m_spec.target).fileName(), m_file->errorString()),
             true);
        return;
    }
    m_file.reset();
    m_hash.reset();
    m_state = QStringLiteral("done");
    emit progress();
    emit finished(true);
}

void FileDownload::fail(const QString& error, bool keepPart) {
    close();
    if (!keepPart) {
        QFile::remove(partPath());
        m_received = 0;
    }
    m_state = QStringLiteral("failed");
    m_error = error;
    emit progress();
    emit finished(false);
}

void FileDownload::stop() {
    if (m_state != QLatin1String("downloading") && m_state != QLatin1String("verifying"))
        return;
    close();
    m_state = QStringLiteral("stopped");
    emit progress();
}

void FileDownload::close() {
    if (QNetworkReply* reply = m_reply) {
        m_reply = nullptr;
        reply->abort();
    }
    if (m_file)
        m_file->close();
    m_file.reset();
    m_hash.reset();
}

}
