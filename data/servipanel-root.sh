#!/usr/bin/env bash
# ServiPanel — tareas de administrador para los sitios locales. ServiPanel lo ejecuta con pkexec (la
# ventanita de contraseña del sistema), una tarea por vez. No queda instalado: se ejecuta y termina.
#   sitios [--confiar ARCHIVO.crt] CARPETA [nombre.test=tipo:destino …]
#        aplica la lista de sitios (sin sitios: quita todo); con --confiar, antes confía en la autoridad
#        tipo: puerto (destino = número), carpeta o php (destino = carpeta)
#        CARPETA: la de los certificados (~/.local/share/servipanel/sitios)
#   confiar ARCHIVO.crt       agrega la autoridad de ServiPanel a los certificados del sistema
#   desconfiar                la quita
#   instalar caddy|php-fpm|certutil
#
# Pruebas: con SERVIPANEL_ROOT=/carpeta/temporal todo pasa dentro de esa carpeta y las órdenes del
# sistema (systemctl, gestor de paquetes, update-ca-trust…) solo se anotan en $SERVIPANEL_ROOT/acciones.log.
set -euo pipefail
umask 022
export LC_ALL=C

R="${SERVIPANEL_ROOT:-}"
PRUEBA=0; [[ -n "$R" ]] && PRUEBA=1
ETC="$R/etc/servipanel/sitios"
UNIDADES="$R/etc/systemd/system"
HOSTS="$R/etc/hosts"
MARCA_INICIO="# >>> ServiPanel: sitios locales (no editar a mano)"
MARCA_FIN="# <<< ServiPanel"

fallo() { echo "ERROR: $*" >&2; exit 1; }
paso()  { echo "==> $*"; }
hacer() {
  if [[ $PRUEBA -eq 1 ]]; then echo "$*" >> "$R/acciones.log"; return 0; fi
  "$@"
}

# ------------------------------------------------------------------ quién pidió la tarea
usuario_pedido() {
  if [[ $PRUEBA -eq 1 ]]; then echo "${SERVIPANEL_TEST_USER:-$(id -un)}"; return; fi
  # pkexec (desde ServiPanel) o sudo (desde uninstall.sh)
  local uid="${PKEXEC_UID:-${SUDO_UID:-}}"
  [[ -n "$uid" && "$uid" != 0 ]] || fallo "Hay que ejecutarlo desde ServiPanel (pkexec)."
  getent passwd "$uid" | cut -d: -f1
}
casa_de()  { if [[ $PRUEBA -eq 1 ]]; then echo "$R/home/$1"; else getent passwd "$1" | cut -d: -f6; fi; }
grupo_de() { if [[ $PRUEBA -eq 1 ]]; then id -gn; else id -gn "$1"; fi; }
es_de()    { [[ $PRUEBA -eq 1 || "$(stat -c %U "$2")" == "$1" ]]; }

# Archivo o carpeta del usuario, dentro de su carpeta personal y sin enlaces raros
propio() {   # propio USUARIO RUTA -> ruta real
  local casa real
  casa="$(realpath -e "$(casa_de "$1")")" || return 1
  real="$(realpath -e "$2" 2>/dev/null)" || return 1
  [[ "$real" == "$casa"/* ]] || return 1
  es_de "$1" "$real" || return 1
  printf '%s\n' "$real"
}

nombre_valido() {
  [[ ${#1} -le 200 && "$1" =~ ^([a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?\.)+test$ ]]
}
# Rutas que van dentro del Caddyfile y de las unidades: sin comillas, llaves, barras invertidas, %, $…
ruta_segura() {
  [[ "$1" == /* && ${#1} -le 500 && "$1" != *'/../'* && "$1" != *'/..' ]] || return 1
  case "$1" in *[\"\\\{\}\|%\`\$]*|*$'\n'*|*$'\t'*|*$'\r'*) return 1 ;; esac
  return 0
}

detectar_gestor() {
  if [[ $PRUEBA -eq 1 && -n "${SERVIPANEL_TEST_PM:-}" ]]; then echo "$SERVIPANEL_TEST_PM"; return; fi
  local g
  for g in pacman apt-get dnf zypper; do command -v "$g" >/dev/null && { echo "$g"; return; }; done
  echo ""
}

programa_caddy() {
  if [[ $PRUEBA -eq 1 ]]; then echo "${SERVIPANEL_TEST_CADDY:-/usr/bin/caddy}"; return; fi
  command -v caddy || true
}
programa_php() {
  if [[ $PRUEBA -eq 1 ]]; then echo "${SERVIPANEL_TEST_PHP:-}"; return; fi
  local p
  p="$(PATH="/usr/sbin:/usr/bin:/usr/local/sbin:$PATH" command -v php-fpm || true)"
  [[ -n "$p" ]] && { echo "$p"; return; }
  # php-fpm8.3 (Debian/Ubuntu), php-fpm8 (otros): el de versión más nueva
  find /usr/sbin /usr/bin -maxdepth 1 -name 'php-fpm*' -type f -perm -u+x 2>/dev/null | sort -V | tail -1
}

# ------------------------------------------------------------------ /etc/hosts
hosts_escribir() {   # hosts_escribir nombre… (sin nombres: quita el bloque)
  [[ -f "$HOSTS" ]] || : > "$HOSTS"
  local tmp; tmp="$(mktemp)"
  awk -v a="$MARCA_INICIO" -v b="$MARCA_FIN" '$0==a{skip=1; next} $0==b{skip=0; next} !skip' "$HOSTS" > "$tmp"
  # sin líneas vacías sobrantes al final
  sed -i -e :a -e '/^\n*$/{$d;N;ba' -e '}' "$tmp"
  if [[ $# -gt 0 ]]; then
    {
      echo
      echo "$MARCA_INICIO"
      local n
      for n in "$@"; do printf '127.0.0.1\t%s\n::1\t\t%s\n' "$n" "$n"; done
      echo "$MARCA_FIN"
    } >> "$tmp"
  fi
  # Se reescribe en el mismo archivo (por si /etc/hosts es un enlace)
  cat "$tmp" > "$HOSTS"
  rm -f "$tmp"
}

# ------------------------------------------------------------------ sitios
quitar_sitios() {
  paso "Quitando los sitios locales"
  # Uno por uno y solo si existe: con una unidad que no existe, systemctl no apaga ninguna
  local u
  for u in servipanel-sitios.service servipanel-php.service; do
    if [[ -f "$UNIDADES/$u" ]]; then hacer systemctl disable --now "$u" 2>/dev/null || true; fi
  done
  rm -f "$UNIDADES/servipanel-sitios.service" "$UNIDADES/servipanel-php.service"
  rm -f "$ETC/Caddyfile" "$ETC/php-fpm.conf" "$ETC/usuario"
  rmdir "$ETC" 2>/dev/null || true
  hosts_escribir
  hacer systemctl daemon-reload
  echo "LISTO"
}

# Si tu servidor está apagado, Caddy responde 502 con una página vacía: acá se explica qué pasa.
# Solo cuando no se pudo hablar con él: los errores que responde tu app pasan sin cambios.
# Sin llaves en el HTML (Caddy las toma como variables) y con «expression», que entiende desde la 2.6.
pagina_apagado() {   # nombre, puerto (los dos ya validados)
  local p='<!doctype html><html lang="es"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width">'
  p+='<meta name="color-scheme" content="light dark">'
  p+="<title>$1: tu servidor no responde</title></head>"
  p+='<body style="font:17px/1.5 system-ui,sans-serif;max-width:36em;margin:12vh auto;padding:0 1.2em">'
  p+="<h1 style=\"font-size:1.5em\">Tu servidor no responde en el puerto $2</h1>"
  p+="<p>El sitio <b>$1</b> está bien configurado, pero no pude conectarme con tu servidor. Casi siempre es porque está apagado: enciéndelo y recarga esta página.</p>"
  p+="<p>Si ya está encendido, revisa que use el puerto $2 y que ese puerto sea HTTP, no HTTPS.</p>"
  p+="<p lang=\"en\" style=\"opacity:.75\">Your server isn't responding on port $2. It's probably stopped: start it and reload this page.</p>"
  p+='<p style="opacity:.6;font-size:.85em">ServiPanel · error 502</p></body></html>'
  printf '\thandle_errors {\n\t\t@apagado expression `{http.error.status_code} == 502`\n\t\thandle @apagado {\n'
  printf '\t\t\theader Content-Type "text/html; charset=utf-8"\n\t\t\theader Cache-Control no-store\n'
  printf '\t\t\trespond `%s` 502\n\t\t}\n\t}' "$p"
}

sitios() {
  local u carpeta casa grupo caddy php="" usa_php=0 par nombre resto tipo destino real
  u="$(usuario_pedido)"
  [[ "$u" =~ ^[a-z_][a-z0-9_-]{0,31}$ ]] || fallo "Nombre de usuario no compatible: $u"
  if [[ "${1:-}" == --confiar ]]; then
    ( confiar "${2:-}" ) || exit 1
    shift 2
  fi
  carpeta="${1:-}"; shift || true
  [[ -n "$carpeta" ]] || fallo "Falta la carpeta de los certificados."
  if [[ -f "$ETC/usuario" && "$(cat "$ETC/usuario")" != "$u" ]]; then
    fallo "Los sitios locales ya los usa otro usuario de esta PC ($(cat "$ETC/usuario"))."
  fi
  if [[ $# -eq 0 ]]; then quitar_sitios; return; fi

  casa="$(casa_de "$u")"
  carpeta="$(propio "$u" "$carpeta")" || fallo "La carpeta de certificados tiene que ser tuya, dentro de tu carpeta personal."
  ruta_segura "$carpeta" || fallo "La carpeta de certificados tiene caracteres no permitidos: $carpeta"
  ruta_segura "$casa" || fallo "Tu carpeta personal tiene caracteres no permitidos."
  grupo="$(grupo_de "$u")"
  caddy="$(programa_caddy)"
  [[ -n "$caddy" && ( $PRUEBA -eq 1 || -x "$caddy" ) ]] || fallo "Falta Caddy. Instálalo desde ServiPanel (Sitios → Instalar Caddy)."

  local nombres=() bloques="" vistos=" "
  for par in "$@"; do
    nombre="${par%%=*}"; resto="${par#*=}"
    tipo="${resto%%:*}"; destino="${resto#*:}"
    [[ "$par" == *=*:* ]] || fallo "Sitio mal escrito: $par"
    nombre_valido "$nombre" || fallo "Nombre de sitio no válido: $nombre (tiene que terminar en .test)"
    [[ "$vistos" != *" $nombre "* ]] || fallo "Sitio repetido: $nombre"
    vistos+="$nombre "
    for real in "$carpeta/$nombre.crt" "$carpeta/$nombre.key"; do
      [[ -f "$real" && ! -L "$real" ]] || fallo "Falta el certificado de $nombre ($real)."
      es_de "$u" "$real" || fallo "El certificado de $nombre no es tuyo."
    done
    bloques+="$nombre {"$'\n'
    bloques+="	tls \"$carpeta/$nombre.crt\" \"$carpeta/$nombre.key\""$'\n'
    case "$tipo" in
      puerto)
        [[ "$destino" =~ ^[0-9]{1,5}$ && "$destino" -ge 1 && "$destino" -le 65535 ]] || fallo "Puerto no válido para $nombre: $destino"
        [[ "$destino" != 443 ]] || fallo "$nombre no puede apuntar al puerto 443: es el de los sitios."
        bloques+="	reverse_proxy localhost:$destino"$'\n'
        bloques+="$(pagina_apagado "$nombre" "$destino")"$'\n'
        ;;
      carpeta|php)
        ruta_segura "$destino" || fallo "La carpeta de $nombre tiene caracteres no permitidos: $destino"
        real="$(realpath -e "$destino" 2>/dev/null)" && [[ -d "$real" ]] || fallo "No existe la carpeta de $nombre: $destino"
        ruta_segura "$real" || fallo "La carpeta de $nombre tiene caracteres no permitidos: $real"
        bloques+="	root * \"$real\""$'\n'
        if [[ "$tipo" == php ]]; then
          bloques+="	php_fastcgi unix//run/servipanel-php/php.sock"$'\n'
          usa_php=1
        fi
        bloques+="	file_server"$'\n'
        ;;
      *) fallo "Tipo de sitio desconocido: $tipo" ;;
    esac
    bloques+="}"$'\n'
    nombres+=("$nombre")
  done
  if [[ $usa_php -eq 1 ]]; then
    php="$(programa_php)"
    [[ -n "$php" ]] || fallo "Para sitios con PHP falta php-fpm. Instálalo desde ServiPanel (Sitios → Instalar PHP)."
  fi

  paso "Preparando la configuración de Caddy"
  mkdir -p "$ETC" "$UNIDADES"
  {
    echo "# Generado por ServiPanel para $u — no editar a mano: se reescribe al cambiar los sitios."
    echo "{"
    echo "	admin off"
    echo "	auto_https disable_redirects"
    echo "}"
    echo
    printf '%s' "$bloques"
  } > "$ETC/Caddyfile.nuevo"
  chmod 644 "$ETC/Caddyfile.nuevo"
  # Se comprueba antes de reemplazar la que funciona (como tu usuario: así se ve si puede leer todo)
  if [[ $PRUEBA -eq 0 ]]; then
    runuser -u "$u" -- "$caddy" validate --config "$ETC/Caddyfile.nuevo" --adapter caddyfile >/dev/null 2>"$ETC/validar.log" \
      || { cat "$ETC/validar.log" >&2; rm -f "$ETC/Caddyfile.nuevo" "$ETC/validar.log"; fallo "Caddy no aceptó la configuración."; }
    rm -f "$ETC/validar.log"
  elif [[ -n "${SERVIPANEL_TEST_VALIDATE:-}" ]]; then
    "$caddy" validate --config "$ETC/Caddyfile.nuevo" --adapter caddyfile >/dev/null 2>&1 \
      || { "$caddy" validate --config "$ETC/Caddyfile.nuevo" --adapter caddyfile >&2 || true; rm -f "$ETC/Caddyfile.nuevo"; fallo "Caddy no aceptó la configuración."; }
  fi
  mv -f "$ETC/Caddyfile.nuevo" "$ETC/Caddyfile"
  echo "$u" > "$ETC/usuario"

  local despues="network.target" quiere=""
  if [[ $usa_php -eq 1 ]]; then
    cat > "$ETC/php-fpm.conf" <<PHPFPM
; Generado por ServiPanel — PHP para los sitios locales, con el usuario $u
[global]
error_log = syslog
syslog.ident = servipanel-php
daemonize = no

[sitios]
listen = /run/servipanel-php/php.sock
listen.mode = 0600
pm = ondemand
pm.max_children = 8
pm.process_idle_timeout = 30s
catch_workers_output = yes
PHPFPM
    cat > "$UNIDADES/servipanel-php.service" <<UNIT
# Generado por ServiPanel
[Unit]
Description=ServiPanel: PHP para los sitios locales ($u)

[Service]
User=$u
Group=$grupo
RuntimeDirectory=servipanel-php
ExecStart=$php --nodaemonize --fpm-config /etc/servipanel/sitios/php-fpm.conf
ExecReload=/bin/kill -USR2 \$MAINPID
Restart=on-failure
NoNewPrivileges=yes

[Install]
WantedBy=multi-user.target
UNIT
    despues+=" servipanel-php.service"; quiere="Wants=servipanel-php.service"
  else
    if [[ -f "$UNIDADES/servipanel-php.service" ]]; then hacer systemctl disable --now servipanel-php.service || true; fi
    rm -f "$UNIDADES/servipanel-php.service" "$ETC/php-fpm.conf"
  fi
  cat > "$UNIDADES/servipanel-sitios.service" <<UNIT
# Generado por ServiPanel
[Unit]
Description=ServiPanel: sitios locales con HTTPS ($u)
After=$despues
$quiere

[Service]
Type=notify
User=$u
Group=$grupo
Environment="HOME=$casa" "XDG_DATA_HOME=$carpeta/caddy" "XDG_CONFIG_HOME=$carpeta/caddy"
ExecStart=$caddy run --config /etc/servipanel/sitios/Caddyfile --adapter caddyfile
Restart=on-failure
# Con tu usuario, con permiso solo para usar los puertos bajos (443)
AmbientCapabilities=CAP_NET_BIND_SERVICE
CapabilityBoundingSet=CAP_NET_BIND_SERVICE
NoNewPrivileges=yes

[Install]
WantedBy=multi-user.target
UNIT
  chmod 644 "$UNIDADES/servipanel-sitios.service"
  [[ -f "$UNIDADES/servipanel-php.service" ]] && chmod 644 "$UNIDADES/servipanel-php.service"

  paso "Agregando los nombres a /etc/hosts: ${nombres[*]}"
  hosts_escribir "${nombres[@]}"

  paso "Encendiendo los sitios"
  hacer systemctl daemon-reload
  if [[ $usa_php -eq 1 ]]; then
    hacer systemctl enable servipanel-php.service
    hacer systemctl restart servipanel-php.service
  fi
  hacer systemctl enable servipanel-sitios.service
  hacer systemctl restart servipanel-sitios.service || fallo "Caddy no pudo iniciar. Mira el registro de «Sitios locales» en ServiPanel."
  echo "LISTO"
}

# ------------------------------------------------------------------ certificados del sistema
destino_confianza() {   # carpeta y orden para actualizar, según la distro
  if   [[ -d "$R/etc/ca-certificates/trust-source/anchors" ]]; then echo "$R/etc/ca-certificates/trust-source/anchors update-ca-trust"
  elif [[ -d "$R/etc/pki/ca-trust/source/anchors" ]];        then echo "$R/etc/pki/ca-trust/source/anchors update-ca-trust"
  elif [[ -d "$R/usr/local/share/ca-certificates" ]];        then echo "$R/usr/local/share/ca-certificates update-ca-certificates"
  elif [[ -d "$R/usr/share/pki/trust/anchors" ]];            then echo "$R/usr/share/pki/trust/anchors update-ca-certificates"
  else return 1
  fi
}

confiar() {
  local u ca dir orden
  u="$(usuario_pedido)"
  [[ "$u" =~ ^[a-z_][a-z0-9_-]{0,31}$ ]] || fallo "Nombre de usuario no compatible: $u"
  ca="$(propio "$u" "${1:-}")" || fallo "El certificado tiene que ser tuyo, dentro de tu carpeta personal."
  [[ -f "$ca" && $(stat -c %s "$ca") -lt 20000 ]] || fallo "No es un certificado."
  # Solo la autoridad de ServiPanel: con la restricción a nombres .test
  openssl x509 -in "$ca" -noout -subject 2>/dev/null | grep -q 'ServiPanel CA' || fallo "No es la autoridad de ServiPanel."
  openssl x509 -in "$ca" -noout -text 2>/dev/null | grep -q 'CA:TRUE' || fallo "No es una autoridad."
  openssl x509 -in "$ca" -noout -text 2>/dev/null | grep -A2 'Name Constraints' | grep -q 'DNS:test' \
    || fallo "La autoridad no está limitada a nombres .test."
  read -r dir orden < <(destino_confianza) || fallo "No reconozco dónde guarda los certificados este sistema."
  paso "Agregando la autoridad de ServiPanel a los certificados del sistema"
  install -m 644 "$ca" "$dir/servipanel-$u.crt"
  hacer "$orden"
  echo "LISTO"
}

desconfiar() {
  local u dir orden
  u="$(usuario_pedido)"
  [[ "$u" =~ ^[a-z_][a-z0-9_-]{0,31}$ ]] || fallo "Nombre de usuario no compatible: $u"
  read -r dir orden < <(destino_confianza) || { echo "LISTO"; return; }
  if [[ -f "$dir/servipanel-$u.crt" ]]; then
    rm -f "$dir/servipanel-$u.crt"
    hacer "$orden"
  fi
  echo "LISTO"
}

# ------------------------------------------------------------------ paquetes
instalar() {
  local que="${1:-}" gestor paquete
  gestor="$(detectar_gestor)"
  [[ -n "$gestor" ]] || fallo "No reconozco el gestor de paquetes de este sistema."
  case "$que:$gestor" in
    caddy:*)            paquete=caddy ;;
    php-fpm:pacman)     paquete="php-fpm" ;;
    php-fpm:apt-get)    paquete="php-fpm" ;;
    php-fpm:dnf)        paquete="php-fpm" ;;
    php-fpm:zypper)     paquete=php8-fpm ;;
    certutil:pacman)    paquete=nss ;;
    certutil:apt-get)   paquete=libnss3-tools ;;
    certutil:dnf)       paquete=nss-tools ;;
    certutil:zypper)    paquete=mozilla-nss-tools ;;
    *) fallo "No sé instalar «$que»." ;;
  esac
  paso "Instalando $paquete"
  local antes=0
  [[ $PRUEBA -eq 0 ]] && systemctl is-enabled --quiet caddy.service 2>/dev/null && antes=1
  case "$gestor" in
    pacman)  hacer pacman -S --needed --noconfirm "$paquete" ;;
    apt-get) hacer env DEBIAN_FRONTEND=noninteractive apt-get install -y "$paquete" ;;
    dnf)     hacer dnf install -y "$paquete" ;;
    zypper)  hacer zypper --non-interactive install "$paquete" ;;
  esac
  # Debian y Ubuntu encienden el Caddy del paquete (en el puerto 80): ServiPanel usa el suyo
  if [[ "$que" == caddy && "$gestor" == apt-get && $antes -eq 0 && $PRUEBA -eq 0 ]]; then
    systemctl disable --now caddy.service >/dev/null 2>&1 || true
  fi
  echo "LISTO"
}

# ------------------------------------------------------------------ principal
[[ $PRUEBA -eq 1 || $EUID -eq 0 ]] || fallo "Necesita permisos de administrador (pkexec)."
tarea="${1:-}"; shift || true
case "$tarea" in
  sitios)     sitios "$@" ;;
  confiar)    confiar "$@" ;;
  desconfiar) desconfiar ;;
  instalar)   instalar "$@" ;;
  *) fallo "Tarea desconocida: ${tarea:-(ninguna)}" ;;
esac
