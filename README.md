# LOOPS MAKER

**papielguapo · VST3 de instrumento y efecto · Windows x64 · v2.0.0**

Convierte una canción en hasta 32 loops de 1 a 8 compases. Escucha las variaciones sobre la forma de onda y exporta tus favoritas al tempo del proyecto. El audio se procesa en tu equipo. Solo la instalación del motor opcional de IA necesita descargar paquetes y el modelo. El plugin no añade batería ni 808.

[Descargar LOOPS MAKER para Windows](https://github.com/papielguapo/LOOPS-MAKER/releases/latest/download/LOOPS-MAKER-Windows-x64.zip)

![Instrumento con piano de chops y herramientas de estudio](docs/instrument.png)

## Qué versión abrir

- **LOOPS MAKER Instrument** se abre como generador en el Channel Rack. Carga una canción, genera loops y selecciona uno con las flechas. Toca las notas MIDI 60 a 71 desde el Piano Roll o un controlador. Cada tecla reproduce una de doce divisiones iguales del loop. La velocidad controla el volumen y soltar la tecla detiene el corte con una caída breve. Puedes tocar varios a la vez. El proyecto guarda el audio del loop seleccionado dentro del estado del instrumento, lo que aumenta el tamaño del proyecto.
- **LOOPS MAKER** es el efecto para el Mixer. Conserva la entrada estéreo cuando no escuchas un loop. El teclado de la vista **Estudio** se puede tocar con el ratón en ambas versiones.

![Vista de ajustes y tonalidad de cada loop](docs/loops.png)

## Estudio

Pulsa **Estudio** junto al nombre del plugin para abrir el piano y las herramientas adicionales. **Ajustes** vuelve a la pantalla de generación.

**Tiempo y tono.** Stretch va del 50 al 200 %. Al 150 % se estira una porción más corta del original, manteniendo el tono y la duración final del lote. Semitonos controla la transposición por separado. Vuelve a generar para escuchar los cambios. La tonalidad junto a los favoritos es una estimación del loop ya procesado. Los WAV exportados incluyen esa estimación en el nombre. Las notas del piano disparan cortes, no transponen a esas notas.

**Biblioteca.** Escribe un nombre y pulsa Guardar. Mis presets recupera los ocho ajustes, Stretch y el enlace al tempo. Se crean archivos XML en %APPDATA%/papielguapo/LOOPS MAKER/Presets. Los presets no contienen audio. Si repites un nombre se guarda otra copia.

**Separación local.** Para activar esta función en un equipo nuevo instala Python 3.13 x64 con el lanzador py. Desde PowerShell ejecuta el script Instalar-IA.ps1 incluido junto a separate.py. Descarga HTDemucs (304 MB) y las dependencias en %LOCALAPPDATA%/papielguapo/LoopsMaker. Verifica el SHA-256 del modelo. Los VST3 funcionan sin instalar este módulo para todas las demás tareas.

1. Abre un archivo local. Para probar, elige unos 10 segundos con los extremos naranjas.
2. Pulsa **Separar con IA**. La CPU procesa el tramo y escribe Bateria, Bajo, Voz, Otros y Sin bateria en Música/LOOPS MAKER/Stems. La última mezcla es la señal de origen menos la batería estimada. Puede quedar sonido residual. Prueba WAV si el separador no reconoce el formato.
3. Pulsa **Carpeta** para ver los WAV. Elige **Otros** para buscar material melódico o **Sin bateria** para mantener también el bajo y la voz. Pulsa **Usar pista** y después **Generar loops**. Usar pista reemplaza el audio de entrada por el WAV separado y desactiva el filtro de batería para evitar un segundo filtrado. Exporta antes los favoritos del lote anterior.

La IA funciona con [HTDemucs convertido a ONNX por smank](https://huggingface.co/smank/htdemucs-onnx), basado en Demucs de Meta y la adaptación de Mixxx. El tiempo y el tono usan [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch) y [Signalsmith Linear](https://github.com/Signalsmith-Audio/linear). Sus licencias MIT acompañan al código y a la descarga.

## Instalación en FL Studio

1. Cierra el DAW y extrae el ZIP de la versión para Windows.
2. Copia las carpetas completas **LOOPS MAKER.vst3** y **LOOPS MAKER Instrument.vst3** en **C:\Program Files\Common Files\VST3**. Conserva la carpeta Contents.
3. En FL Studio, abre **Options → Manage plugins → Find installed plugins**. Elige el instrumento en el Channel Rack o el efecto en el Mixer.
4. Si el tempo no aparece, pulsa Play en el proyecto. Si la escucha se interrumpe por inactividad, revisa Smart disable en el wrapper.

LOOPS MAKER tiene un identificador distinto al de Sombra Loops. Ambas versiones pueden coexistir.

## Novedades de la versión 1.2

- **Tramo de origen**. Arrastra los extremos naranjas de la onda superior para elegir de dónde se extraen los cortes. Los tiempos se indican en minutos, segundos y décimas. Pulsa **Todo** para recuperar la canción completa. Cambiar la selección afecta al siguiente lote o a la siguiente alternativa. El análisis global de BPM y tonalidad no cambia.
- **Favorito**. La estrella protege la toma actual frente a **Rehacer uno**. Usa **Exportar favoritos** para guardar solo las marcadas. Las estrellas pertenecen al lote actual y se pierden al abrir otro archivo, generar un lote nuevo o cerrar el proyecto.
- **Rehacer uno**. Prueba otra variación en la posición seleccionada. Usa la región, semitonos, reducción de batería, reversa y cortes actuales. Conserva el tempo y la duración del lote. Desmarca la estrella para sustituir un favorito.
- **Arrastrar WAV al Playlist**. Arrastra desde el botón verde al Playlist de FL Studio. Cada intento crea un WAV permanente en la carpeta de Música de Windows, dentro de LOOPS MAKER/Playlist. Conserva esos archivos si el proyecto los usa. Si el host bloquea el arrastre, usa Exportar uno.

## Tu primer lote

![Vista inicial de LOOPS MAKER](docs/inicio.png)

Arrastra un archivo local o pulsa **Abrir audio**. Prueba WAV, MP3, FLAC, AIFF u OGG. Cuando termine el análisis, elige **Atlanta oscuro** y pulsa **Generar loops**. El preset usa ocho compases, veinte variaciones, −3 semitonos, reducción al 75 % y un 25 % de probabilidad de reversa por corte.

**Escuchar** reproduce en bucle y reemplaza la entrada del canal mientras suena. Pulsa de nuevo para pausar. Haz clic o arrastra sobre la onda para buscar un punto. Las flechas cambian de loop. **Stop** vuelve al inicio y devuelve el audio del canal.

**Exportar uno** guarda la selección. **Exportar todos** guarda el lote en una carpeta nueva. Los WAV son estéreo a 44,1 kHz y 24 bits. Arrástralos al Playlist. Exporta antes de regenerar, cargar otra canción o cerrar el proyecto. El lote completo solo se conserva en memoria. El instrumento guarda únicamente la toma activa y los ajustes.

## Qué hace cada control

| Control | Función |
| --- | --- |
| Origen estimado | BPM y tonalidad aproximados del archivo antes de modificar el tono. El análisis usa hasta 90 segundos de la zona central. |
| BPM del proyecto | Usa el último tempo recibido al pulsar Generar. Si cambia, regenera el lote. El indicador junto a la onda muestra el tempo del lote actual. |
| BPM manual | Desactiva el enlace al proyecto para seleccionar entre 40 y 240 BPM. |
| Compases | Duración de cada WAV en compases de 4/4. Prueba 4 para frases breves y 8 para desarrollos largos. |
| Loops | Cantidad de resultados. Empieza con 4 para probar rápidamente. |
| Semitonos | De −12 a +12. Cambia el tono independientemente del tiempo. |
| Reducir batería | Atenúa transitorios y graves. Al 0 % conserva la percusión de origen. Si la melodía pierde cuerpo, baja el valor. |
| Reversa | Probabilidad de reproducir cada corte al revés. Al 100 % invierte todos los cortes individualmente. |
| Variación | Cambia la selección de fragmentos y su orden sin cambiar el resto de parámetros. |
| Cortes / compás | Entre 1 y 4. Aumenta para obtener frases más entrecortadas. |

Pasa el ratón sobre los controles para ver la ayuda. Haz doble clic sobre el deslizador para recuperar el valor inicial. Los presets **Melodía limpia**, **Cortes rápidos** y **Textura inversa** ofrecen otros puntos de partida sin modificar el tempo seleccionado.

## Alcance del procesamiento

Se buscan ataques en distintas zonas del archivo. Los fragmentos se remuestrean, se filtran mediante una máscara espectral y se reorganizan con fundidos breves. El tempo de salida determina la duración y la rejilla de cortes en 4/4. No se corrige cada nota de una interpretación libre. La detección puede confundir tempo doble o medio y la reducción puede dejar percusión residual. El consumo de memoria crece con lotes largos a tempos bajos.

## Compilación y prueba

Usa Visual Studio con C++ para escritorio, CMake 3.24 o posterior y JUCE 9.0.4. Desde la raíz del repositorio, ajusta la ruta a JUCE.

~~~powershell
cmake -S . -B build -A x64 -DJUCE_DIR="C:/ruta/JUCE"
cmake --build build --config Release --target LoopsMaker_VST3 LoopsInstrument_VST3 CheckLoopsMaker CheckLoopsInstrument
~~~

Los paquetes se generan en Release/VST3 dentro de LoopsMaker_artefacts y LoopsInstrument_artefacts. Para reproducir la prueba, usa una carpeta de trabajo vacía con un MP3 propio de varios minutos llamado **test.mpeg** y ejecuta **build/Release/CheckLoopsMaker.exe** y **build/Release/CheckLoopsInstrument.exe** desde ella. Comprueba el bloqueo de favoritos y la regeneración individual. Con LOOPS_CHECK_AI=1 comprueba además la separación local. Genera capturas, un WAV de arrastre, dos favoritos y un lote de veinte WAV con tempo simulado de 137,5 BPM. La prueba no sustituye la comprobación en un DAW. No se distribuye el audio de prueba.

Desarrollo por **papielguapo**. Logo BigFruit de Image-Line, utilizado con permiso según el autor del proyecto. Proyecto independiente de Image-Line.
