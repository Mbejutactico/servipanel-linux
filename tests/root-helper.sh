#!/usr/bin/env bash
# Prueba el ayudante de administrador (data/servipanel-root.sh) dentro de una carpeta temporal que hace
# de /: nada se instala ni se cambia en el sistema. Las órdenes (systemctl, gestor de paquetes…) se anotan.
# Si hay caddy, además comprueba que Caddy acepte la configuración que se genera.
set -uo pipefail
HERE="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
H="$HERE/../data/servipanel-root.sh"
R="$(mktemp -d)"
trap 'rm -rf "$R"' EXIT
U="$(id -un)"
CASA="$R/home/$U"
D="$CASA/.local/share/servipanel/sitios"
export SERVIPANEL_ROOT="$R" SERVIPANEL_TEST_USER="$U" SERVIPANEL_TEST_PHP=/usr/bin/php-fpm
FALLAS=0
ok()   { printf '  \033[32mok\033[0m   %s\n' "$*"; }
mal()  { printf '  \033[31mMAL\033[0m  %s\n' "$*"; FALLAS=$((FALLAS + 1)); }
anda() { if "$@" >"$R/salida" 2>&1; then ok "$DESC"; else mal "$DESC"; sed 's/^/        /' "$R/salida"; fi; }
falla(){ if "$@" >"$R/salida" 2>&1; then mal "debía fallar: $DESC"; sed 's/^/        /' "$R/salida"; else ok "falla como debe: $DESC"; fi; }
tiene(){ if grep -qF -- "$2" "$1"; then ok "$DESC"; else mal "$DESC (no encontré «$2» en ${1#"$R"})"; fi; }
linea(){ if grep -qxF -- "$2" "$1"; then ok "$DESC"; else mal "$DESC (falta la línea «$2» en ${1#"$R"})"; fi; }
notiene(){ if grep -qF -- "$2" "$1" 2>/dev/null; then mal "$DESC (sobra «$2» en ${1#"$R"})"; else ok "$DESC"; fi; }

mkdir -p "$D" "$CASA/web" "$R/etc" "$R/etc/ca-certificates/trust-source/anchors"
printf '127.0.0.1\tlocalhost\n::1\tlocalhost\n192.168.1.5\tmi-nas\n' > "$R/etc/hosts"
# Certificados de verdad (así Caddy puede validar la configuración)
cat > "$R/ca.cnf" <<'CNF'
[req]
distinguished_name = dn
prompt = no
x509_extensions = ca
[dn]
O = ServiPanel
CN = ServiPanel CA (prueba)
[ca]
basicConstraints = critical, CA:TRUE, pathlen:0
keyUsage = critical, keyCertSign, cRLSign
nameConstraints = critical, permitted;DNS:test
CNF
openssl req -x509 -new -config "$R/ca.cnf" -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -days 30 \
  -keyout "$D/ca.key" -out "$D/ca.crt" 2>/dev/null
for n in app.test blog.test; do
  openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -days 30 -subj "/CN=$n" \
    -addext "subjectAltName=DNS:$n" -keyout "$D/$n.key" -out "$D/$n.crt" 2>/dev/null
done

echo "== sitios"
DESC="un sitio a un puerto y otro con PHP" anda bash "$H" sitios "$D" app.test=puerto:3000 "blog.test=php:$CASA/web"
C="$R/etc/servipanel/sitios/Caddyfile"
DESC="Caddyfile: app.test va al puerto 3000"        tiene "$C" "reverse_proxy localhost:3000"
DESC="Caddyfile: app.test explica si el servidor está apagado" tiene "$C" "Tu servidor no responde en el puerto 3000"
DESC="Caddyfile: solo los sitios con puerto"; [[ $(grep -c 'handle_errors' "$C") -eq 1 ]] && ok "$DESC" || mal "$DESC"
DESC="Caddyfile: certificado de app.test"           tiene "$C" "tls \"$D/app.test.crt\" \"$D/app.test.key\""
DESC="Caddyfile: blog.test sirve la carpeta"        tiene "$C" "root * \"$CASA/web\""
DESC="Caddyfile: blog.test con PHP"                 tiene "$C" "php_fastcgi unix//run/servipanel-php/php.sock"
DESC="Caddyfile: sin panel de administración"       tiene "$C" "admin off"
DESC="Caddyfile: no ocupa el puerto 80"             tiene "$C" "auto_https disable_redirects"
UNI="$R/etc/systemd/system/servipanel-sitios.service"
DESC="servicio: corre con tu usuario"               tiene "$UNI" "User=$U"
DESC="servicio: solo puede usar puertos bajos"      tiene "$UNI" "AmbientCapabilities=CAP_NET_BIND_SERVICE"
DESC="servicio: sin más permisos"                   tiene "$UNI" "NoNewPrivileges=yes"
DESC="servicio: espera a PHP"                       tiene "$UNI" "Wants=servipanel-php.service"
DESC="servicio de PHP con tu usuario"               tiene "$R/etc/systemd/system/servipanel-php.service" "User=$U"
DESC="php-fpm escucha en el socket de los sitios"   tiene "$R/etc/servipanel/sitios/php-fpm.conf" "listen = /run/servipanel-php/php.sock"
DESC="/etc/hosts: app.test"                         tiene "$R/etc/hosts" $'127.0.0.1\tapp.test'
DESC="/etc/hosts: blog.test (IPv6)"                 tiene "$R/etc/hosts" $'::1\t\tblog.test'
DESC="/etc/hosts: lo que había sigue"               tiene "$R/etc/hosts" "mi-nas"
DESC="se encendió el servicio"                      tiene "$R/acciones.log" "systemctl restart servipanel-sitios.service"
DESC="se encendió PHP"                              tiene "$R/acciones.log" "systemctl restart servipanel-php.service"
DESC="queda anotado de quién son"                   tiene "$R/etc/servipanel/sitios/usuario" "$U"
if command -v caddy >/dev/null; then
  DESC="Caddy acepta la configuración (caddy validate)" \
    anda env SERVIPANEL_TEST_VALIDATE=1 SERVIPANEL_TEST_CADDY="$(command -v caddy)" bash "$H" sitios "$D" app.test=puerto:3000 "blog.test=php:$CASA/web"
else
  echo "  (sin caddy: no se valida la configuración con Caddy)"
fi

DESC="de nuevo, sin PHP" anda bash "$H" sitios "$D" app.test=puerto:8080
DESC="el bloque de /etc/hosts no se repite"; bash -c "[[ \$(grep -c '# >>> ServiPanel' '$R/etc/hosts') -eq 1 ]]" && ok "$DESC" || mal "$DESC"
DESC="/etc/hosts: blog.test ya no está"           notiene "$R/etc/hosts" "blog.test"
DESC="Caddyfile: ahora al 8080"                   tiene "$C" "reverse_proxy localhost:8080"
DESC="sin PHP: se quita su servicio"; bash -c "[[ ! -e '$R/etc/systemd/system/servipanel-php.service' ]]" && ok "$DESC" || mal "$DESC"
DESC="sin PHP: el servicio no lo espera"          notiene "$UNI" "servipanel-php"

echo "== rechazos (nada cambia)"
cp "$C" "$R/caddy-antes"
DESC="nombre que no es .test"             falla bash "$H" sitios "$D" google.com=puerto:80
DESC="nombre con mayúsculas"              falla bash "$H" sitios "$D" App.test=puerto:80
DESC="nombre con ../"                     falla bash "$H" sitios "$D" ../app.test=puerto:80
DESC="nombre con espacio"                 falla bash "$H" sitios "$D" "a b.test=puerto:80"
DESC="puerto 443"                         falla bash "$H" sitios "$D" app.test=puerto:443
DESC="puerto 70000"                       falla bash "$H" sitios "$D" app.test=puerto:70000
DESC="puerto con letras"                  falla bash "$H" sitios "$D" "app.test=puerto:80 x"
DESC="tipo desconocido"                   falla bash "$H" sitios "$D" app.test=raro:80
DESC="sitio repetido"                     falla bash "$H" sitios "$D" app.test=puerto:80 app.test=puerto:81
DESC="falta el certificado"               falla bash "$H" sitios "$D" otro.test=puerto:80
mkdir -p "$CASA/con\"comilla" "$CASA/con{llave}" "$CASA/con\$dolar"
DESC="carpeta con comillas"               falla bash "$H" sitios "$D" "app.test=carpeta:$CASA/con\"comilla"
DESC="carpeta con llaves"                 falla bash "$H" sitios "$D" "app.test=carpeta:$CASA/con{llave}"
DESC="carpeta con \$"                     falla bash "$H" sitios "$D" "app.test=carpeta:$CASA/con\$dolar"
DESC="carpeta que no existe"              falla bash "$H" sitios "$D" "app.test=carpeta:$CASA/no-existe"
DESC="carpeta de certificados ajena"      falla bash "$H" sitios "$R/etc" app.test=puerto:80
DESC="PHP sin php-fpm"                    falla env SERVIPANEL_TEST_PHP= bash "$H" sitios "$D" "blog.test=php:$CASA/web"
echo otra > "$R/etc/servipanel/sitios/usuario"
DESC="los sitios son de otro usuario"     falla bash "$H" sitios "$D" app.test=puerto:80
echo "$U" > "$R/etc/servipanel/sitios/usuario"
DESC="lo que falló no cambió nada"; cmp -s "$C" "$R/caddy-antes" && ok "$DESC" || mal "$DESC"
if command -v caddy >/dev/null; then
  printf 'no es un certificado\n' > "$D/roto.test.crt"; printf 'x\n' > "$D/roto.test.key"
  DESC="Caddy rechaza un certificado roto (y queda la configuración anterior)" \
    falla env SERVIPANEL_TEST_VALIDATE=1 SERVIPANEL_TEST_CADDY="$(command -v caddy)" bash "$H" sitios "$D" roto.test=puerto:80
  DESC="la configuración anterior sigue"; cmp -s "$C" "$R/caddy-antes" && ok "$DESC" || mal "$DESC"
fi

echo "== confiar en la autoridad"
DESC="confiar"                                 anda bash "$H" confiar "$D/ca.crt"
DESC="queda en los certificados del sistema"; cmp -s "$D/ca.crt" "$R/etc/ca-certificates/trust-source/anchors/servipanel-$U.crt" && ok "$DESC" || mal "$DESC"
DESC="se actualizan los certificados"          tiene "$R/acciones.log" "update-ca-trust"
DESC="no confía en un certificado común"       falla bash "$H" confiar "$D/app.test.crt"
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -days 30 -subj "/CN=ServiPanel CA (falsa)" \
  -addext "basicConstraints=critical,CA:TRUE" -keyout "$R/falsa.key" -out "$D/falsa.crt" 2>/dev/null
DESC="no confía en una autoridad sin el límite .test" falla bash "$H" confiar "$D/falsa.crt"
DESC="no confía en algo fuera de tu carpeta"   falla bash "$H" confiar "$R/etc/hosts"
DESC="desconfiar"                              anda bash "$H" desconfiar
DESC="se quitó del sistema"; bash -c "[[ ! -e '$R/etc/ca-certificates/trust-source/anchors/servipanel-$U.crt' ]]" && ok "$DESC" || mal "$DESC"
rm -rf "$R/etc/ca-certificates"; mkdir -p "$R/usr/local/share/ca-certificates"
DESC="Debian/Ubuntu: confiar"                  anda bash "$H" sitios --confiar "$D/ca.crt" "$D" app.test=puerto:8080
DESC="Debian/Ubuntu: queda en /usr/local/share/ca-certificates"; cmp -s "$D/ca.crt" "$R/usr/local/share/ca-certificates/servipanel-$U.crt" && ok "$DESC" || mal "$DESC"
DESC="Debian/Ubuntu: update-ca-certificates"   tiene "$R/acciones.log" "update-ca-certificates"

echo "== instalar"
: > "$R/acciones.log"
DESC="caddy con pacman"       anda env SERVIPANEL_TEST_PM=pacman bash "$H" instalar caddy
DESC="pacman -S caddy"        tiene "$R/acciones.log" "pacman -S --needed --noconfirm caddy"
DESC="php-fpm con apt"        anda env SERVIPANEL_TEST_PM=apt-get bash "$H" instalar php-fpm
DESC="apt-get install php-fpm" tiene "$R/acciones.log" "apt-get install -y php-fpm"
DESC="php-fpm con zypper"     anda env SERVIPANEL_TEST_PM=zypper bash "$H" instalar php-fpm
DESC="zypper php8-fpm"        tiene "$R/acciones.log" "install php8-fpm"
DESC="certutil con pacman"    anda env SERVIPANEL_TEST_PM=pacman bash "$H" instalar certutil
DESC="pacman -S nss"          tiene "$R/acciones.log" "pacman -S --needed --noconfirm nss"
DESC="nada fuera de la lista" falla env SERVIPANEL_TEST_PM=pacman bash "$H" instalar firefox
DESC="tarea desconocida"      falla bash "$H" borrar-todo

echo "== quitar todo"
: > "$R/acciones.log"
DESC="sin sitios"                          anda bash "$H" sitios "$D"
# Sin sitios con PHP ya no hay unidad de PHP: se apaga solo la de los sitios (con las dos juntas, systemctl no apaga ninguna)
DESC="se apagó el servicio, solo"          linea "$R/acciones.log" "systemctl disable --now servipanel-sitios.service"
DESC="no se nombra la unidad de PHP que no existe" notiene "$R/acciones.log" "servipanel-php"
DESC="no quedan unidades"; bash -c "[[ ! -e '$UNI' && ! -e '$R/etc/servipanel/sitios' ]]" && ok "$DESC" || mal "$DESC"
DESC="/etc/hosts sin el bloque"            notiene "$R/etc/hosts" "ServiPanel"
DESC="/etc/hosts: lo que había sigue"      tiene "$R/etc/hosts" "mi-nas"
DESC="/etc/hosts sin líneas vacías de más"; bash -c "[[ \"\$(tail -c 1 '$R/etc/hosts' | od -An -c | tr -d ' ')\" == '\n' && -n \"\$(tail -n 1 '$R/etc/hosts')\" ]]" && ok "$DESC" || mal "$DESC"

echo
[[ $FALLAS -eq 0 ]] && echo "RESULTADO: todo bien" || echo "RESULTADO: $FALLAS fallas"
exit $(( FALLAS > 0 ))
