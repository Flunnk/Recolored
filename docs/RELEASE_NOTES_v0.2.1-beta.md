# Recolored v0.2.1-beta

**English** · Español más abajo

[**Download Recolored for Windows x64 (38.6 MiB)**](https://github.com/Flunnk/Recolored/releases/download/v0.2.1-beta/Recolored-v0.2.1-beta-windows-x86_64.zip) · [SHA256SUMS.txt](https://github.com/Flunnk/Recolored/releases/download/v0.2.1-beta/SHA256SUMS.txt)

## What changed

- **RecompLauncher Easy Setup & settings integration:** This release adds `recomplauncher.json` at the top of the ZIP so [RecompLauncher](https://recomplauncher.com) can check your `.wua` archive or extracted US/European game folder, build the game in the background with live progress, expose display, frame-rate, and Quality of Life settings directly in the launcher, back up your saves and settings, and launch straight into the game without opening a separate setup window.
- **Clean launcher data isolation & exit tracking:** When started by RecompLauncher, game files, saves, settings, and logs stay inside RecompLauncher's managed data folder, and the launcher waits until the game closes so playtime tracking and save backups run reliably. Regular standalone launches are unchanged.
- **All gameplay and visual updates from `v0.2.0-beta` included:** Updating from `v0.2.0-beta` is optional if you don't use RecompLauncher — there are no gameplay or visual changes in this release.

## How to install or update

- **Using RecompLauncher?** Just install or update Recolored through RecompLauncher and pick your `.wua` archive or extracted US/European *Paper Mario: Color Splash* folder (game not included).
- **Updating manually from `v0.2.0-beta` or earlier?** Close Recolored, extract the new ZIP into an empty folder, and copy your entire `data-pmcs/` folder into it to keep your saves and settings. Hold **Shift** while opening the launcher and select **Update to this release**.
- **First manual install?** Extract the ZIP, open **Paper Mario Color Splash Recompiled.exe**, and pick either your extracted US/European folder or a `.wua` archive. You need about 10 GiB free and a Vulkan-compatible GPU.

[Installation guide](https://github.com/Flunnk/Recolored/blob/v0.2.1-beta/README.md#portable-setup-for-windows-x64)

---

## Español

[**Descargar Recolored para Windows x64 (38,6 MiB)**](https://github.com/Flunnk/Recolored/releases/download/v0.2.1-beta/Recolored-v0.2.1-beta-windows-x86_64.zip) · [SHA256SUMS.txt](https://github.com/Flunnk/Recolored/releases/download/v0.2.1-beta/SHA256SUMS.txt)

### Qué cambió

- **Integración con Easy Setup y ajustes de RecompLauncher:** Esta versión incluye `recomplauncher.json` en la raíz del ZIP para que [RecompLauncher](https://recomplauncher.com) pueda comprobar tu archivo `.wua` o carpeta extraída (USA o Europa), compilar el juego en segundo plano mostrando el progreso, ofrecer los ajustes de pantalla, FPS y calidad de vida directamente en el launcher, respaldar tus partidas y ajustes, y abrir el juego directamente sin mostrar una ventana de instalación aparte.
- **Aislamiento de datos y seguimiento de cierre en el launcher:** Al abrirse desde RecompLauncher, los archivos del juego, partidas, ajustes y registros se guardan dentro de la carpeta administrada por RecompLauncher, y el lanzador espera hasta que cierres el juego para registrar el tiempo jugado y respaldar las partidas correctamente. Si abres Recolored por tu cuenta, todo funciona igual que antes.
- **Incluye todo lo de `v0.2.0-beta`:** Si no usas RecompLauncher, actualizar desde `v0.2.0-beta` es opcional; no hay cambios de jugabilidad ni gráficos en esta versión.

### Cómo instalar o actualizar

- **¿Usas RecompLauncher?** Instala o actualiza Recolored desde RecompLauncher y elige tu archivo `.wua` o carpeta extraída de *Paper Mario: Color Splash* (USA o Europa; el juego no viene incluido).
- **¿Actualizas manualmente desde `v0.2.0-beta` o anterior?** Cierra Recolored, extrae el ZIP nuevo en una carpeta vacía y copia dentro toda tu carpeta `data-pmcs/` para conservar partidas y ajustes. Mantén pulsada **Mayús** al abrir el lanzador y elige **Update to this release**.
- **¿Primera instalación manual?** Extrae el ZIP, abre **Paper Mario Color Splash Recompiled.exe** y elige tu carpeta extraída (USA o Europa) o directamente tu archivo `.wua`. Necesitas unos 10 GiB libres y una GPU compatible con Vulkan.

[Guía de instalación](https://github.com/Flunnk/Recolored/blob/v0.2.1-beta/README.es.md#instalación-portátil-para-windows-x64)
