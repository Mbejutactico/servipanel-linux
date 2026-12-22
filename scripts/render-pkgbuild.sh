#!/usr/bin/env bash
# Completa la plantilla del PKGBUILD para AUR con la versión y los SHA-256 (paquete de código y
# servipanel.install). La usan el flujo de Release y el CI (así el CI prueba lo mismo que se publica).
# Uso: scripts/render-pkgbuild.sh VERSION SHA256 SALIDA
set -euo pipefail
REPO="$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd)"
version="${1:?falta la versión}" sum="${2:?falta el SHA-256}" out="${3:?falta el archivo de salida}"
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "Versión inválida: $version" >&2; exit 1; }
[[ "$sum" =~ ^[0-9a-f]{64}$ ]] || { echo "SHA-256 inválido: $sum" >&2; exit 1; }
install_sum="$(sha256sum "$REPO/packaging/aur/servipanel.install" | cut -d' ' -f1)"
sed -e "s/@VERSION@/$version/g" -e "s/@SHA256@/$sum/g" -e "s/@INSTALL_SHA256@/$install_sum/g" \
  "$REPO/packaging/aur/PKGBUILD.in" > "$out"
cp "$REPO/packaging/aur/servipanel.install" "$(dirname "$out")/servipanel.install"
# Solo marcadores de la plantilla (@PALABRA@)
if grep -nE '@[A-Z0-9_]+@' "$out"; then
  echo "::error::Quedó un @…@ sin completar en el PKGBUILD" >&2
  exit 1
fi
