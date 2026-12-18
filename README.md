# LOOPS MAKER

**papielguapo · Instrumento y efecto VST3 · Windows x64 · 3.0.0**

Arrastra una canción, escucha variaciones al tempo del proyecto y llévate solo las mejores al Playlist. El audio se procesa en tu equipo. Puedes generar hasta 32 loops de 1 a 8 compases sin añadir batería ni 808.

[Descargar para Windows x64](https://github.com/papielguapo/LOOPS-MAKER/releases/latest/download/LOOPS-MAKER-Windows-x64.zip) · [Instalación](#instalación-en-fl-studio) · [Pruebas](AUDITORIA.md)

![Lote con dos favoritas protegidas y tres tomas en la papelera](docs/lote.png)

## Prueba rápida con 20 loops

1. **Crear** · Abre un tema y arrastra los extremos verdes para acotar un fragmento de 20 a 30 segundos. Si usas Sync, pulsa Play en el DAW para enviar el tempo.
2. **Elige el sonido** · Prueba Melodía sola, Atlanta oscuro, 4 compases y 20 loops. Con voz conserva también la pista vocal. Sin IA usa la mezcla original, que puede incluir bajo y batería.
3. **Separar y sacar loops** · Si la separación ya está lista, pulsa Sacar loops. A partir de cuatro tomas, se abre Lote automáticamente.
4. **Escucha y decide** · Pulsa el número para escuchar, ★ para guardar y × para apartar. Escuchar siguiente avanza sin regenerar. Rehacer uno cambia solo la toma seleccionada y reinicia sus cortes. Mantiene el tempo y la duración del lote.
5. **Favoritas** · Recorre tu selección con Siguiente favorita. Arrastra una tarjeta individual o usa Arrastrar favoritos al DAW. Si el host rechaza varios archivos, usa Exportar favoritos.

La estrella protege frente a descartar y rehacer. Quitarla desprotege el loop y conserva la copia guardada en disco. La Papelera permite recuperar una toma con + o restaurar todas mientras sigas en el lote. Siempre queda una activa. Exportar activas omite la papelera.

**Afinidad** orienta la primera escucha. El algoritmo analiza continuidad, ataques, energía, contenido tonal y el empalme entre final e inicio. También intenta evitar tomas muy parecidas. La cifra no mide el gusto musical ni determina un orden estricto.

![Selección de origen y estilo](docs/loops.png)

## Qué cambia cada estilo

| Estilo | Tono | Reversa por corte | Cortes por compás | Resultado |
| --- | ---: | ---: | ---: | --- |
| Atlanta oscuro | −3 | 25 % | 1 | Frase más grave, con inversiones ocasionales |
| Melodía limpia | 0 | 0 % | 1 | Conserva el tono y la dirección |
| Cortes rápidos | −2 | 10 % | 4 | Frases breves para crear movimiento |
| Textura inversa | −5 | 100 % | 2 | Cada mitad de compás se escucha al revés |

Los estilos conservan el número de loops y los compases. Reinician Stretch al 100 % y ajustan también la variación y la reducción espectral. Esta última se desactiva al usar una melodía separada para no filtrarla dos veces. **Ajustes** permite editar cada valor. En Banco encontrarás Stretch y los presets.

## BPM y Key

Con **Sync** activo el plugin sigue el último BPM que recibe del proyecto al generar. Si no llega el tempo, pulsa Play. Desactiva Sync y haz doble clic en BPM para introducir un valor de 40 a 240 con dos decimales. Haz doble clic en **Key / Referencia** y escribe Am, F# menor, Db mayor o un guion para borrar. Es una referencia local guardada en el proyecto. No se modifica la tonalidad global, el tempo de FL Studio ni el tono del sample al escribir una referencia. La tonalidad junto a los favoritos es una estimación del audio de cada loop.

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

## FX

![Efectos de la toma](docs/rack.png)

Half Time mezcla la primera mitad a media velocidad. Vinilo, Cinta y Wow colorean el sonido. Reverb añade espacio, Delay repite a 3/16, Filtro modifica el timbre y Estéreo ajusta la amplitud espacial. Pulsa **Aplicar FX** y compara con **Original**. Para neutralizar los controles pulsa **A cero** y aplica de nuevo. El WAV usa la versión activa.

## Banco

![Banco de tomas y presets](docs/banco.png)

★ guarda una copia WAV y su mapa de cortes .lmk en Música/LOOPS MAKER/Favoritos. Si editas después, usa **Guardar WAV + cortes** para guardar la nueva versión. Guarda las tomas importantes antes de generar otro lote o pulsar Abrir toma, que sustituye el lote. El instrumento guarda la versión activa de la toma seleccionada en el proyecto, sin el historial A/B. Conserva los archivos de Favoritos y Playlist que use el DAW.

**Tiempo y tono.** Stretch va del 50 al 200 %. Al 150 % se estira una porción más corta del original, manteniendo el tono y la duración final del lote. Semitonos controla la transposición por separado. Vuelve a generar para escuchar los cambios. La tonalidad junto a los favoritos es una estimación del loop ya procesado. Los WAV exportados incluyen esa estimación en el nombre. Las notas del piano disparan cortes, no transponen a esas notas.

**Biblioteca.** Escribe un nombre y pulsa Guardar. Mis presets recupera los ocho ajustes, Stretch y el enlace al tempo. Se crean archivos XML en %APPDATA%/papielguapo/LOOPS MAKER/Presets. Los presets no contienen audio. Si repites un nombre se guarda otra copia.

**Separación local.** Para activar esta función en un equipo nuevo instala Python 3.13 x64 con el lanzador py. Desde PowerShell ejecuta el script Instalar-IA.ps1 incluido junto a melodies.py. Descarga HTDemucs (304 MB) y las dependencias en %LOCALAPPDATA%/papielguapo/LoopsMaker. Verifica el SHA-256 del modelo. Los VST3 funcionan sin instalar este módulo para todas las demás tareas.

El modelo calcula cuatro pistas y compone solo dos salidas. Se utiliza la pista instrumental residual del modelo, sola o con voz. No se suman los canales de bajo ni de batería. La separación puede dejar filtraciones, acordes y otros instrumentos. No garantiza una melodía solista. La calidad depende de la mezcla. El audio se procesa localmente en CPU y un archivo largo puede tardar varios minutos. Si falla la lectura, prueba con un WAV.

La IA funciona con [HTDemucs convertido a ONNX por smank](https://huggingface.co/smank/htdemucs-onnx), basado en Demucs de Meta y la adaptación de Mixxx. El tiempo y el tono usan [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch) y [Signalsmith Linear](https://github.com/Signalsmith-Audio/linear). Sus licencias MIT acompañan al código y a la descarga.

## Instalación en FL Studio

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
