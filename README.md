# Auto Frame Window Counter v0.10.1 (sin compilar ni probar en juego)

## Uso
1. Juga el nivel (sin practica), o usa el playtest del editor (boton de arriba a la izquierda).
2. Pausa > boton del logo > **Analizar** (o F6).
3. Reinicia y juga: ventana de cada click, aros en el nivel, contador por rangos y tu timing (antes/tarde).
- Menu: pestanas Inicio (L*, resumen), Clicks (lista por nivel o dificultad), Opciones.
- F7: replay con pantalla de inicio.
- Guardado: `macro-*.json`, `analisis-*.json` (se recarga solo), `resultados-*.csv`.

## Nuevo en 0.4
- Pestana Entrenar: tu sesgo, % de acierto por click, intentos estimados y que practicar primero.
- Barra de timing en practica y editor.
- Aviso "Moriste por" si tu ultimo click quedo fuera de la ventana.
- Arreglo: un intento desde checkpoint ya no reemplaza tu run grabado.
- Volver a analizar borra las estadisticas del entrenador.

## Nuevo en 0.5
- Pestana Mapa y franja de calor opcional.
- Importar macro (.gdr2, .gdr.json): boton en Inicio. No soporta .gdr binario ni Mega Hack.
- Reporte HTML. Al morir: cuanto te pasaste o que click falto (hay que analizar antes).

- 0.6: marca clicks [DE MAS] y, si activas "ruta" en ajustes, prueba temprano/tarde para agrandar la ventana siguiente.

- 0.7: al editar objetos los clicks quedan viejos (~). Recalcular/Reparar (F9) solo en editor; Deshacer restaura la macro.
  Los % de 60/144 FPS son una estimacion sin CBF.

- 0.8: en el editor analiza solo al terminar de probar y repara al soltar un objeto; la camara queda quieta.

## Video (0.9)
F10 o "Grabar video" (modo juego, con analisis). Necesita ffmpeg.exe en la carpeta de config del mod o en el PATH.
Se guarda en `videos/` de la carpeta save. Shaders pueden no salir; solo lleva la cancion, sin efectos de sonido.

- 0.10: aclaraciones (dependencia del click anterior; ventanas partidas solo con precision Maxima).

## L*
Formula publicada por NaN GD en nandl.pages.dev. Nervios y fatiga estan en 0 (apagados):
el valor de las constantes lo pones vos en ajustes.

Marcas: `+` supera el maximo, `*` ventana partida, `?` sin datos suficientes, `desync` el replay no coincide.

## Limites
- Cada prueba arranca desde el inicio (sin checkpoints).
- Desactiva Physics Bypass, noclip, speedhack y bots. Los triggers random pueden desincronizar.
- Decimales CBF es experimental. Solo practica/analisis, no para records.
