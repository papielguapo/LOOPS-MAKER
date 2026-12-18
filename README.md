# LOOPS MAKER

**papielguapo · Instrumento y efecto VST3 · Windows x64 · 3.3.0**

Arrastra una canción, escucha variaciones al tempo del proyecto y llévate solo las mejores al Playlist. El audio se procesa en tu equipo. Puedes generar hasta 32 loops de 1 a 8 compases sin añadir batería ni 808.

[Descargar para Windows x64](https://github.com/papielguapo/LOOPS-MAKER/releases/latest/download/LOOPS-MAKER-Windows-x64.zip) · [Instalación](#instalación-en-fl-studio) · [Pruebas](AUDITORIA.md)

![Crear con el selector de tonalidad de salida](docs/loops.png)

[Guía de instalación y envío de samples](LEEME.txt)

## Crear

1. Arrastra una canción. Pulsa **Escuchar original** para oír el tramo en bucle o haz clic en la onda superior para saltar a un punto. Arrastra los extremos verdes para elegir el inicio y el final. Si haces clic fuera del tramo puedes explorar el resto de la canción sin cambiar la selección. **Todo** recupera la canción completa.
2. Deja **Sin IA** para trabajar con la mezcla. El menú permite extraer **Melodía**, **Melodía + voz** o **Solo voz**. La separación se ejecuta al generar.
3. Elige compases, cantidad de loops y, si quieres, una **Key de salida**. Pulsa **Sacar loops** y después **Escuchar**. Las flechas cambian de toma. Arrastra el WAV al Playlist cuando encuentres algo que te guste.

**Melodía limpia** es el punto de partida en una instancia nueva. Mantiene el orden, con reversa, semitonos y reducción espectral a cero. Si ya tenías una sesión abierta, elige ese estilo para recuperar estos ajustes. Usa Key de salida en Libre para mantener la tonalidad.

**Para conservar el fraseo**, marca dónde quieres empezar con el extremo verde izquierdo. Cuando acotas un tramo, la toma 01 empieza en ese punto, incluso al usar IA sobre la selección. Las otras tomas buscan entradas distintas dentro de la región, dando prioridad al sonido sostenido después de una pausa. Si quieres explorar alternativas cambia Variación o pulsa Rehacer uno.

El generador busca una frase continua. Los cortes contiguos se reproducen sin bajar el volumen entre ellos. El ajuste Cortes por compás determina el tamaño de las zonas que se pueden invertir con Reversa. Con Reversa a cero se mantiene el orden de las notas. Si el tramo es corto, repite bloques en la cuadrícula. Para conseguir más variedad, amplía la selección o reduce los compases. Un loop de 8 compases a 120 BPM ocupa 16 segundos. La duración al tempo de destino no garantiza que cada nota de una interpretación libre coincida con el metrónomo.

La preescucha conserva la posición cuando la interfaz está ocupada y suaviza las transiciones de transporte durante unos 3 ms. Esta transición solo afecta a la escucha.

## Pasar de tres compases a cuatro

![Selector 3 a 4 en Crear](docs/ritmo.png)

1. En Crear, marca tres compases con los extremos verdes y ajusta **Compases** a **3**. El menú **3 → 4** aparece junto a Estructura.
2. Los compases de origen se llaman A, B y C. Elige cuál quieres alargar o repetir y en qué orden. Pulsa **Sacar loops**. Para empezar prueba con una sola toma.
3. **A×2 B C** ocupa dos compases con A estirado y uno con cada parte restante. **A A B C** vuelve a disparar el primer compás. **A B A C** intercala la repetición. El tempo de salida determina la duración de los cuatro compases en 4/4. Para conservar el tono elige Key libre y cero semitonos.

Hay 18 patrones de estiramiento y 36 de repetición. Cada uno incluye las tres partes. El menú también permite **Mantener 3 compases**. Los proyectos anteriores conservan la duración que tenían. El patrón se guarda en el proyecto y en los presets personales. Rehacer uno conserva la estructura del lote.

Para la toma 01, una selección manual de entre 1 y 18 segundos se interpreta como los tres compases completos, repartidos en tercios iguales. Marca con cuidado los límites para que cada corte caiga a tiempo. En regiones más largas el motor usa el BPM estimado del original para buscar tres compases. Una estimación equivocada o un tempo variable pueden desplazar las divisiones.

## Banco

![Banco con favoritas y papelera](docs/lote.png)

Pulsa el número para escuchar. La estrella guarda y protege. La cruz aparta una toma y el signo + de la papelera la recupera. **Rehacer uno** sustituye solo la toma seleccionada y reinicia sus cortes. Siempre queda una toma activa.

Filtra por **Favoritas** para comparar con **Siguiente favorita**. Arrastra una tarjeta individual o usa **Arrastrar favoritos al DAW**. Si el host rechaza varios archivos, usa **Exportar favoritos**. Exportar activas omite la papelera.

## Qué cambia cada estilo

| Estilo | Tono | Reversa por corte | Cortes por compás | Resultado |
| --- | ---: | ---: | ---: | --- |
| Atlanta oscuro | −3 | 0 % | 1 | Frase más grave, sin inversiones y con reducción espectral al 35 % |
| Melodía limpia | 0 | 0 % | 1 | Conserva el tono y la dirección |
| Cortes rápidos | −2 | 10 % | 4 | Frases breves para crear movimiento |
| Textura inversa | −5 | 100 % | 2 | Cada mitad de compás se escucha al revés |

Los estilos conservan el número de loops y los compases. Reinician Stretch al 100 % y ajustan también la variación y la reducción espectral. Esta última se desactiva al usar una melodía separada para no filtrarla dos veces. Edita los controles en Crear. Encontrarás Stretch y los presets personales en Banco → Mis guardados.

## BPM y Key

**Sync** toma el BPM del proyecto al generar. Si no llega el tempo, pulsa Play. Desactiva Sync y haz doble clic en BPM para introducir un valor de 40 a 240.

**Para cambiar una toma del lote**, púlsala en Banco y abre el menú de tonalidad junto a Arrastrar WAV. Elige otra nota dentro del mismo modo mayor o menor. Conserva el ritmo, los cortes y las demás tomas. Cada cambio parte del mismo audio para evitar degradación. Original revierte la transposición durante el lote. El WAV exportado y el arrastre usan la versión que escuchas. Si ya era favorita, guarda otra copia en Mis guardados para conservar el cambio.

**Key de salida** ofrece 12 tonalidades mayores y 12 menores. En **Libre** se aplica el control Semitonos. Si eliges una escala, el plugin estima la tonalidad de cada loop una vez montados los cortes y la transpone con el menor desplazamiento posible al generar o rehacer. Mantiene el tempo y la duración. Las tomas existentes y el proyecto del DAW no cambian.

Si los modos difieren, usa la relativa que comparte las mismas notas. Por ejemplo, si pides La menor para una frase en Do mayor, conserva Do mayor. No reescribe acordes. La etiqueta de cada toma muestra la tonalidad estimada con la transposición aplicada. La detección puede fallar en voces aisladas o audio ambiguo. Si no detecta tono, conserva el original. Al abrir proyectos anteriores la antigua referencia pasa a Libre para evitar transposiciones accidentales.

![Instrumento con piano de chops](docs/instrument.png)

## Piano

Abre **LOOPS MAKER Instrument** en el Channel Rack para tocar por MIDI. El efecto **LOOPS MAKER** se carga en el Mixer y deja pasar la entrada estéreo cuando no escuchas un loop. El piano con ratón funciona en ambos.

Las notas iniciales van de 60 a 71. Ajusta la sensibilidad antes de Auto. Puedes asignar una nota MIDI, invertir el corte, ajustar su nivel y cambiar su tono mediante velocidad de reproducción. Gate responde a la duración de la tecla, One Shot deja terminar el corte y Choke corta la nota anterior. Usa la rueda o los botones de zoom para afinar los límites. MIDI exporta una secuencia de los cortes activos en orden, no una interpretación grabada.

Las 12 zonas sobre la onda muestran la tecla que dispara cada corte y su número MIDI. Aquí C5 identifica la nota 60. Una etiqueta indica el disparador del sample, no su afinación. La tonalidad estimada del loop completo aparece junto a los favoritos.

| Gesto o botón | Resultado |
| --- | --- |
| Mantener pulsada una zona o tecla | Escucha esa porción del loop. Se iluminan tecla y zona juntas. |
| Arrastrar una línea vertical | Mueve el límite entre dos cortes sin cambiar los vecinos. |
| Doble clic o clic derecho en una línea | Une las dos zonas. Las siguientes se reasignan a teclas consecutivas. |
| Doble clic o clic derecho dentro de una zona | Divide el corte si quedan teclas libres y hay suficiente espacio. Máximo 12. |
| Clic derecho sobre una tecla | Silencia o reactiva esa nota sin cambiar las demás posiciones. |
| Auto | Busca un ataque cerca de cada división de la cuadrícula. Recupera 12 zonas y activa las teclas. |
| Iguales | Reparte el audio en 12 partes iguales y reactiva las notas. |
| Deshacer | Alterna entre el último ajuste y el anterior de la toma actual. |

Auto e Iguales reinician las ediciones. Cada loop mantiene sus marcas mientras está en el lote. Al guardar un proyecto con el instrumento, solo se conserva el audio y el mapa de la toma seleccionada. Rehacer una toma reinicia sus cortes. La edición del mapa MIDI no modifica el WAV del loop completo. Para capturar tu interpretación, grábala o renderízala en el DAW.

## Mis guardados

![Banco de tomas y presets](docs/banco.png)

★ guarda una copia WAV y su mapa de cortes .lmk en Música/LOOPS MAKER/Favoritos. Si editas después, usa **Guardar WAV + cortes** para guardar la nueva versión. Guarda las tomas importantes antes de generar otro lote o pulsar Abrir toma, que sustituye el lote. El instrumento guarda la versión activa de la toma seleccionada en el proyecto, sin el historial A/B. Conserva los archivos de Favoritos y Playlist que use el DAW.

**Tiempo y tono.** Stretch va del 50 al 200 %. Al 150 % se estira una porción más corta del original, manteniendo el tono y la duración final del lote. Semitonos controla la transposición por separado. Vuelve a generar para escuchar los cambios. La tonalidad junto a los favoritos es una estimación del loop ya procesado. Los WAV exportados incluyen esa estimación en el nombre. Las notas del piano disparan cortes, no transponen a esas notas.

**Biblioteca.** Escribe un nombre y pulsa Guardar. Mis presets recupera los ocho ajustes, Stretch y el enlace al tempo. Se crean archivos XML en %APPDATA%/papielguapo/LOOPS MAKER/Presets. Los presets no contienen audio. Si repites un nombre se guarda otra copia.

La escucha del original usa una copia estéreo de hasta 64 MiB. En archivos largos puede bajar la resolución de escucha. La generación usa el archivo de origen o la separación de IA.

## IA opcional

Si actualizas desde una versión anterior con IA, sustituye melodies.py en %LOCALAPPDATA%/papielguapo/LoopsMaker por el del ZIP para habilitar las tres salidas.

 Para activar esta función en un equipo nuevo instala Python 3.13 x64 con el lanzador py. Desde PowerShell ejecuta el script Instalar-IA.ps1 incluido junto a melodies.py. Descarga HTDemucs (304 MB) y las dependencias en %LOCALAPPDATA%/papielguapo/LoopsMaker. Verifica el SHA-256 del modelo. Los VST3 funcionan sin instalar este módulo para todas las demás tareas.

El modelo calcula cuatro pistas y ofrece tres salidas. Solo voz utiliza la pista vocal aislada. Melodía utiliza la pista instrumental residual, sola o con voz. No se suman los canales de bajo ni de batería. La separación puede dejar filtraciones, acordes y otros instrumentos. No garantiza una melodía solista. La calidad depende de la mezcla. El audio se procesa localmente en CPU y un archivo largo puede tardar varios minutos. Si falla la lectura, prueba con un WAV.

La IA funciona con [HTDemucs convertido a ONNX por smank](https://huggingface.co/smank/htdemucs-onnx), basado en Demucs de Meta y la adaptación de Mixxx. El tiempo y el tono usan [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch) y [Signalsmith Linear](https://github.com/Signalsmith-Audio/linear). Sus licencias MIT acompañan al código y a la descarga.

## Instalación en FL Studio

En Windows x64 se necesita el [runtime de Microsoft Visual C++ v14 x64](https://learn.microsoft.com/es-es/cpp/windows/latest-supported-vc-redist?view=msvc-170). Si compartes el WAV exportado, quien lo reciba solo necesita un reproductor o un editor de audio.

1. Cierra el DAW y extrae el ZIP de la versión para Windows.
2. Copia las carpetas completas **LOOPS MAKER.vst3** y **LOOPS MAKER Instrument.vst3** en **C:\Program Files\Common Files\VST3**. Conserva la carpeta Contents.
3. En FL Studio, abre **Options → Manage plugins → Find installed plugins**. Elige el instrumento en el Channel Rack o el efecto en el Mixer.
4. Si el tempo no aparece, pulsa Play en el proyecto. Si la escucha se interrumpe por inactividad, revisa Smart disable en el wrapper.

## Compilación y prueba

Usa Visual Studio con C++ para escritorio, CMake 3.24 o posterior y JUCE 9.0.4. Desde la raíz del repositorio, ajusta la ruta a JUCE.

~~~powershell
cmake -S . -B build -A x64 -DJUCE_DIR="C:/ruta/JUCE"
cmake --build build --config Release --target LoopsMaker_VST3 LoopsInstrument_VST3 CheckLoopsMaker CheckLoopsInstrument
~~~

Los paquetes se generan en Release/VST3 dentro de LoopsMaker_artefacts y LoopsInstrument_artefacts. Para reproducir la prueba, usa una carpeta de trabajo vacía con un MP3 propio de varios minutos llamado **test.mpeg** y ejecuta **build/Release/CheckLoopsMaker.exe** y **build/Release/CheckLoopsInstrument.exe** desde ella. Comprueba el bloqueo de favoritos y la regeneración individual. Con LOOPS_CHECK_AI=1 comprueba además la separación local. Prueba además cancelar un lote y editar el mapa de cortes. Genera capturas, un WAV de arrastre, dos favoritos y un lote de veinte WAV con tempo simulado de 137,5 BPM. La prueba no sustituye la comprobación en un DAW. No se distribuye el audio de prueba.

Desarrollo por **papielguapo**. Proyecto independiente de Image-Line.
