# Código de terceros

Copiado tal cual en el repositorio, cada uno con su licencia al lado.

| Carpeta | Qué es | Versión | Licencia |
| --- | --- | --- | --- |
| `minja/` | Intérprete de plantillas Jinja para plantillas de chat, de Google. Una sola cabecera. | commit `021c2293c187789ef13d56c6cfd89c9b134fd80f` (2025-09-22) de `google/minja` | MIT |
| `nlohmann/` | JSON para C++, la cabecera única. Lo necesita minja. | v3.12.0 de `nlohmann/json` | MIT |

Solo los usa `core/src/chat_template.cpp`; ninguna cabecera pública del núcleo
los enseña.

## Cambios propios

`minja/minja.hpp` lleva un cambio, marcado con `Hex-core:` en `parseConstant`:
une las cadenas literales seguidas (`"a" "b"` es `"ab"`), como hace Jinja. La
plantilla del Gemma 4 lo usa y sin eso no se podía interpretar. Lo cubre
`uneLasCadenasLiteralesSeguidas` en `tests/test_chat_template.cpp`.

El repositorio de minja está archivado: no va a recibir arreglos. Lo que falle
con una plantilla nueva se arregla aquí, con su prueba.
