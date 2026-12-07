cmake_minimum_required(VERSION 3.21)
project(HexCore VERSION 0.5.8 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Network Pdf Sql Quick QuickControls2 LinguistTools Test)
qt_standard_project_setup(REQUIRES 6.8)

enable_testing()
add_subdirectory(core)
add_subdirectory(app)
add_subdirectory(tests)

# Los textos del código van en inglés y el español en app/i18n/hexcore_es.ts.
# `cmake --build build --target update_translations` recoge los textos nuevos.
qt_add_translations(TARGETS hex-core ${HEXCORE_WINDOW_TEST_TARGETS}
    SOURCE_TARGETS hexui hexcore
    TS_FILES app/i18n/hexcore_es.ts
    RESOURCE_PREFIX /i18n
)
