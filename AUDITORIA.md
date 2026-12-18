# Pruebas de LOOPS MAKER 3.3.0

Pruebas locales en Windows x64, compilación Release, con los procesadores y editores de instrumento y efecto en ejecutables independientes.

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

Queda por validar en FL Studio la recepción del arrastre múltiple, la interacción con el transporte real y la reapertura del proyecto. Las pruebas no miden la calidad artística ni garantizan una separación sin residuos. El audio de prueba es privado.
