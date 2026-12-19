#!/usr/bin/env bash
# Desinstalador de ServiPanel. Nunca toca tus servicios ni sus datos: solo los archivos de ServiPanel.
set -uo pipefail

CONF_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/servipanel"
RULE=/etc/polkit-1/rules.d/50-servipanel.rules
info() { printf '\033[1;32m==>\033[0m %s\n' "$*"; }

as_root() {          # sudo en una terminal; si no hay terminal, la ventanita de contraseña
  if [[ -t 0 ]] && command -v sudo >/dev/null; then sudo "$@"
  elif [[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] && command -v pkexec >/dev/null; then pkexec "$@"
  else echo "Necesito permisos de administrador para: $*" >&2; return 1
  fi
}

pkill -x servipanel 2>/dev/null && sleep 1

# La regla de polkit (opción "sin contraseña"): la carpeta no siempre se puede leer como usuario,
# así que se consulta el ajuste guardado
if grep -qs '^nopass=true' "$CONF_DIR/servipanel.conf" || [[ -e "$RULE" ]]; then
  info "Quitando la regla de polkit (vuelve a pedir contraseña para iniciar y detener)..."
  as_root rm -f "$RULE" || echo "No pude quitar $RULE; bórralo a mano con: sudo rm -f $RULE"
fi

rm -f  "$HOME/.local/bin/servipanel"
rm -f  "$HOME/.local/share/applications/servipanel.desktop"
rm -f  "$HOME/.local/share/icons/hicolor/scalable/apps/servipanel.svg"
rm -f  "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/servipanel.desktop"
rm -rf "${XDG_CACHE_HOME:-$HOME/.cache}/servipanel-build"
rm -rf "$CONF_DIR"
update-desktop-database "$HOME/.local/share/applications" >/dev/null 2>&1 || true
command -v kbuildsycoca6 >/dev/null && kbuildsycoca6 >/dev/null 2>&1

info "ServiPanel desinstalado. Tus servicios y sus datos no se tocaron."
