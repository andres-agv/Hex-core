#include "hexcore/stop_signals.hpp"

#include <QCoreApplication>
#include <QSocketNotifier>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace hexcore {

#ifdef Q_OS_UNIX

namespace {
int g_pipe[2] = {-1, -1};

// Aquí casi nada está permitido: solo se avisa al hilo de la ventana.
void noticed(int) {
    const int before = errno;
    const char one = 1;
    [[maybe_unused]] const ssize_t written = ::write(g_pipe[1], &one, 1);
    errno = before;
}
}

void quitOnStopSignals() {
    if (g_pipe[0] >= 0 || ::pipe(g_pipe) != 0)
        return;
    for (const int end : g_pipe) {
        ::fcntl(end, F_SETFD, FD_CLOEXEC);
        ::fcntl(end, F_SETFL, O_NONBLOCK);
    }
    auto* notifier = new QSocketNotifier(g_pipe[0], QSocketNotifier::Read, qApp);
    QObject::connect(notifier, &QSocketNotifier::activated, qApp, [notifier] {
        notifier->setEnabled(false);
        qInfo("Hex: el sistema pide que acabe");
        // `exit` y no `quit`: `quit` pregunta a la ventana, que con el segundo
        // plano puesto dice que no.
        QCoreApplication::exit(0);
    });
    struct sigaction action {};
    action.sa_handler = noticed;
    ::sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    for (const int signal : {SIGTERM, SIGINT, SIGHUP}) {
        // La que ya venía ignorada se queda así: con `nohup`, cerrar la terminal
        // no cierra Hex.
        struct sigaction before {};
        if (::sigaction(signal, nullptr, &before) == 0 && before.sa_handler != SIG_IGN)
            ::sigaction(signal, &action, nullptr);
    }
}

#else

void quitOnStopSignals() {}

#endif

}
