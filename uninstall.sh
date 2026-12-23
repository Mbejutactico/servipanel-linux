#!/usr/bin/env bash
# Desinstalador de ServiPanel. Nunca toca tus servicios ni sus datos: solo los archivos de ServiPanel.
# Si usaste sitios locales (.test), quita su servicio, sus nombres de /etc/hosts y la autoridad de los
# certificados del sistema. Tus proyectos no se tocan.
set -uo pipefail
REPO_DIR="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"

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

# Sitios locales: el mismo ayudante que usa la app (sin sitios = quitar todo) y la autoridad del sistema
HELPER="$REPO_DIR/data/servipanel-root.sh"
TIENE_SITIOS=0
[[ -e /etc/servipanel/sitios/usuario ]] && [[ "$(cat /etc/servipanel/sitios/usuario 2>/dev/null)" == "$(id -un)" ]] && TIENE_SITIOS=1
for d in /etc/ca-certificates/trust-source/anchors /etc/pki/ca-trust/source/anchors /usr/local/share/ca-certificates /usr/share/pki/trust/anchors; do
  [[ -e "$d/servipanel-$(id -un).crt" ]] && TIENE_SITIOS=1
done
if [[ $TIENE_SITIOS -eq 1 ]]; then
  if [[ -f "$HELPER" ]]; then
    info "Quitando los sitios locales (.test) y su certificado del sistema..."
    as_root bash "$HELPER" sitios - && as_root bash "$HELPER" desconfiar \
      || echo "No pude quitar los sitios locales; quítalos desde ServiPanel (Sitios .test) antes de desinstalar."
  else
    echo "Quedan sitios locales: quítalos desde ServiPanel (Sitios .test) antes de desinstalar."
  fi
fi

# …y la autoridad de los navegadores (Chrome, Chromium y cada perfil de Firefox), donde la agregó la app
if command -v certutil >/dev/null; then
  for db in "$HOME/.pki/nssdb" "${XDG_DATA_HOME:-$HOME/.local/share}/pki/nssdb" "$HOME/snap/chromium/current/.pki/nssdb" \
            "$HOME"/.mozilla/firefox/* "${XDG_CONFIG_HOME:-$HOME/.config}"/mozilla/firefox/* "$HOME"/snap/firefox/common/.mozilla/firefox/* \
            "$HOME"/.var/app/org.mozilla.firefox/.mozilla/firefox/* "$HOME"/.var/app/org.mozilla.firefox/config/mozilla/firefox/*; do
    [[ -f "$db/cert9.db" ]] || continue
    certutil -d "sql:$db" -D -n "ServiPanel CA ($(id -un))" >/dev/null 2>&1 && info "Quité el certificado de desarrollo de $db"
  done
fi

rm -f  "$HOME/.local/bin/servipanel"
rm -f  "$HOME/.local/share/applications/servipanel.desktop"
rm -f  "$HOME/.local/share/icons/hicolor/scalable/apps/servipanel.svg"
rm -f  "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/servipanel.desktop"
rm -rf "${XDG_CACHE_HOME:-$HOME/.cache}/servipanel-build"
rm -rf "$CONF_DIR"
update-desktop-database "$HOME/.local/share/applications" >/dev/null 2>&1 || true
command -v kbuildsycoca6 >/dev/null && kbuildsycoca6 >/dev/null 2>&1

info "ServiPanel desinstalado. Tus servicios, tus proyectos y sus datos no se tocaron."
if [[ -d "${XDG_DATA_HOME:-$HOME/.local/share}/servipanel" ]]; then
  echo "    Los certificados de desarrollo quedaron en ${XDG_DATA_HOME:-$HOME/.local/share}/servipanel (bórralos si no los usas)."
fi
exit 0
