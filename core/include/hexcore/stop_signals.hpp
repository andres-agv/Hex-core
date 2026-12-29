#pragma once

// En Linux, que al pedirle a Hex que acabe (SIGTERM: `kill`, apagar el equipo;
// SIGINT: Ctrl+C; SIGHUP: se cerró su terminal) salga como al cerrarlo, y no de
// golpe: así para los observadores y guarda lo que haya. En Windows no hace nada.

namespace hexcore {

// Con la aplicación ya creada, una vez.
void quitOnStopSignals();

}
