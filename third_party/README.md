# Código de terceros

Copiado tal cual en el repositorio, cada uno con su licencia al lado.

| Carpeta | Qué es | Versión | Licencia |
| --- | --- | --- | --- |
| `minja/` | Intérprete de plantillas Jinja para plantillas de chat, de Google. Una sola cabecera. | commit `021c2293c187789ef13d56c6cfd89c9b134fd80f` (2025-09-22) de `google/minja` | MIT |
| `qrcodegen/` | Codificador de códigos QR de Nayuki (`cpp/qrcodegen.cpp` y `.hpp`), sin cambios. | v1.8.0 de `nayuki/QR-Code-generator` | MIT |
| `nlohmann/` | JSON para C++, la cabecera única. Lo necesita minja. | v3.12.0 de `nlohmann/json` | MIT |
| `lato/` | La letra de la interfaz: Lato en redonda, cursiva, negrita y negrita cursiva (`.ttf`), sin cambios. Va dentro del programa como recurso. | 2.015 (2015-08-06), de `latofonts.com` | SIL OFL 1.1 |
| `libsodium/` | Criptografía (`src/libsodium` de la versión publicada, sin cambios). | 1.0.20, `libsodium-1.0.20.tar.gz` de `download.libsodium.org`, SHA-256 `ebb65ef6ca439333c2bb41a0c1990587288da07f6c7fd07cb3a18cc18d30ce19` | ISC |

minja y nlohmann solo los usa `core/src/chat_template.cpp`, y qrcodegen solo
`core/src/remote/remote_network.cpp`; ninguna cabecera pública del núcleo los
enseña. libsodium solo la usa `core/src/remote/engine_cipher.cpp` (el cifrado
del motor prestado).

De libsodium no están los `Makefile` de autotools ni el ensamblador (`.S`),
que aquí no se usan: se compila con `libsodium/CMakeLists.txt`, que es
nuestro, como biblioteca estática dentro del programa. `include/sodium/version.h`
es el que ella misma trae hecho en `builds/msvc/version.h`. Para cambiar de
versión: sustituir `src/libsodium` por el de la nueva, y ese `version.h`.

## Cambios propios

`minja/minja.hpp` lleva dos cambios, marcados con `Hex-core:`. El segundo: `tojson`
admite `ensure_ascii` (y lo ignora, porque nunca escapa lo que no es ASCII); la
plantilla de MiniCPM5 declara así las herramientas y sin eso no se podía
interpretar con ellas (`tojsonAdmiteEnsureAscii`). El primero, en `parseConstant`:
une las cadenas literales seguidas (`"a" "b"` es `"ab"`), como hace Jinja. La
plantilla del Gemma 4 lo usa y sin eso no se podía interpretar. Lo cubre
`uneLasCadenasLiteralesSeguidas` en `tests/test_chat_template.cpp`.

El repositorio de minja está archivado: no va a recibir arreglos. Lo que falle
con una plantilla nueva se arregla aquí, con su prueba.
