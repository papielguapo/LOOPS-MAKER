# LOOPS MAKER 2.1 · Auditoría funcional

Se probaron los procesadores de efecto e instrumento mediante ejecutables de prueba de JUCE en Windows x64. Las capturas son de las interfaces de los procesadores. La prueba no abrió ni modificó una sesión de FL Studio.

## Hallazgos corregidos

- **Bajo en la versión con voz.** La mezcla anterior restaba la batería de la señal completa y conservaba el bajo. La nueva versión utiliza exclusivamente el canal instrumental del modelo y, si se elige Con voz, suma el canal vocal.
- **Cancelación.** Los loops se preparan en un lote temporal. Solo se reemplaza el anterior al completarse el lote nuevo. La prueba canceló un lote con 20 loops existentes y comprobó que se conservaban.
- **Fuente ambigua.** La etiqueta de la onda diferencia la prueba de IA, la fuente elegida antes de generar y la fuente de la toma activa.
- **Dibujo y MIDI.** La interfaz copia el estado antes de dibujar. El audio evita esperar a que termine el dibujo. Las teclas, zonas y posiciones MIDI se leen del mismo mapa.
- **Persistencia.** Se guarda la referencia de tonalidad, el BPM manual y el modo de extracción. El instrumento recupera el audio y el mapa de la toma seleccionada.

## Verificaciones

| Prueba | Resultado |
| --- | --- |
| Separación real en dos mezclas sobre 431 514 muestras por canal | La salida sin voz coincidió muestra a muestra con el canal Otros. La diferencia máxima de la salida con voz frente a Otros + Voz fue 0,000000239 en escala normalizada. |
| Rutas simuladas, mono, estéreo, 44,1 y 48 kHz, ventanas solapadas | Pruebas de test_melodies.py superadas. |
| Cambio de modo y generación | Se generaron loops a partir de ambas mezclas de la misma separación, con el filtro espectral adicional desactivado. |
| Exportación con tempo simulado de 137,50 BPM | Dos lotes de 20 WAV estéreo, 44,1 kHz, PCM de 24 bits. Cada archivo tenía 615 796 muestras por canal, sin silencio total ni saturación digital. |
| Tono independiente del tiempo | Una senoide de 440 Hz, transpuesta 12 semitonos, dio 881 cruces ascendentes en un segundo al 75 % y 150 % de Stretch. |
| MIDI | Las 12 notas 60 a 71 produjeron sonido desde el evento previsto. Se comprobaron Auto, unir, insertar, mover, silenciar, cambiar de toma y restaurar posiciones. |
| Presets y Key | Se comprobó la recuperación de un preset y el reconocimiento de sostenidos, bemoles y modo menor. |

## Límites y comprobaciones pendientes

La separación por IA puede dejar restos de otros instrumentos. El análisis comprueba la ruta de mezcla y las propiedades digitales, no la ausencia perceptiva de filtraciones. Auto busca ataques próximos a las divisiones y no identifica cada nota de una interpretación. Las ediciones del piano controlan la reproducción por cortes. No reescriben el audio exportado del loop completo.

Pendiente de validar dentro de FL Studio 2026 tras reiniciar el programa con la versión 2.1. Comprobar el arrastre al Playlist, el controlador MIDI físico, las acciones del ratón y la reapertura del proyecto. El tempo sincronizado se lee del host. La Key es una referencia local. No se instaló un controlador externo de sincronización.

## Reproducción

Compila y ejecuta los dos programas de comprobación según README.md. Ejecuta test_melodies.py con el entorno Python del motor de IA. La variable LOOPS_CHECK_AI=1 activa la prueba de integración con el modelo instalado. El audio usado en desarrollo no se incluye en el repositorio.
