# LOOPS MAKER

**papielguapo · Instrumento y efecto VST3 · Windows x64 · 3.5.0**

Arrastra una canción, escucha variaciones al tempo del proyecto y llévate solo las mejores al Playlist. El audio se procesa en tu equipo. Puedes generar hasta 32 loops de 1 a 8 compases sin añadir batería ni 808.

[Descargar para Windows x64](https://github.com/papielguapo/LOOPS-MAKER/releases/latest/download/LOOPS-MAKER-Windows-x64.zip) · [Instalación](#instalación-en-fl-studio) · [Pruebas](AUDITORIA.md)

![Crear con el selector de tonalidad de salida](docs/loops.png)

[Guía de instalación y envío de samples](LEEME.txt)

## Del audio al Playlist

![Pantalla inicial](docs/inicio.png)

1. **Crear** · Suelta el audio, escucha el original y ajusta los extremos verdes.
2. **Banco** · Pulsa **Crear y escuchar**. La primera toma suena automáticamente. Compara con los botones anterior y siguiente. Pulsa pausa para conservar el punto de escucha o stop para volver al inicio.
3. **Exportar** · Arrastra la onda grande al DAW. Para cambiar el ritmo de esa toma antes de exportar, entra en **Patrones**.

## Crear

1. Arrastra una canción. Pulsa **Escuchar original** para oír el tramo en bucle o haz clic en la onda superior para saltar a un punto. Arrastra los extremos verdes para elegir el inicio y el final. Si haces clic fuera del tramo puedes explorar el resto de la canción sin cambiar la selección. **Todo** recupera la canción completa.
2. Deja **Sin IA** para trabajar con la mezcla. El menú permite extraer **Melodía**, **Melodía + voz** o **Solo voz**. La separación se ejecuta al generar.
3. Elige compases, cantidad de loops y, si quieres, una **Tonalidad**. Pulsa **Crear y escuchar** o **Separar y escuchar** si has elegido IA. **Crear otro lote** reemplaza las tomas actuales. Arrastra el WAV al Playlist cuando encuentres algo que te guste.

**Melodía limpia** es el punto de partida en una instancia nueva. Mantiene el orden, con reversa, semitonos y reducción espectral a cero. Si ya tenías una sesión abierta, elige ese estilo para recuperar estos ajustes. Usa Tonalidad en Libre para mantener la tonalidad.

**Para conservar el fraseo**, marca dónde quieres empezar con el extremo verde izquierdo. Cuando acotas un tramo, la toma 01 empieza en ese punto, incluso al usar IA sobre la selección. Las otras tomas buscan entradas distintas dentro de la región, dando prioridad al sonido sostenido después de una pausa. Si quieres explorar alternativas cambia Variación o pulsa Rehacer uno.

El generador busca una frase continua. Los cortes contiguos se reproducen sin bajar el volumen entre ellos. El ajuste Cortes por compás determina el tamaño de las zonas que se pueden invertir con Reversa. Con Reversa a cero se mantiene el orden de las notas. Si el tramo es corto, repite bloques en la cuadrícula. Para conseguir más variedad, amplía la selección o reduce los compases. Un loop de 8 compases a 120 BPM ocupa 16 segundos. La duración al tempo de destino no garantiza que cada nota de una interpretación libre coincida con el metrónomo.

La preescucha conserva la posición cuando la interfaz está ocupada y suaviza las transiciones de transporte durante unos 3 ms. Esta transición solo afecta a la escucha.

## Patrones

### Del plugin al DAW

Arrastra la onda grande desde Crear, Banco o Patrones para sacar el loop completo. En Piano, arrastra desde el interior de un segmento o desde una tecla para sacar un WAV individual. Las marcas se arrastran para editar límites. En Teclado, las teclas exportan el corte seleccionado a distintas alturas. La onda sigue exportando el corte de origen con sus propios ajustes.

Exportar WAV por nota guarda las teclas activas en una carpeta nueva. Cada archivo incluye el número MIDI y la nota de disparo, por ejemplo 060_C5. Se aplican la reversa, los semitonos y el nivel del corte. Los archivos arrastrados permanecen en Música/LOOPS MAKER/Playlist y los cortes en su subcarpeta Slices. Mantén esos archivos donde están si tu DAW los referencia. Para cambiar de equipo, incluye los WAV al copiar el proyecto.

### Escucha y teclado MIDI

El engranaje permite elegir español o inglés. La preferencia se guarda por usuario.
El metrónomo marca los cuatro tiempos durante la escucha del loop y acentúa el primero. Se oye en la salida del plugin. Desactívalo antes de grabar esa salida en el DAW. Los WAV que exportas o arrastras desde el plugin siempre salen sin clic.

En Piano, elige Teclado en el menú Gate y pulsa un corte en la onda. La nota MIDI 60 reproduce ese corte a su velocidad base. Las demás notas cambian la velocidad y la altura. Puedes tocar acordes. Hay hasta doce voces simultáneas. En Gate, One Shot y Choke se mantienen los cortes independientes. Ambos VST3 aceptan notas y envían al host las pulsaciones del teclado virtual si el DAW tiene habilitadas las rutas. En FL Studio, usa Instrument en el Channel Rack para tocar desde el Piano Roll. La versión de efecto necesita enrutamiento MIDI.

Pulsa la tonalidad junto a Arrastrar WAV para editar solo esa toma. Semitonos permite de −12 a +12 desde el audio base. Mayor y Menor permiten elegir una tonalidad. Pasar a menor o mayor conserva la tónica y adapta los grados III, VI y VII entre mayor y menor natural. Es una aproximación espectral. Los acordes densos, la percusión y las voces pueden producir artefactos. Original en ese menú deshace el ajuste de tono. El selector superior de generación sigue usando la escala relativa para cambios de modo.

![Teclado cromático](docs/teclado.png)

![English interface](docs/english.png)

### Casillas y sugerencias

![Ocho compases, cuatro sugerencias y un dado](docs/patrones.png)

Pulsa **Patrones** sobre la onda. Cada columna indica una posición en el loop. Elige una letra en cada columna para reproducir los bloques en ese orden. En cuatro compases cada letra dura un compás. En ocho se habilitan ocho casillas independientes de A a H, una por compás. Las etiquetas sobre la onda muestran la posición y la letra de origen. El número iluminado sigue la reproducción. En otras longitudes cada posición ocupa una cuarta parte del loop.

- **A B C D** conserva el orden. **A B A C** vuelve al inicio antes de cerrar. **A A B D** repite el motivo y mantiene el final.
- Con cuatro letras hay 256 secuencias posibles. Con el modo 3 → 4 activo en el lote se ofrecen tres letras de origen y cuatro posiciones. Puedes repetirlas libremente en 81 secuencias y probar las sugerencias de estiramiento. El menú 3 → 4 de Crear conserva los 54 patrones que utilizan las tres partes.
- Las cuatro sugerencias iniciales valoran las notas compartidas, los cambios de energía y el enlace entre el final y el inicio. La puntuación orienta la escucha. Prueba otras casillas si la canción tiene cambios de tempo o armonía compleja.
- El dado **Otras cuatro** renueva las propuestas y mantiene la reproducción actual. Pulsa una propuesta para aplicarla. En ocho compases las sugerencias iniciales conservan parejas de compases. El dado explora letras independientes. Prueba **A B C D A B G H** para volver al inicio y conservar el final.
- **Original** recupera el audio de partida de la toma mientras esté en el lote. Al cambiar de patrón se usa la fuente de partida. Para conservar una edición, arrastra el WAV o guárdala en Banco → Mis guardados. Las copias anteriores del banco permanecen intactas. Al reabrir una toma guardada vuelves a trabajar con el WAV resultante.

## Elegir una frase

El análisis busca entradas después de una respiración, notas que se sostienen y finales que enlazan bien con el principio. Da menos prioridad a regiones solapadas en las primeras posiciones. Con todo el tema seleccionado y Stretch al 100 %, permite un ajuste global cercano al número entero de compases del tempo estimado. Los ataques internos mantienen su distancia relativa. Una selección manual desactiva ese ajuste.

Durante la escucha, cambia de toma con las flechas para comparar desde el mismo punto. La compensación de volumen usa el nivel medio y un límite de pico. Solo afecta a la preescucha.

Marca una toma con ★ y pulsa **Más como este** para buscar una nueva frase con notas y dinámica parecidas dentro de la fuente del lote. La añade al final si hay espacio y encuentra otro inicio. Funciona con lotes analizados de menos de 32 tomas. Una región muy breve puede no ofrecer otra frase.

## Jugar con seis u ocho compases

![Seis compases editables](docs/seis.png)

En **Crear**, elige 6. Una vez en **Banco**, pulsa **Patrones** sobre la onda. Las letras A–F corresponden a los seis compases de esa toma. Cambia las letras a tu gusto. Al pulsar **8 compases**, el editor propone alargar A y D. La duración cambia solo en esa toma. Cada casilla ocupa un compás.

![Dos compases estirados para obtener ocho de salida](docs/ocho.png)

- **A · Estirar** mantiene A durante dos compases sin volver a atacarlo. La raya de las sugerencias significa Estirar. Puedes encadenarlo para alargar más.
- **A · A** reproduce el primer compás dos veces. Puedes combinar las dos técnicas. Prueba **A · Estirar · B · C · D · D · E · F**.
- **Otras cuatro** renueva las propuestas. Elige una para escucharla. **Original** devuelve la toma a su orden y duración iniciales. **6 compases** acorta el arreglo actual, quitando antes las prolongaciones o las repeticiones contiguas.
- Si generaste ocho compases desde el principio, elige entre A–H o Estirar a partir de la segunda casilla. Los botones 6 y 8 aparecen en las tomas de seis compases.

## Pasar de tres compases a cuatro

![Selector 3 a 4 en Crear](docs/ritmo.png)

1. En Crear, marca tres compases con los extremos verdes y ajusta **Compases** a **3**. El panel derecho ofrece **Mantener 3**, **Estirar** y **Repetir**. Elige A, B o C. La anchura de las casillas representa cuánto dura cada parte. **Más órdenes** abre las 54 variantes.
2. Los compases de origen se llaman A, B y C. Elige cuál quieres alargar o repetir y en qué orden. Pulsa **Crear y escuchar**. Para empezar prueba con una sola toma.
3. **A×2 B C** ocupa dos compases con A estirado y uno con cada parte restante. **A A B C** vuelve a disparar el primer compás. **A B A C** intercala la repetición. El tempo de salida determina la duración de los cuatro compases en 4/4. Para conservar el tono elige Tonalidad en Libre y cero semitonos.

![Repetir el bloque A](docs/repetir.png)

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

**Para cambiar una toma del lote**, púlsala en Banco y abre el menú de tonalidad junto a Arrastrar WAV. Elige semitonos, otra tonalidad o la conversión aproximada del modo. Conserva el ritmo, los cortes y las demás tomas. Cada cambio parte del mismo audio para evitar degradación. Original revierte la transposición durante el lote. El WAV exportado y el arrastre usan la versión que escuchas. Si ya era favorita, guarda otra copia en Mis guardados para conservar el cambio.

**Tonalidad** ofrece 12 tonalidades mayores y 12 menores. En **Libre** se aplica el control Semitonos. Si eliges una escala, el plugin estima la tonalidad de cada loop una vez montados los cortes y la transpone con el menor desplazamiento posible al generar o rehacer. Mantiene el tempo y la duración. Las tomas existentes y el proyecto del DAW no cambian.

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

Auto e Iguales reinician las ediciones. Cada loop mantiene sus marcas mientras está en el lote. Ambas versiones guardan el audio renderizado y los cortes del lote dentro del estado del plugin. Rehacer una toma reinicia sus cortes. La edición del mapa MIDI no modifica el WAV del loop completo. Para capturar tu interpretación, grábala o renderízala en el DAW.

## Guardar el proyecto

Los dos VST3 incluyen las tomas del lote en el estado que recibe el DAW, con las estrellas, los descartes, la selección, el tempo y las marcas MIDI. Un lote de 20 tomas de ocho compases a 137,5 BPM ocupa unos 98,5 MB antes de que el DAW lo empaquete. Los arreglos de seis y ocho compases pueden añadir el audio de partida. Guarda una copia de los WAV importantes si tu DAW limita el tamaño del estado. Los proyectos anteriores siguen teniendo solo los datos que guardó su versión.

El proyecto conserva el resultado sonoro. No guarda la canción completa, el análisis de la fuente ni todo el historial de ediciones. Conserva el original para generar otras tomas. Al abrir audio se sustituye el lote. Para compartir un proyecto recoge también los WAV que hayas arrastrado al Playlist.

## Mis guardados

![Banco de tomas y presets](docs/banco.png)

★ guarda una copia WAV y su mapa de cortes .lmk en Música/LOOPS MAKER/Favoritos. Si editas después, usa **Guardar WAV + cortes** para guardar la nueva versión. Guarda las tomas importantes antes de generar otro lote o pulsar Abrir toma, que sustituye el lote. El instrumento guarda la versión activa de la toma seleccionada en el proyecto, sin el historial A/B. Conserva los archivos de Favoritos y Playlist que use el DAW.

**Tiempo y tono.** Stretch va del 50 al 200 %. Al 150 % se estira una porción más corta del original, manteniendo el tono y la duración final del lote. Semitonos controla la transposición por separado. Vuelve a generar para escuchar los cambios. La tonalidad junto a los favoritos es una estimación del loop ya procesado. Los WAV exportados incluyen esa estimación en el nombre. Teclado reproduce un mismo corte a diferentes alturas. Los demás modos asignan cortes a notas.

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
