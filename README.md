# LOBO STEM LEVELER (VST3 / Standalone · JUCE 8)

Nivela stems completos frase por frase. Se suelta el audio en el plugin, se nivela solo, se compara y se arrastra el resultado a la playlist. No trabaja en tiempo real: el audio que pasa por la pista del mixer sale igual que entra.

1. Arrastra un WAV, AIFF, FLAC, OGG o MP3 a la ventana.
2. Mueve los ajustes: se vuelve a nivelar solo, sin cargar el archivo otra vez.
3. Si quieres corregir algo a mano: arrastra sobre la onda para marcar la parte exacta y sube o baja la línea de ganancia, o escribe los dB. Los puntos rosas de arriba hacen un fade en cada lado. Rueda del mouse = zoom. Hay deshacer, rehacer y **Quitar correcciones**.
4. Compara **Original** y **Nivelado** con el botón **Escuchar** o la barra espaciadora.
5. Arrastra el recuadro **ARRASTRA A LA PLAYLIST** a tu DAW.

El original nunca se modifica. Los WAV nivelados se guardan en `Documentos\LOBO STEM LEVELER`; no borres esa carpeta si los usas en un proyecto. El pico de salida nunca pasa de -1 dBFS (pico de muestra).

Creado por **Anderson El Lobo Alvarez** · **LM Studio**. Todos los derechos reservados.

## Compilar con GitHub Actions

Cada subida a `main` compila sola. En **Actions**, abre la última ejecución de **Build VST3**, descarga **`Stem-Leveler-Windows-VST3`** desde **Artifacts** y copia `LOBO STEM LEVELER.vst3` en `C:\Program Files\Common Files\VST3`.
