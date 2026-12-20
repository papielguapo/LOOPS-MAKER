# Pruebas de LOOPS MAKER 3.9.0

Pruebas locales en Windows x64, compilación Release, con los procesadores y editores de instrumento y efecto en ejecutables independientes.

### Modo Productor en 3.9

- Comparamos seis tomas normales y seis de Atlanta oscuro por versión con ocho compases a 137,50 BPM, sin separación. En cada pareja de lotes cuatro entradas de Atlanta quedaron a más de un segundo de cualquier inicio normal. Otras dos coincidieron con menos de un milisegundo de diferencia.
- La puntuación media interna para Atlanta pasó de 58,33 a 60,65 en efecto y a 61,21 en instrumento. La métrica participa en la selección y no mide la preferencia del oyente.
- Comprobamos la restauración del perfil e indicadores, la detección de silencio, la respuesta a tonos de 65 y 880 Hz y resultados finitos en los cuatro perfiles.
- Pedalboard cargó los dos VST3. Se probó el paso de audio en efecto y la reproducción de las notas MIDI 60, 64, 67 y 71 al recuperar estados anteriores y actuales.

### Regresiones cubiertas en 3.8

- Copia editada con 16 compases. Guardar y abrir el estado, intercambiar bloques y deshacer devuelve el hash del audio de la copia.
- Afinar tres semitonos, preescuchar con Mayús y aplicar el mismo orden. Se comparan los hashes de los búferes de audio antes de la ganancia de escucha. También se comprueba la recuperación del cursor y dos operaciones de deshacer seguidas de una de rehacer.
- Cambio de 137,50 a 150 BPM. Se comprueba que la toma de 16 compases y el último marcador midan 1 128 960 muestras a 44,1 kHz.
- Historial sin permiso de escritura simulado mediante una ruta de archivo en lugar de una carpeta. Se intenta un segundo cambio a 130 BPM y se verifica que el tempo se mantenga en 150.
- Transporte JUCE simulado con bloques de 512 muestras a 48 kHz. Una selección en 3,95 pulsos espera durante el bloque de 3,98 y cambia en 4,005, compensando la posición dentro del compás. El cambio está limitado a la resolución de un bloque de audio.
- La primera prueba de efectos reveló sugerencias duplicadas al reiniciar la base. Se corrigió la conservación de los datos de frase y se repitió la prueba de órdenes y restauración.
- Los WAV de ejemplo de ocho y dieciséis compases tienen 615 796 y 1 231 593 muestras por canal. No se encontraron valores no finitos ni diferencias entre la primera y la última muestra de estos ejemplos.

### Pruebas generales

- Prueba de 24 transformaciones sobre un segundo de audio. Combinación de un segundo archivo, creación de variantes y secciones, nueva secuencia MIDI y perfil local. En el efecto se verificaron 12 cortes y un WAV estéreo flotante de 1 231 593 muestras por canal a 44,1 kHz. Carga de estados de 3.7 y 3.8 con Pedalboard y notas MIDI 60, 64, 67 y 71.
- Studio. Edición de un compás en una copia, comparación del hash de origen y verificación muestra a muestra del primer bloque fijado. Búsqueda de zonas, estimación de armonía, exportación de acordes MIDI y WAV flotante, escritura de historial en directorio de prueba.
- Composición de 1 a 8 compases de origen. Prueba de codificación y lectura en ambas modalidades para cada salida disponible. Render de 8 a 16 a 137,50 BPM, estado con candados, recuperación de la base y comparación del hash tras reconstruir el arreglo.
- Prueba de variaciones con el primer bloque fijado y con todas las posiciones bloqueadas.
- Comprobación de las 256 secuencias, cambio sincronizado de toma, reordenación de bloques y restauración del audio base. Comprobación de una sugerencia de 3 → 4 y de la protección de la favorita al buscar otra frase.
- Prueba de 54 patrones con tres frecuencias de referencia, comprobación del orden y de la altura por compás. Conversión de tres a cuatro compases en ambos modos con un lote de prueba a 137,50 BPM.
- Reproducción a 48 kHz con bloques de 512 muestras mientras otro hilo retiene el bloqueo de la interfaz durante 32 bloques seguidos. Comparación de las 16 384 muestras del canal izquierdo con la interpolación de referencia y verificación del cursor al recuperar el acceso. Comprobación de continuidad al saltar y pausar.
- Señal de 440 Hz durante tres compases con doce cortes consecutivos. Comparación de la onda interior con la señal de referencia y comprobación de ocho repeticiones de un compás en una selección corta. Verificación del inicio de la primera toma frente a la posición elegida a mano.
- Escucha del original antes de generar, salto de posición y repetición al llegar al final de la región.
- Transposición de una señal de 440 Hz a Si con duración constante. Verificación de las escalas calculadas para veinte tomas y cambio de una sola toma con recuperación del audio original.
- Generación de veinte tomas con tempo simulado de 137,50 BPM, cancelación y estimación de tonalidad. Prueba de independencia de tono con Stretch al 75 % y 150 %.
- Separación local instrumental, con voz y de voz aislada en el instrumento, preescucha y generación. Efecto probado sin IA.
- Edición automática, unión, división, movimiento y silencio de cortes. MIDI y restauración de estado del instrumento.
- Puntuación de candidatos, pruebas internas del procesador de efectos de la versión anterior y conmutación entre original y procesado.
- Dos favoritos, preparación de archivos para arrastre múltiple, descarte de tres tomas, exportación de las 17 activas y recuperación de una descartada. Guardado y apertura de una toma con cortes.

- Comprobación de las 64 combinaciones de origen y posición con ocho compases. Secuencia inversa, conservación de longitud y 24 cambios de sugerencias sin alterar la toma.
- Señal de prueba con 32 pulsos de metrónomo en ocho compases y acento en los ocho primeros tiempos. Comprobación de silencio de la fuente.
- Acordes sintéticos de Do mayor y Do menor. Verificación espectral de la tercera, la fundamental y la quinta en ambas direcciones. El resultado depende del material.
- Prueba de cuatro notas MIDI simultáneas, dos de ellas separadas por una octava. Comprobación de note off, salida MIDI del teclado virtual, WAV individuales y un corte invertido con transposición de doce semitonos.
- Capturas de la interfaz en español e inglés.

- Carga de los dos binarios VST3 en Pedalboard 0.9.26. Paso de audio estéreo por el efecto, restauración de una toma y respuesta del instrumento a las notas 60, 64, 67 y 71 con silencio previo al disparo.

- Restauración de un lote de 20 tomas con comparación de los datos de audio, mapa de cortes, tonalidades y favoritos. Una copia truncada conserva el lote que estaba abierto.
- Comparación entre repetición y estiramiento al pasar de seis a ocho compases. Restauración de esa edición y recuperación posterior del original de seis.
- Prueba de clasificación de una cadencia dominante-tónica, rechazo de cromas uniformes y comprobación de las seis opciones rápidas de 3 a 4.
- Sobre una señal sintética con un salto de 1,4, la diferencia máxima entre muestras tras el suavizado fue de 0,0121. La prueba no cuantifica la percepción de artefactos en grabaciones reales.

- Comprobación de tamaños del transporte, márgenes de ocho píxeles lógicos y alineación de los dos controles de exportación con el área de arrastre. El área visible de arrastre y su detección comparten el mismo rectángulo.

Queda por validar en FL Studio la recepción del arrastre múltiple, la interacción con el transporte real y la reapertura del proyecto. Las pruebas no miden la calidad artística ni garantizan una separación sin residuos. El audio de prueba es privado.
