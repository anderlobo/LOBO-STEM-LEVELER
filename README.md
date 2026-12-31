# Stem Leveler (VST3 / Standalone · JUCE 8)

Procesador de *gain staging* transparente en tiempo real para stems (Peak & RMS) con *lookahead* compensado por PDC, autodetección de tipo de stem y cero compresión, limitación o saturación.

Creado por **Anderson -EL LOBO- Alvarez** · **LM Studio**. Todos los derechos reservados.

## Cómo compilarlo a VST3 gratis usando GitHub Actions

1. Crea un repositorio nuevo en GitHub (por ejemplo `stem-leveler-vst3`).
2. Descomprime este ZIP y sube todos los archivos y carpetas (`CMakeLists.txt`, `.github/`, `Source/`, `README.md`) manteniendo la estructura exacta.
3. En tu repositorio de GitHub, abre la pestaña **Actions** y espera ~3–5 minutos a que termine el workflow **Build VST3**.
4. Entra a la ejecución completada y descarga el archivo **`Stem-Leveler-Windows-VST3`** desde **Artifacts**.
5. Copia `Stem Leveler.vst3` dentro de `C:\Program Files\Common Files\VST3` y reescanea plugins en tu DAW.
