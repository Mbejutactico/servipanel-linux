cmake_minimum_required(VERSION 3.16)
project(servipanel VERSION 0.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets DBus Network)

add_compile_options(-Wall -Wextra -Wpedantic)
add_compile_definitions(SERVIPANEL_VERSION="${PROJECT_VERSION}" QT_NO_KEYWORDS)

# Núcleo sin interfaz: lo usan la app y las pruebas
add_library(servicore STATIC
  src/catalog.cpp src/catalog.h
  src/sysinfo.cpp src/sysinfo.h
  src/polkitrule.cpp src/polkitrule.h
  src/backend.cpp src/backend.h
  src/services.cpp src/services.h
  src/portconfig.cpp src/portconfig.h
  src/i18n.cpp src/i18n.h
  src/logs.cpp src/logs.h
  src/docker.cpp src/docker.h
  src/sites.cpp src/sites.h
  src/roothelper.cpp src/roothelper.h
)
target_include_directories(servicore PUBLIC src)
target_link_libraries(servicore PUBLIC Qt6::Core Qt6::DBus Qt6::Network)
# Tareas de administrador de los sitios (se ejecutan con pkexec desde una copia temporal)
qt_add_resources(servicore "ayudante" PREFIX "/" BASE data FILES data/servipanel-root.sh)

# Interfaz (también la usan las pruebas de la ventana)
add_library(serviui STATIC
  src/cli.cpp src/cli.h
  src/switch.cpp src/switch.h
  src/mainwindow.cpp src/mainwindow.h
  src/logdialog.cpp src/logdialog.h
  src/icons.cpp src/icons.h
  src/dbtools.cpp src/dbtools.h
  src/sitesdialog.cpp src/sitesdialog.h
)
target_link_libraries(serviui PUBLIC servicore Qt6::Widgets Qt6::Network)

add_executable(servipanel src/main.cpp)
target_link_libraries(servipanel PRIVATE serviui)
install(TARGETS servipanel RUNTIME DESTINATION bin)

option(SERVIPANEL_TESTS "Compilar las pruebas" ON)
if(SERVIPANEL_TESTS)
  enable_testing()
  find_package(Qt6 REQUIRED COMPONENTS Test)
  add_executable(test_core tests/test_core.cpp)
  target_link_libraries(test_core PRIVATE servicore Qt6::Test)
  target_compile_definitions(test_core PRIVATE SERVIPANEL_SOURCE_DIR="${CMAKE_SOURCE_DIR}/src")
  add_test(NAME core COMMAND test_core)
  set_tests_properties(core PROPERTIES TIMEOUT 120)
  add_executable(test_ui tests/test_ui.cpp)
  target_link_libraries(test_ui PRIVATE serviui Qt6::Test)
  add_test(NAME ui COMMAND test_ui)
  # TIMEOUT: si alguna ventana de diálogo quedara esperando, la prueba falla en vez de colgarse
  set_tests_properties(ui PROPERTIES TIMEOUT 180 ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;SERVIPANEL_DEMO=1;SERVIPANEL_LANG=es;SERVIPANEL_JOURNALCTL=${CMAKE_SOURCE_DIR}/tests/fake-journalctl")
  # El ayudante de administrador, entero, dentro de una carpeta temporal que hace de /
  add_test(NAME ayudante COMMAND bash ${CMAKE_SOURCE_DIR}/tests/root-helper.sh)
  set_tests_properties(ayudante PROPERTIES TIMEOUT 120)
endif()
