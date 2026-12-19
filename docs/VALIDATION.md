# Rendimiento · Performance

| Medición | Resultado | Cómo |
|---|---|---|
| Memoria (RSS / PSS) con la ventana abierta y 7 servicios | ≈ 48 MB / ≈ 46 MB | Ubuntu 24.04, Qt 6.4, sin pantalla (`QT_QPA_PLATFORM=offscreen`), 0.2.0 |
| CPU en reposo con la ventana abierta | ≈ 0,3 % de un núcleo | Ídem, 20 s |
| Tamaño del programa | ≈ 650 KB (usa las bibliotecas Qt del sistema) | `ls -la ~/.local/bin/servipanel` |
| Instalación con el programa ya compilado | < 1 s | `install.sh` del paquete `x86_64` |
| systemd colgado en 3 servicios | la ventana sigue respondiendo; la terminal espera como máximo 1,5 s por servicio | `tests/fallos.sh` |
| Compilación | ≈ 20 s | 2 núcleos |

Con la ventana oculta revisa los servicios cada 4 s en lugar de 1,5 s. Con una pantalla real y el tema del escritorio, la memoria sube un poco por las fuentes y el estilo.

## Cómo medir

```bash
pid=$(pgrep -x servipanel)
grep VmRSS /proc/$pid/status
grep '^Pss:' /proc/$pid/smaps_rollup
top -b -d 1 -n 30 -p $pid | awk '/servipanel/ {print $9}'
```
