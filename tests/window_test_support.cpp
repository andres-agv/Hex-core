#include "window_test_support.hpp"

QString absolute(const QString& rest) {
#ifdef Q_OS_WIN
    return QStringLiteral("C:/") + rest;
#else
    return QStringLiteral("/") + rest;
#endif
}

ModelSite::ModelSite() {
    listen(QHostAddress::LocalHost);
    connect(this, &QTcpServer::newConnection, this, [this] {
        QTcpSocket* socket = nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
            QByteArray data = socket->property("data").toByteArray() + socket->readAll();
            socket->setProperty("data", data);
            if (!data.contains("\r\n\r\n"))
                return;
            const QByteArray path = data.split(' ').value(1);
            const QByteArray body = files.value(path);
            socket->write((files.contains(path) ? "HTTP/1.1 200 X\r\n" : "HTTP/1.1 404 X\r\n") +
                          QByteArray("Content-Length: ") + QByteArray::number(body.size()) +
                          "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    });
}

QString ModelSite::url(const QString& path) const {
    return QStringLiteral("http://127.0.0.1:%1%2").arg(serverPort()).arg(path);
}

QString WindowTestBase::textOf(QObject* root, const char* name) {
    QObject* item = root->findChild<QObject*>(QLatin1String(name));
    return item ? item->property("text").toString() : QStringLiteral("<no existe>");
}

bool WindowTestBase::paints(QQuickItem* item, const QString& text) {
    if (item->property("text").toString() == text)
        return true;
    for (QQuickItem* child : item->childItems())
        if (paints(child, text))
            return true;
    return false;
}

QQuickItem* WindowTestBase::paintedWith(QQuickItem* item, const QString& name, const QString& fragment) {
    if (item->objectName() == name && item->property("text").toString().contains(fragment))
        return item;
    for (QQuickItem* child : item->childItems())
        if (QQuickItem* found = paintedWith(child, name, fragment))
            return found;
    return nullptr;
}

bool WindowTestBase::paintsIn(QQuickItem* item, const QString& name, const QString& fragment) {
    return paintedWith(item, name, fragment) != nullptr;
}

QQuickItem* WindowTestBase::painted(QQuickItem* item, const QString& name, const QString& title) {
    if (item->objectName() == name && (title.isNull() || item->property("title").toString() == title))
        return item;
    for (QQuickItem* child : item->childItems())
        if (QQuickItem* found = painted(child, name, title))
            return found;
    return nullptr;
}

QQuickItem* WindowTestBase::shown(QQuickItem* item, const QString& name) {
    if (item->objectName() == name && item->isVisible())
        return item;
    for (QQuickItem* child : item->childItems())
        if (QQuickItem* found = shown(child, name))
            return found;
    return nullptr;
}

void WindowTestBase::resetSettings() {
    // Sin mirar en GitHub si hay un Hex más nuevo.
    qputenv("HEXCORE_UPDATE_MANIFEST", "off");
    m_settings.overrideEngine(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), 0);
    m_settings.setTemperature(-1);
    m_settings.setThinking(0);
    m_settings.setUnloadMinutes(hexcore::Settings::kDefaultUnloadMinutes);
    m_settings.setLanAccess(false);
    m_settings.setTailscaleAccess(false);
    m_settings.setLanguage(QString());
    m_settings.setWebAllowed(true);
    m_settings.forgetAgentTools();
    m_settings.setTheme(QStringLiteral("graphite"));
    m_settings.setAccent(QStringLiteral("mint"));
    m_settings.setModelsFolder(QString());
    m_settings.setCatalogUrl(QString());
    m_settings.setEngineManifest(QString());
    m_settings.setImageModelPath(QString());
    m_settings.setRemoteEngine(false);
    m_settings.forgetRemoteServer();
    m_settings.setLendEngine(false);
}
