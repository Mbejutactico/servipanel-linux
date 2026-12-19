#!/usr/bin/env bash
# Instalador de ServiPanel — https://github.com/Mbejutactico/servipanel-linux
# Compila la app (C++/Qt 6) y la instala para tu usuario. No necesita ejecutarse con sudo:
# solo pide la contraseña si faltan paquetes para compilar.
#
# Uso: bash install.sh [--tests]     (--tests compila y ejecuta también las pruebas)
set -euo pipefail

REPO_DIR="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
BIN_DIR="$HOME/.local/bin"
APP_DIR="$HOME/.local/share/applications"
ICON_DIR="$HOME/.local/share/icons/hicolor/scalable/apps"
BUILD_DIR="${XDG_CACHE_HOME:-$HOME/.cache}/servipanel-build"
RUN_TESTS=0
[[ "${1:-}" == "--tests" ]] && RUN_TESTS=1

info()  { printf '\033[1;32m==>\033[0m %s\n' "$*"; }
aviso() { printf '\033[1;33mAVISO:\033[0m %s\n' "$*"; }
error() { printf '\033[1;31mERROR:\033[0m %s\n' "$*" >&2; exit 1; }

[[ $EUID -eq 0 ]] && error "No ejecutes el instalador con sudo; se instala para tu usuario."
[[ -f "$REPO_DIR/CMakeLists.txt" ]] || error "No encuentro CMakeLists.txt junto a install.sh."
[[ -d /run/systemd/system ]] || error "Este sistema no usa systemd; ServiPanel lo necesita."

# ------------------------------------------------------------ dependencias para compilar
qt_ok() {
  command -v cmake >/dev/null && command -v c++ >/dev/null || return 1
  local d
  for d in /usr/lib/cmake/Qt6 /usr/lib64/cmake/Qt6 /usr/lib/x86_64-linux-gnu/cmake/Qt6 /usr/lib/aarch64-linux-gnu/cmake/Qt6; do
    [[ -f "$d/Qt6Config.cmake" && -d "${d}DBus" ]] && return 0
  done
  return 1
}
if ! qt_ok; then
  info "Instalando lo necesario para compilar (C++, CMake y Qt 6)..."
  if   command -v pacman  >/dev/null; then sudo pacman -S --needed --noconfirm base-devel cmake qt6-base
  elif command -v apt-get >/dev/null; then sudo apt-get install -y build-essential cmake qt6-base-dev
  elif command -v dnf     >/dev/null; then sudo dnf install -y gcc-c++ cmake qt6-qtbase-devel
  elif command -v zypper  >/dev/null; then sudo zypper --non-interactive install gcc-c++ cmake qt6-base-devel
  else error "No reconozco tu gestor de paquetes. Instala: compilador C++, CMake y Qt 6 (base, con D-Bus)."
  fi
  qt_ok || error "Sigo sin encontrar CMake y Qt 6. Revisa los mensajes de arriba."
fi

# ------------------------------------------------------------ compilar
info "Compilando ServiPanel..."
tests=OFF
[[ $RUN_TESTS -eq 1 ]] && tests=ON
cmake -S "$REPO_DIR" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release -DSERVIPANEL_TESTS=$tests >/dev/null \
  || error "CMake no pudo preparar la compilación (¿Qt 6.4 o más nuevo?)."
cmake --build "$BUILD_DIR" -j "$(nproc)" >/dev/null || cmake --build "$BUILD_DIR" -j1 \
  || error "Falló la compilación. Copia el error de arriba en un issue."
if [[ $RUN_TESTS -eq 1 ]]; then
  info "Ejecutando las pruebas..."
  (cd "$BUILD_DIR" && QT_QPA_PLATFORM=offscreen ctest --output-on-failure) || error "Fallaron las pruebas."
fi

# ------------------------------------------------------------ instalar
pkill -x servipanel 2>/dev/null && { info "Cerré ServiPanel para actualizarlo."; sleep 1; } || true
mkdir -p "$BIN_DIR" "$APP_DIR" "$ICON_DIR"
install -m 755 "$BUILD_DIR/servipanel" "$BIN_DIR/servipanel"
install -m 644 "$REPO_DIR/data/servipanel.svg" "$ICON_DIR/servipanel.svg"
cat > "$APP_DIR/servipanel.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=ServiPanel
GenericName=Panel de servidores
Comment=Iniciar, detener y vigilar los servicios de desarrollo (bases de datos, servidores web...)
Exec=$BIN_DIR/servipanel
Icon=servipanel
Terminal=false
Categories=Development;System;
Keywords=mariadb;mysql;postgresql;apache;nginx;php;tomcat;redis;docker;servidor;server;xampp;
StartupWMClass=servipanel
DESKTOP
update-desktop-database "$APP_DIR" >/dev/null 2>&1 || true
command -v kbuildsycoca6 >/dev/null && kbuildsycoca6 >/dev/null 2>&1 || true

echo
info "Listo: ServiPanel $("$BIN_DIR/servipanel" --version | cut -d' ' -f2)"
echo "    App:      busca \"ServiPanel\" en el menú de aplicaciones"
echo "    Terminal: servipanel list | start | stop | restart | status | logs SERVICIO"
case ":$PATH:" in
  *":$BIN_DIR:"*) ;;
  *) echo
     aviso "$BIN_DIR no está en tu PATH; el comando servipanel no funcionará en la terminal."
     echo "    bash/zsh: agrega  export PATH=\"\$HOME/.local/bin:\$PATH\"  a ~/.bashrc o ~/.zshrc"
     echo "    fish:     fish_add_path ~/.local/bin" ;;
esac
