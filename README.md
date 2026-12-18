# LOOPS MAKER

**papielguapo · VST3 de efecto · Windows x64 · v1.2.0**

Convierte una canción en hasta 32 loops de 1 a 8 compases. Escucha las variaciones sobre la forma de onda y exporta tus favoritas al tempo del proyecto. Todo se procesa en tu equipo, sin conexión. El plugin no añade batería ni 808.

[Descargar LOOPS MAKER para Windows](https://github.com/papielguapo/LOOPS-MAKER/releases/latest/download/LOOPS-MAKER-Windows-x64.zip)

![Reproductor con veinte loops y forma de onda](docs/loops.png)

## Instalación en FL Studio

1. Cierra el DAW y extrae el ZIP de la versión para Windows.
2. Copia la carpeta completa **LOOPS MAKER.vst3** en **C:\Program Files\Common Files\VST3**. Conserva la carpeta Contents.
3. En FL Studio, abre **Options → Manage plugins → Find installed plugins**. Añade LOOPS MAKER a un slot de efectos del Mixer, preferiblemente en un canal vacío.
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

**Exportar uno** guarda la selección. **Exportar todos** guarda el lote en una carpeta nueva. Los WAV son estéreo a 44,1 kHz y 24 bits. Arrástralos al Playlist. Exporta antes de regenerar, cargar otra canción o cerrar el proyecto. El proyecto recuerda los parámetros y la ruta del original, pero los loops solo se conservan en memoria.

## Qué hace cada control

| Control | Función |
| --- | --- |
| Origen estimado | BPM y tonalidad aproximados del archivo antes de modificar el tono. El análisis usa hasta 90 segundos de la zona central. |
| BPM del proyecto | Usa el último tempo recibido al pulsar Generar. Si cambia, regenera el lote. El indicador junto a la onda muestra el tempo del lote actual. |
| BPM manual | Desactiva el enlace al proyecto para seleccionar entre 40 y 240 BPM. |
| Compases | Duración de cada WAV en compases de 4/4. Prueba 4 para frases breves y 8 para desarrollos largos. |
| Loops | Cantidad de resultados. Empieza con 4 para probar rápidamente. |
| Semitonos | De −12 a +12. El remuestreo cambia el tono y la velocidad interna. |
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
cmake --build build --config Release --target LoopsMaker_VST3 Check
~~~

El paquete queda en **build/LoopsMaker_artefacts/Release/VST3**. Para reproducir la prueba, usa una carpeta de trabajo vacía con un MP3 propio de varios minutos llamado **test.mpeg** y ejecuta **build/Release/Check.exe** desde ella. Comprueba el bloqueo de favoritos y la regeneración individual. Genera dos capturas, un WAV de arrastre, dos favoritos y un lote de veinte WAV con tempo simulado de 137,5 BPM. La prueba no sustituye la comprobación en un DAW. No se distribuye el audio de prueba.

Desarrollo por **papielguapo**. Logo BigFruit de Image-Line, utilizado con permiso según el autor del proyecto. Proyecto independiente de Image-Line.
