#!/usr/bin/env bash
# Pruebas de fallos con un systemd falso en un bus D-Bus propio (no toca el sistema).
# Necesita dbus-daemon y el módulo de Python dbus-next (pip install dbus-next).
# Uso: tests/fallos.sh ./build/servipanel
set -uo pipefail
BIN="$(readlink -f "${1:?Uso: tests/fallos.sh RUTA/A/servipanel}")"
HERE="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
TMP="$(mktemp -d)"
FAILS=0
ok()   { printf 'OK    %s\n' "$*"; }
fail() { printf 'FALLA %s\n' "$*"; FAILS=$((FAILS + 1)); }
expect() {
  local name=$1 want=$2 pat=$3; shift 4
  local out code
  out=$("$@" 2>&1); code=$?
  if [[ $code -eq $want && "$out" =~ $pat ]]; then ok "$name"; else fail "$name (código $code, esperado $want)"; echo "$out" | sed 's/^/      /'; fi
}
cleanup() { kill "${MOCK:-}" "${BUS:-}" "${GUI:-}" 2>/dev/null; rm -rf "$TMP"; }
trap cleanup EXIT

start_bus() {
  dbus-daemon --session --nofork --address="unix:path=$TMP/bus" >/dev/null 2>&1 & BUS=$!
  sleep 0.5
  python3 "$HERE/mock_systemd.py" "unix:path=$TMP/bus" > "$TMP/mock.log" 2>&1 & MOCK=$!
  for _ in $(seq 20); do grep -q listo "$TMP/mock.log" && return 0; sleep 0.25; done
  echo "No arrancó el systemd falso:"; cat "$TMP/mock.log"; exit 2
}
export DBUS_SYSTEM_BUS_ADDRESS="unix:path=$TMP/bus" XDG_CONFIG_HOME="$TMP/cfg" QT_QPA_PLATFORM=offscreen SERVIPANEL_LANG=es
mkdir -p "$TMP/cfg/servipanel"
printf '[General]\nextra=falla.service|, denied.service|, lento.service|, lento2.service|, lento3.service|\n' \
  > "$TMP/cfg/servipanel/servipanel.conf"
start_bus

expect "lista con el systemd falso"                  0 'mariadb +ACTIVO.*postgresql +DETENIDO' -- "$BIN" list
expect "start + enable + disable + stop"              0 'detenido' -- bash -c "'$BIN' start postgresql && '$BIN' enable postgresql && '$BIN' disable postgresql && '$BIN' stop postgresql"
expect "un servicio que falla al iniciar"             1 'no pudo iniciar'  -- "$BIN" start falla
expect "permiso denegado: mensaje claro"              1 'No se autorizó'   -- "$BIN" start denied
start=$(date +%s%N); "$BIN" list >/dev/null 2>&1; ms=$(( ($(date +%s%N) - start) / 1000000 ))
(( ms < 7000 )) && ok "terminal con systemd colgado en 3 servicios: no se queda esperando (${ms} ms)" || fail "systemd colgado: tardó ${ms} ms"

# La ventana no debe congelarse mientras systemd no responde sobre algunos servicios:
# la captura sale a los 1,5 s de abrir; si cada revisión esperara a systemd, tardaría mucho más
start=$(date +%s%N); SERVIPANEL_SNAPSHOT="$TMP/v.png" "$BIN" >/dev/null 2>&1; code=$?
ms=$(( ($(date +%s%N) - start) / 1000000 ))
[[ $code -eq 0 && -s "$TMP/v.png" ]] && (( ms < 9000 )) && ok "ventana con systemd colgado: sigue respondiendo (${ms} ms)" \
  || fail "ventana con systemd colgado: código $code, ${ms} ms"

"$BIN" >/dev/null 2>&1 & GUI=$!
sleep 3
kill -0 "$GUI" 2>/dev/null && ok "la ventana abre con el systemd falso" || fail "la ventana se cerró"
kill "$MOCK"; sleep 3
kill -0 "$GUI" 2>/dev/null && ok "systemd desaparece: la ventana sigue abierta" || fail "se cerró al desaparecer systemd"
kill "$BUS"; sleep 3
kill -0 "$GUI" 2>/dev/null && ok "el bus D-Bus se cae: la ventana sigue abierta" || fail "se cerró al caerse el bus"
expect "sin bus: la terminal lo explica"              2 'bus del sistema'  -- "$BIN" list

echo
[[ $FAILS -eq 0 ]] && echo "RESULTADO: todo bien" || echo "RESULTADO: $FAILS fallas"
exit $(( FAILS > 0 ))
