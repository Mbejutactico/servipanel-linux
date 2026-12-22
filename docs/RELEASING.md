# Cómo publicar una versión

Los releases los crea GitHub Actions (`.github/workflows/release.yml`) al subir una etiqueta.

1. Cambiar la versión en `CMakeLists.txt`: `project(servipanel VERSION 0.2.1 ...)`.
2. Escribir las notas en `docs/releases/v0.2.1.md` (opcional).
3. Subir a `master` y esperar que **CI** quede en verde.
4. Crear y subir la etiqueta:

   ```bash
   git tag -a v0.2.1 -m "ServiPanel 0.2.1"
   git push origin v0.2.1
   ```

El flujo comprueba que la etiqueta apunte a un commit de `master` y coincida con la versión de `CMakeLists.txt`. Después compila, ejecuta todas las pruebas (también la de systemd real) y arma dos paquetes: solo código (`servipanel-X.tar.gz`) y código más programa ya compilado (`servipanel-X-x86_64.tar.gz`), más el `PKGBUILD` para AUR y su `servipanel.install`. Prueba que `install.sh` instale ese programa sin compilar, calcula los SHA-256, firma la atestación y crea el release.

Si falla: corregir en `master`, borrar la etiqueta (`git tag -d v0.2.1 && git push origin :refs/tags/v0.2.1`) y volver a crearla.

## Publicar en AUR

El release trae el `PKGBUILD` ya completo y su `servipanel.install` (al desinstalar quita los sitios `.test`). AUR no se actualiza solo: hay que subirlos con tu cuenta.

La primera vez: crea una cuenta en [aur.archlinux.org](https://aur.archlinux.org), agrega tu clave SSH pública en *My Account* y luego:

```bash
git clone ssh://aur@aur.archlinux.org/servipanel.git ~/aur-servipanel   # vacío la primera vez
```

En cada versión (por ejemplo `0.3.0`):

```bash
cd ~/aur-servipanel
gh release download v0.3.0 --repo Mbejutactico/servipanel-linux --pattern PKGBUILD --pattern servipanel.install --clobber
makepkg --printsrcinfo > .SRCINFO
makepkg -si                       # probarlo antes de publicar
git add PKGBUILD servipanel.install .SRCINFO
git commit -m "0.3.0"
git push
```

El CI arma el mismo `PKGBUILD` con `makepkg` en Arch en cada cambio, lo instala, lo abre y lo desinstala (`scripts/render-pkgbuild.sh` completa `packaging/aur/PKGBUILD.in` igual que el release).
