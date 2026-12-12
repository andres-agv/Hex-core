#include "hexcore/remote/remote_network.hpp"

#include <QCryptographicHash>
#include <QNetworkInterface>
#include <QSysInfo>

#include <algorithm>

#include "qrcodegen/qrcodegen.hpp"

namespace hexcore {

namespace {

bool privateV4(quint32 a) {
    return (a >> 24) == 10                       // 10/8
           || (a >> 20) == ((172u << 4) | 1)     // 172.16/12
           || (a >> 16) == ((192u << 8) | 168)   // 192.168/16
           || (a >> 16) == ((169u << 8) | 254);  // 169.254/16
}

bool tailscaleV4(quint32 a) {
    return (a >> 22) == ((100u << 2) | 1);   // 100.64/10
}

int preference(quint32 a) {
    if ((a >> 16) == ((192u << 8) | 168))
        return 0;
    if ((a >> 24) == 10)
        return 1;
    return 2;
}

bool virtualInterface(const QNetworkInterface& i) {
    if (i.type() == QNetworkInterface::Virtual || i.type() == QNetworkInterface::Loopback)
        return true;
    const QString name = (i.name() + QLatin1Char(' ') + i.humanReadableName()).toLower();
    static const char* const kVirtual[] = {"vethernet", "virtualbox", "vmware", "hyper-v", "wsl", "tailscale",
                                           "docker", "br-", "virbr", "veth", "zerotier", "vboxnet"};
    for (const char* v : kVirtual)
        if (name.contains(QLatin1String(v)))
            return true;
    return false;
}

}

bool isLanPeer(const QHostAddress& address) {
    bool mapped = false;
    const quint32 v4 = address.toIPv4Address(&mapped);
    if (mapped)
        return v4 == 0x7f000001 || (v4 >> 24) == 127 || privateV4(v4);
    if (address.isLoopback())
        return true;
    if (address.protocol() == QAbstractSocket::IPv6Protocol) {
        const Q_IPV6ADDR a = address.toIPv6Address();
        return (a[0] & 0xfe) == 0xfc                       // fc00::/7
               || (a[0] == 0xfe && (a[1] & 0xc0) == 0x80);  // fe80::/10
    }
    return false;
}

bool isTailscalePeer(const QHostAddress& address) {
    bool v4 = false;
    const quint32 a = address.toIPv4Address(&v4);
    if (v4)
        return tailscaleV4(a);
    if (address.protocol() == QAbstractSocket::IPv6Protocol) {
        const Q_IPV6ADDR b = address.toIPv6Address();
        return b[0] == 0xfd && b[1] == 0x7a && b[2] == 0x11 && b[3] == 0x5c && b[4] == 0xa1 && b[5] == 0xe0;
    }
    return false;
}

QStringList tailscaleAddresses() {
    QStringList out;
    for (const QNetworkInterface& i : QNetworkInterface::allInterfaces()) {
        const auto flags = i.flags();
        if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning))
            continue;
        for (const QNetworkAddressEntry& e : i.addressEntries()) {
            bool ok = false;
            const quint32 a = e.ip().toIPv4Address(&ok);
            if (ok && tailscaleV4(a) && !out.contains(e.ip().toString()))
                out.append(e.ip().toString());
        }
    }
    return out;
}

QStringList lanAddresses() {
    QList<quint32> found;
    for (const QNetworkInterface& i : QNetworkInterface::allInterfaces()) {
        const auto flags = i.flags();
        if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning) || virtualInterface(i))
            continue;
        for (const QNetworkAddressEntry& e : i.addressEntries()) {
            bool ok = false;
            const quint32 a = e.ip().toIPv4Address(&ok);
            // Las de enlace local (169.254) no: salen cuando no hay red de verdad.
            if (ok && privateV4(a) && (a >> 16) != ((169u << 8) | 254) && !found.contains(a))
                found.append(a);
        }
    }
    std::stable_sort(found.begin(), found.end(), [](quint32 a, quint32 b) { return preference(a) < preference(b); });
    QStringList out;
    for (quint32 a : found)
        out.append(QHostAddress(a).toString());
    return out;
}

QString machineId() {
    QByteArray seed = QSysInfo::machineUniqueId();
    if (seed.isEmpty())
        seed = QSysInfo::machineHostName().toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash("hex-engine:" + seed, QCryptographicHash::Sha256).toHex().left(16));
}

bool isAddressHost(const QByteArray& host) {
    QByteArray h = host.trimmed();
    if (h.startsWith('[')) {
        const qsizetype close = h.indexOf(']');
        if (close < 0)
            return false;
        h = h.mid(1, close - 1);
    } else if (h.count(':') == 1) {
        h = h.left(h.indexOf(':'));
    }
    QHostAddress address;
    return !h.isEmpty() && address.setAddress(QString::fromLatin1(h));
}

QrImage makeQr(const QString& text) {
    QrImage out;
    const QByteArray utf8 = text.toUtf8();
    try {
        const auto qr = qrcodegen::QrCode::encodeText(utf8.constData(), qrcodegen::QrCode::Ecc::MEDIUM);
        out.size = qr.getSize();
        for (int y = 0; y < out.size; ++y) {
            // Los módulos oscuros seguidos de una fila, en un solo rectángulo.
            for (int x = 0; x < out.size;) {
                if (!qr.getModule(x, y)) {
                    ++x;
                    continue;
                }
                int run = 1;
                while (x + run < out.size && qr.getModule(x + run, y))
                    ++run;
                out.path += QStringLiteral("M%1 %2h%3v1h-%3z").arg(x).arg(y).arg(run);
                x += run;
            }
        }
    } catch (const std::exception&) {
        out = {};
    }
    return out;
}

}
