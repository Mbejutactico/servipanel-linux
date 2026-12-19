#!/usr/bin/env bash
# Prueba con systemd de verdad: crea dos servicios de prueba y los maneja con ServiPanel.
# Necesita root y un sistema con systemd (los runners de GitHub Actions lo tienen).
# Uso: sudo tests/integration.sh ./build/servipanel
set -uo pipefail
BIN="$(readlink -f "${1:?Uso: sudo tests/integration.sh RUTA/A/servipanel}")"
[[ $EUID -eq 0 ]] || { echo "Necesita root: sudo $0 $BIN"; exit 2; }
[[ -d /run/systemd/system ]] || { echo "Este sistema no usa systemd"; exit 2; }

FAILS=0
ok()   { printf 'OK    %s\n' "$*"; }
fail() { printf 'FALLA %s\n' "$*"; FAILS=$((FAILS + 1)); }
expect() {   # expect "nombre" código_esperado patrón -- comando...
  local name=$1 want=$2 pat=$3; shift 4
  local out code
  out=$("$@" 2>&1); code=$?
  if [[ $code -eq $want && "$out" =~ $pat ]]; then ok "$name"; else fail "$name (código $code, esperado $want)"; echo "$out" | sed 's/^/      /'; fi
}

CFG="$(mktemp -d)"
export SERVIPANEL_LANG=es          # las comprobaciones buscan los textos en español
export XDG_CONFIG_HOME="$CFG"
mkdir -p "$CFG/servipanel"
printf '[General]\nextra=servipanel-demo.service|18080, servipanel-falla.service|\ngroups=Prueba|servipanel-demo.service\n' \
  > "$CFG/servipanel/servipanel.conf"
chmod -R a+rX "$CFG"

cleanup() {
  systemctl disable --now servipanel-demo.service servipanel-falla.service >/dev/null 2>&1
  rm -f /etc/systemd/system/servipanel-demo.service /etc/systemd/system/servipanel-falla.service
  systemctl daemon-reload; systemctl reset-failed >/dev/null 2>&1
  rm -rf "$CFG"
}
trap cleanup EXIT

cat > /etc/systemd/system/servipanel-demo.service <<UNIT
[Unit]
Description=ServiPanel: servicio de prueba (servidor web en 127.0.0.1:18080)
[Service]
ExecStart=/usr/bin/python3 -m http.server 18080 --bind 127.0.0.1 --directory /tmp
[Install]
WantedBy=multi-user.target
UNIT
cat > /etc/systemd/system/servipanel-falla.service <<UNIT
[Unit]
Description=ServiPanel: servicio de prueba que siempre falla
[Service]
ExecStart=/bin/false
UNIT
systemctl daemon-reload

expect "list muestra el servicio agregado, detenido"   0 'servipanel-demo +DETENIDO +no +18080✗' -- "$BIN" list
expect "start inicia el servicio"                      0 'iniciado'                       -- "$BIN" start servipanel-demo
expect "status: activo, con PID y memoria"             0 'ACTIVO.*PID:.*Memoria'          -- "$BIN" status servipanel-demo
for _ in 1 2 3 4 5 6 7 8 9 10; do "$BIN" list | grep -q '18080✓' && break; sleep 0.5; done
expect "list: el puerto 18080 responde"                0 'servipanel-demo +ACTIVO .*18080✓' -- "$BIN" list
systemctl is-active --quiet servipanel-demo.service && ok "systemctl confirma que está activo" || fail "systemctl dice que no está activo"
expect "enable: se inicia al encender la PC"           0 'se iniciará'                    -- "$BIN" enable servipanel-demo
expect "status refleja el inicio automático"           0 'se inicia solo \(enabled'       -- "$BIN" status servipanel-demo
systemctl is-enabled --quiet servipanel-demo.service && ok "systemctl confirma enable" || fail "systemctl no lo ve habilitado"
expect "disable"                                       0 'ya no se iniciará'              -- "$BIN" disable servipanel-demo
expect "status refleja el disable"                     0 'no se inicia solo'              -- "$BIN" status servipanel-demo
expect "restart"                                       0 'reiniciado'                     -- "$BIN" restart servipanel-demo
expect "logs muestra el registro del servicio"         0 'servipanel-demo|http.server|Started|Iniciado' -- "$BIN" logs servipanel-demo
expect "stop detiene el servicio"                      0 'detenido'                       -- "$BIN" stop servipanel-demo
systemctl is-active --quiet servipanel-demo.service && fail "systemctl dice que sigue activo" || ok "systemctl confirma que se detuvo"
expect "grupo: start inicia sus servicios"               0 'iniciado'                     -- "$BIN" group start prueba
expect "grupo: stop los detiene"                         0 'detenido'                     -- "$BIN" group stop Prueba
python3 -m http.server 18080 --bind 127.0.0.1 >/dev/null 2>&1 & OCUPA=$!
for _ in 1 2 3 4 5 6 7 8 9 10; do grep -qi ':46A0 .* 0A' /proc/net/tcp && break; sleep 0.3; done
expect "puerto ocupado: avisa quién lo usa y no inicia"  1 'ya lo usa «python3»'          -- "$BIN" start servipanel-demo
expect "--forzar lo intenta igual (y falla por el puerto)" 1 'no pudo iniciar'            -- "$BIN" start servipanel-demo --forzar
kill "$OCUPA"; wait "$OCUPA" 2>/dev/null
systemctl reset-failed servipanel-demo.service >/dev/null 2>&1
expect "un servicio que falla: start avisa y sale con 1" 1 'no pudo iniciar'              -- "$BIN" start servipanel-falla
expect "status del que falló: FALLÓ, código 3"          3 'FALLÓ.*Motivo'                 -- "$BIN" status servipanel-falla
expect "servicio inexistente"                           1 'No encontré'                   -- "$BIN" start no-existe
expect "acción desconocida → ayuda"                     2 'Opción desconocida'            -- "$BIN" --borrar

# Sin root y sin regla de polkit, systemd no debe dejar iniciar el servicio (y el mensaje debe entenderse)
if [[ -n "${SUDO_USER:-}" && "$SUDO_USER" != root ]]; then
  expect "usuario sin permiso: se niega con un mensaje claro" 1 'autoriz' -- \
    sudo -u "$SUDO_USER" env XDG_CONFIG_HOME="$CFG" SERVIPANEL_LANG=es "$BIN" start servipanel-demo
  systemctl is-active --quiet servipanel-demo.service && fail "¡se inició sin permiso!" || ok "sigue detenido"
fi

echo
[[ $FAILS -eq 0 ]] && echo "RESULTADO: todo bien" || echo "RESULTADO: $FAILS fallas"
exit $(( FAILS > 0 ))
