# Rendimiento · Performance

| Medición | Resultado | Cómo |
|---|---|---|
| Memoria (RSS / PSS) con la ventana abierta y 7 servicios | ≈ 46 MB / ≈ 44 MB | Ubuntu 24.04, Qt 6.4, sin pantalla (`QT_QPA_PLATFORM=offscreen`), 0.1.0 |
| CPU en reposo con la ventana abierta | ≈ 0,4 % de un núcleo | Ídem, 16 s |
| Tamaño del programa | ≈ 450 KB (usa las bibliotecas Qt del sistema) | `ls -la ~/.local/bin/servipanel` |
| Compilación | ≈ 20 s | 2 núcleos |

Con la ventana oculta revisa los servicios cada 4 s en lugar de 1,5 s. Con una pantalla real y el tema del escritorio, la memoria sube un poco por las fuentes y el estilo.

## Cómo medir

```bash
pid=$(pgrep -x servipanel)
grep VmRSS /proc/$pid/status
grep '^Pss:' /proc/$pid/smaps_rollup
top -b -d 1 -n 30 -p $pid | awk '/servipanel/ {print $9}'
```
