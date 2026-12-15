# Hex-core: libsodium compilada con el programa, como biblioteca estática. Este
# fichero es nuestro; `src/libsodium` es el de la versión 1.0.20, sin cambios
# (sin los Makefile de autotools ni el ensamblador, que aquí no se usan), más
# `include/sodium/version.h`, que es el que la propia libsodium trae ya hecho
# para quien no pasa por `configure` (`builds/msvc/version.h`).
#
# Sin `configure`: con MSVC las cabeceras de libsodium ya saben qué hay; con
# los demás se dice aquí lo justo y el resto va por el código C portable.

file(GLOB_RECURSE HEXSODIUM_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/libsodium/*.c)

add_library(hexsodium STATIC ${HEXSODIUM_SOURCES})
set_target_properties(hexsodium PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF
    C_STANDARD 99
    POSITION_INDEPENDENT_CODE ON)
target_include_directories(hexsodium SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/libsodium/include)
target_include_directories(hexsodium PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/libsodium/include/sodium)
target_compile_definitions(hexsodium PUBLIC SODIUM_STATIC PRIVATE CONFIGURED=1)

if(MSVC)
    target_compile_definitions(hexsodium PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(hexsodium PRIVATE /W0)
    target_link_libraries(hexsodium PRIVATE advapi32)
else()
    target_compile_options(hexsodium PRIVATE -w)
    if(CMAKE_C_BYTE_ORDER STREQUAL "BIG_ENDIAN")
        target_compile_definitions(hexsodium PRIVATE NATIVE_BIG_ENDIAN=1)
    else()
        target_compile_definitions(hexsodium PRIVATE NATIVE_LITTLE_ENDIAN=1)
    endif()
    # Enteros de 128 bits: la curva y Poly1305 van bastante más rápido.
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        target_compile_definitions(hexsodium PRIVATE HAVE_TI_MODE=1)
    endif()
    if(UNIX)
        # `sodium_init` desde varios hilos, y el borrado de claves que el
        # optimizador no puede quitar.
        find_package(Threads REQUIRED)
        target_compile_definitions(hexsodium PRIVATE HAVE_PTHREAD=1 HAVE_WEAK_SYMBOLS=1 _GNU_SOURCE=1)
        target_link_libraries(hexsodium PRIVATE Threads::Threads)
    endif()
endif()
