#include "background.hpp"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QCryptographicHash>
#include <QIcon>
#include <QLocalSocket>
#include <QMenu>
#include <QProcess>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QTimer>

namespace hexui {

namespace {
// Lo que se pide que dure un aviso (el sistema puede tener su propio tiempo).
constexpr int kNoticeMs = 10000;
}

Background::Background(QQuickWindow* window, hexcore::Settings& settings, const QString& serverName, QObject* parent)
    : QObject(parent), m_window(window), m_settings(settings) {
    // Con la ventana escondida no queda ninguna a la vista: Hex sale solo
    // cuando se pide (el cierre sin segundo plano o el menú del icono).
    QGuiApplication::setQuitOnLastWindowClosed(false);
    window->installEventFilter(this);
    connect(qApp, &QGuiApplication::commitDataRequest, this, [this] { m_leaving = true; });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { m_leaving = true; });

    // El otro Hex llama y la ventana sale. El nombre es de esta carpeta de
    // datos, que este Hex tiene cerrada con su cerrojo: uno que quedara de un
    // Hex muerto se puede quitar.
    QLocalServer::removeServer(serverName);
    if (!m_server.listen(serverName))
        qWarning("No se pudo abrir el canal entre Hex: %s", qPrintable(m_server.errorString()));
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket* socket = m_server.nextPendingConnection()) {
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            show();
        }
    });

    // El icono solo con QApplication (la bandeja es de Qt Widgets) y si el
    // escritorio tiene dónde ponerlo.
    if (qobject_cast<QApplication*>(qApp) && QSystemTrayIcon::isSystemTrayAvailable()) {
        m_menu = new QMenu();
        m_open = m_menu->addAction(QString(), this, &Background::show);
        m_menu->addSeparator();
        m_quit = m_menu->addAction(QString(), this, [this] {
            m_leaving = true;
            QCoreApplication::quit();
        });
        m_tray = new QSystemTrayIcon(QIcon(QStringLiteral(":/qt/qml/HexCore/assets/hex.png")), this);
        m_tray->setContextMenu(m_menu);
        connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
                show();
        });
        connect(m_tray, &QSystemTrayIcon::messageClicked, this, &Background::openNotice);
        m_hideTray.setSingleShot(true);
        m_hideTray.setInterval(kNoticeMs + 5000);
        connect(&m_hideTray, &QTimer::timeout, this, [this] { m_tray->setVisible(m_settings.keepInBackground()); });
        retranslate();
        // Los textos del menú, en el idioma elegido (la traducción ya está
        // puesta: se conectó antes, en `loadMainWindow`).
        connect(&settings, &hexcore::Settings::languageChanged, this, &Background::retranslate);
        m_tray->setVisible(settings.keepInBackground());
        connect(&settings, &hexcore::Settings::keepInBackgroundChanged, this,
                [this] { m_tray->setVisible(m_settings.keepInBackground()); });
    }
    // Arrancó escondida (`--background`) y no hay icono con que abrirla: a la
    // barra de tareas, minimizada.
    if (!m_tray && !window->isVisible())
        window->showMinimized();
}

Background::~Background() {
    delete m_menu;
}

QString Background::serverName(const QDir& data) {
    const QByteArray path = QDir::cleanPath(data.absolutePath()).toUtf8();
    return QStringLiteral("hex-core-")
        + QString::fromLatin1(QCryptographicHash::hash(path, QCryptographicHash::Sha256).toHex().left(16));
}

bool Background::askToShow(const QString& serverName) {
    QLocalSocket socket;
    socket.connectToServer(serverName);
    if (!socket.waitForConnected(2000))
        return false;
    socket.write("show\n");
    socket.waitForBytesWritten(1000);
    socket.disconnectFromServer();
    return true;
}

void Background::show() {
    if (!m_window)
        return;
    if (m_window->visibility() == QWindow::Minimized || !m_window->isVisible())
        m_window->showNormal();
    m_window->raise();
    m_window->requestActivate();
}

bool Background::notify(const hexcore::Notice& notice) {
    const bool inFront = m_window && m_window->isVisible() && m_window->isActive();
    if (inFront && notice.kind != QLatin1String("watcher"))
        return false;
    m_notice = notice;
    // Y en la barra de tareas, para quien no vea el aviso.
    if (m_window && m_window->isVisible() && !inFront)
        m_window->alert(0);
    if (m_tray) {
        // Sin segundo plano no hay icono, y sin icono el sistema no enseña nada.
        if (!m_tray->isVisible()) {
            m_tray->show();
            m_hideTray.start();
        }
        m_tray->showMessage(notice.title, notice.text, m_tray->icon(), kNoticeMs);
        return true;
    }
#ifdef Q_OS_LINUX
    // Un escritorio sin bandeja (GNOME). El texto puede venir de fuera: va como
    // argumento, tras «--», y sin marcas.
    if (const QString program = QStandardPaths::findExecutable(QStringLiteral("notify-send")); !program.isEmpty())
        return QProcess::startDetached(program, {QStringLiteral("--app-name=Hex"), QStringLiteral("--"), notice.title,
                                                 notice.text.toHtmlEscaped()});
#endif
    return false;
}

void Background::openNotice() {
    show();
    if (m_window && m_window->metaObject()->indexOfMethod("openNotice(QVariant,QVariant)") >= 0)
        QMetaObject::invokeMethod(m_window, "openNotice", Q_ARG(QVariant, m_notice.kind),
                                  Q_ARG(QVariant, double(m_notice.conversation)));
}

bool Background::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_window && (event->type() == QEvent::KeyPress || event->type() == QEvent::MouseButtonPress ||
                                event->type() == QEvent::Wheel || event->type() == QEvent::TouchBegin))
        emit used();
    if (watched != m_window || event->type() != QEvent::Close)
        return QObject::eventFilter(watched, event);
    if (!m_leaving && m_settings.keepInBackground()) {
        event->ignore();
        if (m_tray)
            m_window->hide();
        else
            m_window->showMinimized();
        return true;
    }
    // Cerrar de verdad: Hex sale (ya no lo hace solo al cerrar la última).
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
    return QObject::eventFilter(watched, event);
}

void Background::retranslate() {
    if (!m_tray)
        return;
    m_tray->setToolTip(QStringLiteral("Hex"));
    m_open->setText(tr("Open Hex"));
    m_quit->setText(tr("Quit Hex"));
}

}
