#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QString>
#include <QStringList>

namespace hexcore {

// Quién puede llegar por la red local: este equipo y las direcciones privadas
// de una casa (10/8, 172.16/12, 192.168/16, enlace local, IPv6 local). No las
// de Tailscale (100.64/10): esas son de su propio interruptor.
bool isLanPeer(const QHostAddress& address);

// Las direcciones IPv4 de este equipo en la red de casa, la más probable
// primero (192.168, luego 10, luego 172). Sin las de máquinas virtuales,
// WSL, Docker ni Tailscale.
QStringList lanAddresses();

// Una huella de este equipo que no cambia entre ejecuciones ni con la red
// (sacada del id de la máquina; sin él, del nombre del equipo). La búsqueda
// del motor la usa para no contar dos veces un equipo que contesta por varias
// tarjetas de red, ni ofrecerse a sí mismo.
QString machineId();

// Quién llega por Tailscale: las direcciones que reparte a sus aparatos
// (100.64/10 y, en IPv6, fd7a:115c:a1e0::/48).
bool isTailscalePeer(const QHostAddress& address);

// Las direcciones IPv4 de Tailscale de este equipo: vacío si no está instalado
// o no está conectado.
QStringList tailscaleAddresses();

// El `Host` de la petición es una dirección IP (con o sin puerto), no un
// nombre. Un nombre es señal de que la página que pregunta no es la nuestra
// (un DNS cambiado a mano para apuntar aquí).
bool isAddressHost(const QByteArray& host);

// Un QR: lado en módulos y sus módulos oscuros como ruta SVG (un cuadrado de
// 1×1 por módulo, sin margen), para pintarlo con un Shape.
struct QrImage {
    int size = 0;
    QString path;
};
QrImage makeQr(const QString& text);

}
