#pragma once

#include <QHostAddress>

#include "hexcore/remote/remote_network.hpp"

namespace hexcore {

// A quién se le coge la conexión, igual en todo lo que este Hex sirve: solo
// quien llega por una forma encendida (la red de casa, Tailscale) y mientras
// haya sitio, para que abrir conexiones sin pedir nada no agote la memoria.
struct PeerPolicy {
    bool lan = true;
    bool tailscale = true;
    bool any = false;      // solo pruebas: también quien no es de casa
    int maxPerPeer = 16;   // conexiones a la vez desde una dirección
    int maxTotal = 128;    // y entre todas

    // Llega por Tailscale (y no por la red de casa).
    static bool viaTailscale(const QHostAddress& peer) { return isTailscalePeer(peer); }

    // Su forma de llegar está encendida.
    bool admits(const QHostAddress& peer) const {
        if (any)
            return true;
        return viaTailscale(peer) ? tailscale : lan && isLanPeer(peer);
    }
    // Lo mismo para una conexión ya abierta, de la que se sabe por dónde llegó.
    bool keeps(bool cameByTailscale) const { return any || (cameByTailscale ? tailscale : lan); }

    // Queda sitio para una conexión más de esa dirección. `links`: las
    // abiertas, un QHash con el QTcpSocket* de clave.
    template <typename Links>
    bool hasRoom(const QHostAddress& peer, const Links& links) const {
        int fromPeer = 0;
        for (auto it = links.cbegin(); it != links.cend(); ++it)
            fromPeer += it.key()->peerAddress() == peer;
        return fromPeer < maxPerPeer && links.size() < maxTotal;
    }
};

}
