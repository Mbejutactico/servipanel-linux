#!/usr/bin/env bash
# De punta a punta, todo de verdad: Docker, systemd, Caddy, php-fpm, /etc/hosts y los certificados del
# sistema. Se ejecuta como usuario normal con sudo sin contraseña (como en GitHub Actions) y al final deja
# todo como estaba. No es para tu PC: mientras corre cambia /etc/hosts y los certificados del sistema.
# Uso: tests/e2e.sh build/servipanel
set -uo pipefail
BIN="$(readlink -f "${1:?Uso: tests/e2e.sh RUTA/A/servipanel}")"
HERE="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
[[ $EUID -ne 0 ]] || { echo "Ejecútalo como usuario normal (usa sudo -n por dentro)."; exit 2; }
sudo -n true 2>/dev/null || { echo "Necesita sudo sin contraseña."; exit 2; }

FAILS=0
ok()   { printf 'OK    %s\n' "$*"; }
fail() { printf 'FALLA %s\n' "$*"; FAILS=$((FAILS + 1)); }
expect() {   # expect "nombre" código_esperado patrón -- comando...
  local name=$1 want=$2 pat=$3; shift 4
  local out code
  out=$("$@" 2>&1); code=$?
  if [[ $code -eq $want && "$out" =~ $pat ]]; then ok "$name"; else fail "$name (código $code, esperado $want)"; echo "$out" | sed 's/^/      /'; fi
}

TMP="$(mktemp -d -p "$HOME" servipanel-e2e-XXXXXX)"
export SERVIPANEL_LANG=es SERVIPANEL_ELEVATE=sudo XDG_CONFIG_HOME="$TMP/config" XDG_DATA_HOME="$TMP/data"
WEB="$TMP/web"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$WEB"
cleanup() {
  kill "${APP:-}" 2>/dev/null
  docker rm -f servipanel-prueba >/dev/null 2>&1
  # Aunque algo haya fallado: sin sitios ni autoridad en el sistema
  sudo -n bash "$HERE/../data/servipanel-root.sh" sitios - >/dev/null 2>&1
  sudo -n bash "$HERE/../data/servipanel-root.sh" desconfiar >/dev/null 2>&1
  rm -rf "$TMP"
}
trap cleanup EXIT

echo "== Contenedores (Docker de verdad)"
if docker info >/dev/null 2>&1; then
  docker rm -f servipanel-prueba >/dev/null 2>&1
  docker run -d --name servipanel-prueba -p 18090:8080 busybox:1.36 \
    sh -c 'echo "hola ñandú"; echo "error de prueba" >&2; exec httpd -f -p 8080 -h /etc' >/dev/null
  sleep 2
  expect "containers: activo, con su puerto"          0 'servipanel-prueba +ACTIVO +18090→8080 +busybox' -- "$BIN" containers
  expect "container logs: buscar sin acento"          0 'hola ñandú'                       -- "$BIN" container logs servipanel-prueba --buscar nandu
  expect "container logs: lo de stderr va marcado"    0 'stderr: error de prueba'          -- "$BIN" container logs servipanel-prueba
  expect "container stop"                             0 'detenido'                         -- "$BIN" container stop servipanel-prueba
  expect "containers: detenido (no «falló»)"          0 'servipanel-prueba +DETENIDO'      -- "$BIN" containers
  expect "container start"                            0 'iniciado'                         -- "$BIN" container start servipanel-prueba
  expect "container restart"                          0 'reiniciado'                       -- "$BIN" container restart servipanel-prueba
  expect "un contenedor que no existe"                1 'No encontré el contenedor'        -- "$BIN" container start no-existe-xyz
  docker rm -f servipanel-prueba >/dev/null
else
  echo "  (sin Docker: se salta)"
fi

echo "== Sitios .test (systemd, Caddy, php-fpm, /etc/hosts y certificados de verdad)"
python3 -m http.server 18085 --bind 127.0.0.1 --directory "$TMP" >/dev/null 2>&1 & APP=$!
printf '<?php echo "php-ok ", get_current_user(), " ", posix_getpwuid(posix_geteuid())["name"];\n' > "$WEB/index.php"
echo "hola estático" > "$WEB/hola.txt"
expect "sites add con un puerto"                      0 'https://prueba.test +→ puerto 18085'  -- "$BIN" sites add prueba 18085
expect "sites: con el servidor encendido no avisa nada" 0 'puerto 18085($|[^ ])'               -- "$BIN" sites
systemctl is-active --quiet servipanel-sitios.service && ok "el servicio de los sitios está activo" || fail "el servicio de los sitios no está activo"
PID="$(systemctl show -p MainPID --value servipanel-sitios.service)"
[[ "$(ps -o user= -p "$PID")" == "$(id -un)" ]] && ok "Caddy corre con el usuario, no con root" || fail "Caddy no corre con el usuario: $(ps -o user= -p "$PID")"
getent ahostsv4 prueba.test | grep -q 127.0.0.1 && ok "prueba.test apunta a esta PC (/etc/hosts)" || fail "prueba.test no se resuelve"
[[ -f "/usr/local/share/ca-certificates/servipanel-$(id -un).crt" ]] && ok "la autoridad está en los certificados del sistema" || fail "la autoridad no está en el sistema"
# Sin --cacert: el sistema ya confía en la autoridad de ServiPanel
expect "https://prueba.test responde, con certificado de confianza" 0 'web|data|config' -- curl -fsS --noproxy '*' https://prueba.test/
kill "$APP"; wait "$APP" 2>/dev/null
expect "servidor apagado: el navegador recibe una explicación" 0 'no responde en el puerto 18085.*502$' -- curl -sS --noproxy '*' -w '%{http_code}' https://prueba.test/
expect "servidor apagado: sites lo dice"              0 'puerto 18085 · nada responde ahí'     -- "$BIN" sites
expect "sites add con el servidor apagado: queda listo y avisa" 0 'Nada responde en el puerto 18086: enciende tu servidor para ver https://apagado.test' -- "$BIN" sites add apagado 18086
expect "sites remove (apagado)"                       0 'prueba.test'                          -- "$BIN" sites remove apagado
python3 -m http.server 18085 --bind 127.0.0.1 --directory "$TMP" >/dev/null 2>&1 & APP=$!
for _ in 1 2 3 4 5 6 7 8 9 10; do curl -fsS --noproxy '*' -o /dev/null https://prueba.test/ 2>/dev/null && break; sleep 0.5; done
expect "servidor encendido otra vez: el sitio vuelve solo" 0 'web|data|config'                 -- curl -fsS --noproxy '*' https://prueba.test/
expect "un error de tu app pasa sin cambios"          0 'File not found.*404$'                 -- curl -sS --noproxy '*' -w '%{http_code}' https://prueba.test/no-existe
expect "sites add con PHP"                            0 'https://php-prueba.test +→ carpeta .* \(con PHP\)' -- "$BIN" sites add php-prueba "$WEB" --php
expect "PHP funciona y corre con el usuario"          0 "php-ok $(id -un) $(id -un)"          -- curl -fsS --noproxy '*' https://php-prueba.test/
expect "archivos estáticos de la carpeta"             0 'hola estático'                        -- curl -fsS --noproxy '*' https://php-prueba.test/hola.txt
expect "list muestra los sitios, con el 443 respondiendo" 0 'sitios +ACTIVO +.*443✓'           -- "$BIN" list
expect "sites: lista con el servicio activo"          0 'Servicio de los sitios: ACTIVO'       -- "$BIN" sites
expect "un nombre repetido no se agrega"              1 'Ya hay un sitio'                      -- "$BIN" sites add prueba 3000
expect "la autoridad no sirve para nombres que no son .test" 0 'permitted subtree|verification failed|error' -- \
  bash -c "openssl req -new -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -subj /CN=github.com -keyout '$TMP/x.key' -out '$TMP/x.csr' 2>/dev/null; \
           printf 'subjectAltName=DNS:github.com\n' > '$TMP/x.ext'; \
           openssl x509 -req -in '$TMP/x.csr' -CA '$XDG_DATA_HOME/servipanel/sitios/ca.crt' -CAkey '$XDG_DATA_HOME/servipanel/sitios/ca.key' -set_serial 7 -days 1 -extfile '$TMP/x.ext' -out '$TMP/x.crt' 2>/dev/null; \
           openssl verify -CAfile '$XDG_DATA_HOME/servipanel/sitios/ca.crt' '$TMP/x.crt' 2>&1 || true"
expect "sites remove (PHP)"                           0 'prueba.test'                          -- "$BIN" sites remove php-prueba
systemctl is-active --quiet servipanel-php.service && fail "PHP sigue activo sin sitios con PHP" || ok "sin sitios con PHP, PHP se apaga"
expect "sites remove (el último)"                     0 ''                                     -- "$BIN" sites remove prueba
systemctl is-active --quiet servipanel-sitios.service && fail "el servicio sigue activo" || ok "sin sitios, el servicio se quita"
[[ ! -e /etc/systemd/system/servipanel-sitios.service ]] && ok "no queda la unidad" || fail "quedó la unidad"
grep -q 'ServiPanel' /etc/hosts && fail "quedó el bloque en /etc/hosts" || ok "/etc/hosts quedó como estaba"
expect "desconfiar: se quita la autoridad del sistema" 0 'LISTO' -- sudo -n bash "$HERE/../data/servipanel-root.sh" desconfiar
[[ ! -e "/usr/local/share/ca-certificates/servipanel-$(id -un).crt" ]] && ok "no queda la autoridad" || fail "quedó la autoridad"

echo
[[ $FAILS -eq 0 ]] && echo "RESULTADO: todo bien" || echo "RESULTADO: $FAILS fallas"
exit $(( FAILS > 0 ))
