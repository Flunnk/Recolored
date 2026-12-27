# Recolored v0.1.3-beta

**English** · Español más abajo

[**Download Recolored for Windows x64 (38.3 MiB)**](https://github.com/Flunnk/Recolored/releases/download/v0.1.3-beta/Recolored-v0.1.3-beta-windows-x86_64.zip) · [SHA256SUMS.txt](https://github.com/Flunnk/Recolored/releases/download/v0.1.3-beta/SHA256SUMS.txt)

## What changed

- **Full controller support in the Card Shop (Buy & Sell):** Selling cards originally depended on the Wii U touchscreen, and buying had no shortcuts for *My Cards* or *Details*. We unlocked stick/D-Pad scrolling and `A` selection, added `R`/`+` (*Sell*), `Y` (*My Cards* / *Sort*), `X` (*Details*), and `B` (*Cancel*), and placed button icons right on the screen—while keeping mouse controls working.
- **Pause Menu buttons work when opened from the shop or with the mouse:** The Pause Menu ignored controller buttons unless it was opened with the pause key from the overworld. Controller input is now active whenever the Pause Menu is open.
- **Smooth, normal speed in menus and choices at 60+ FPS:** Holding a direction in the shop, sliding between dialogue choices (like *Buy / Sell / Never mind*), and shop panel animations ran once per frame—so they were 2×–4× too fast at 60–120 FPS. We tied them to real time so they feel the same at every frame rate.
- **Removed unused cursor code:** Cleaned up an old, inactive virtual cursor in favor of direct controller buttons and on-screen prompts.
- **Vulkan visuals, stability, and GPU compatibility profiles:**
  - *White haze above 1× resolution:* Post-processing shaders assumed 1× texture sizes, so we scaled them to match each texture's real resolution.
  - *Ruddy Road query order & title-screen shader errors:* GPU queries were sent before drawing began, and some GPUs hit vertex shader and cube-map mismatches. We queued queries in the right order and fixed those shader/view definitions.
  - *New GPU profiles:* Added **Vulkan compatibility** (`Automatic`, `Performance`, `Safe`) under **F1 → Graphics → GPU (Vulkan)** (restart to apply). `Automatic` (default) adjusts an NVIDIA-specific setting only when needed; `Safe` turns off aggressive optimizations and overlays if a driver crashes. If it crashes before F1 opens, set `pmcsVulkanCompatibility=safe` in `data-pmcs/user/settings.ini`.

## How to install or update

- **Updating from v0.1.1-beta or v0.1.2-beta?** Close Recolored, extract the new ZIP into an empty folder, and copy your entire `data-pmcs/` folder into it to keep your saves and settings. Hold **Shift** while opening the launcher and select **Update to this release**.
- **First install?** Extract the ZIP, open **Paper Mario Color Splash Recompiled.exe**, and pick your own extracted US or European copy of *Paper Mario: Color Splash* (not included). You need about 10 GiB free and a Vulkan-compatible GPU.

[Installation guide](https://github.com/Flunnk/Recolored/blob/v0.1.3-beta/README.md#portable-setup-for-windows-x64)

---

## Español

[**Descargar Recolored para Windows x64 (38,3 MiB)**](https://github.com/Flunnk/Recolored/releases/download/v0.1.3-beta/Recolored-v0.1.3-beta-windows-x86_64.zip) · [SHA256SUMS.txt](https://github.com/Flunnk/Recolored/releases/download/v0.1.3-beta/SHA256SUMS.txt)

### Qué se arregló

- **Control completo con mando en la Tienda de cartas (Comprar y Vender):** Vender cartas dependía de la pantalla táctil de Wii U y al comprar faltaban atajos para *Tus cartas* y *Detalles*. Ahora puedes moverte con la palanca o la cruceta, elegir cartas con `A`, vender con `R`/`+`, usar *Tus cartas* o *Repartir* con `Y`, abrir *Detalles* con `X` y cancelar con `B`, con iconos en pantalla. El mouse sigue funcionando.
- **El menú de pausa ya responde al abrirlo desde la tienda o con el mouse:** Antes solo aceptaba botones del mando si lo abrías desde el mapa con el botón de pausa. Ahora el mando funciona siempre que el menú de pausa esté abierto.
- **Velocidad normal en menús y opciones a 60 FPS o más:** Al mantener pulsada una dirección en la tienda, al cambiar entre opciones de diálogo (como *Comprar / Vender / Nada, gracias*) y en las animaciones del menú de la tienda, el juego avanzaba una vez por fotograma, así que iba 2×–4× más rápido a 60–120 FPS. Ahora todo sigue el tiempo real y se siente igual a cualquier tasa de FPS.
- **Eliminado el cursor virtual sin uso:** Se quitó código viejo del cursor experimental para priorizar los botones directos e iconos en pantalla.
- **Gráficos, estabilidad y perfiles de compatibilidad en Vulkan:**
  - *Neblina blanca por encima de 1×:* Los efectos de posprocesado asumían el tamaño 1×; ahora se ajustan a la escala real de cada textura.
  - *Orden de consultas en Ruddy Road y errores de shaders en el título:* Algunas consultas a la GPU se enviaban antes de empezar a dibujar y ciertas GPUs fallaban con shaders o cubemaps. Se corrigió el orden y la definición de esas vistas y uniformes.
  - *Nuevos perfiles de GPU:* Se añadió **Vulkan compatibility** (`Automatic`, `Performance`, `Safe`) en **F1 → Graphics → GPU (Vulkan)** (requiere reiniciar). `Automatic` (predeterminado) ajusta una opción solo en NVIDIA; `Safe` desactiva optimizaciones agresivas y capas externas si hay cierres. Si falla antes de abrir F1, escribe `pmcsVulkanCompatibility=safe` en `data-pmcs/user/settings.ini`.

### Cómo instalar o actualizar

- **¿Actualizas desde v0.1.1-beta o v0.1.2-beta?** Cierra Recolored, extrae el ZIP nuevo en una carpeta vacía y copia dentro toda tu carpeta `data-pmcs/` para conservar partidas y ajustes. Mantén pulsada **Mayús** al abrir el lanzador y elige **Update to this release**.
- **¿Primera instalación?** Extrae el ZIP, abre **Paper Mario Color Splash Recompiled.exe** y elige tu propia copia extraída de *Paper Mario: Color Splash* de Estados Unidos o Europa (el juego no viene incluido). Necesitas unos 10 GiB libres y una GPU compatible con Vulkan.

[Guía de instalación](https://github.com/Flunnk/Recolored/blob/v0.1.3-beta/README.es.md#instalación-portátil-para-windows-x64)
