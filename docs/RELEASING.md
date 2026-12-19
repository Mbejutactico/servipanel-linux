# Cómo publicar una versión

Los releases los crea GitHub Actions (`.github/workflows/release.yml`) al subir una etiqueta.

1. Cambiar la versión en `CMakeLists.txt`: `project(servipanel VERSION 0.1.1 ...)`.
2. Escribir las notas en `docs/releases/v0.1.1.md` (opcional).
3. Subir a `master` y esperar que **CI** quede en verde.
4. Crear y subir la etiqueta:

   ```bash
   git tag -a v0.1.1 -m "ServiPanel 0.1.1"
   git push origin v0.1.1
   ```

El flujo comprueba que la etiqueta apunte a un commit de `master` y coincida con la versión de `CMakeLists.txt`. Después compila, ejecuta todas las pruebas (también la de systemd real), arma el paquete, calcula el SHA-256, firma la atestación y crea el release.

Si falla: corregir en `master`, borrar la etiqueta (`git tag -d v0.1.1 && git push origin :refs/tags/v0.1.1`) y volver a crearla.
