# Recolored v0.2.0-beta

**English** · Español más abajo

[**Download Recolored for Windows x64 (38.6 MiB)**](https://github.com/Flunnk/Recolored/releases/download/v0.2.0-beta/Recolored-v0.2.0-beta-windows-x86_64.zip) · [SHA256SUMS.txt](https://github.com/Flunnk/Recolored/releases/download/v0.2.0-beta/SHA256SUMS.txt)

## What changed

### Visuals & Display
- **HD interface (on by default):** Text, counters, buttons, speech bubbles, and selected icons are now sharpened to 2× in the background at any internal resolution, displaying originals seamlessly until ready. Processing text and shaded artwork separately preserves original colors, gradients, and translucent panel highlights. You can toggle it anytime under **F1 → Graphics → HD interface**.
- **True Ultrawide & Expand mode (`16:10`, `21:9`, and Match Window):** Instead of staying boxed in 16:9 on ultrawide monitors and 16:10 screens, you can now switch to **Expand** under **F1 → Graphics** (`16:9 Original` stays the default). It widens the 3D camera and draw range to prevent side pop-in, keeps HUD banners, cards, and Battle Spin lights properly proportioned, fades out short room edges, and keeps mouse clicks and controller prompts aligned.
- **Fixed sun glare at higher resolutions:** Raising internal resolution previously caused the sun glare to wash out the top of the screen because the game counted more visible pixels. Vulkan now reports visibility at original scale automatically.
- **Independent Shadow resolution:** Shadow maps previously scaled automatically with internal and dynamic resolution, which could alter shadow edges. You can now pick `1×` (default, 1024×1024), `1.5×`, `2×`, or `3×` live under **F1 → Graphics → Shadow resolution**, and your choice stays fixed even with Dynamic Resolution active.
- **Lower VRAM fragmentation & accurate Dynamic Resolution:** Vulkan now uses smaller GPU memory blocks and upload buffers to waste less VRAM, and Dynamic Resolution targets your actual chosen native FPS instead of staying locked to a 30 FPS target.

### Installer, QoL & Controls
- **Direct `.wua` archive support:** Setup previously required an already extracted Loadiine folder. You can now click **Choose .wua archive...** in the installer to validate, extract, and merge bundled v16 updates from Cemu `.wua` dumps automatically.
- **New `QoL` tab in `F1` (all optional, off by default except Fast battle menu):**
  - *Battle & deck QoL:* **Recover unused battle cards** (returns unthrown cards and refunds partial paint), **Smart card swap at 99 cards** (offers to trade an older weaker card for coins, localized including Spanish), **Replicas count as real**, **Full card shop**, **Allow duplicate Things**, and **Real Things in Battle Spin**.
  - *Pacing QoL:* **Instant dialogue text** (keeps songs, dances, and ending scenes synced to audio) and **Skip intro movie**.
  - *Optional cheats:* **First strike wins** (regular battles only), **Disable Kamek ambushes**, **Free Battle Spin**, and **Hammer Scraps multiplier** (`2×`, `5×`, or `10×`).
- **Fixed Pause (`+`) menu locking after dialogues & added `Restart Game`:** After certain dialogues ended, an internal flag stayed set and kept `+` from opening the Pause Menu even when Mario could move freely; the check now matches the game's own dialogue state so `+` works reliably. You can also restart cleanly from **F1 → Restart Game** next to *Quit Game*.
- **Cutout polish & Museum / Help gamepad controls:** Cutouts now show a live animated Right Stick (or mouse) badge in the corner and include an optional **Cutout line assist** toggle in **F1 → Controls** that gently guides the Right Stick along the dotted outline and corners while keeping instant mouse priority. The Prisma Museum card screens and the Pause Menu's Help (`?`) tab now also support full stick/D-Pad navigation with frame-rate-independent repeat speed.

### High-FPS Gameplay & Regional Fixes
- **Major native high-FPS fixes (60–240+ FPS):**
  - *Water wheels & falling Shy Guy:* Synchronized the water wheels with event pulses so the falling Shy Guy clears the wheel gap cleanly at full 60–240+ FPS without dropping to 30 FPS.
  - *Wind sway & scripts stalling above 60 FPS:* Characters, enemies, and background flowers no longer shake 2×–6× too fast in the wind, and Shy Guys blown by the wind (along with 200+ similar field scripts) no longer freeze in place above 60 FPS due to fractional frame counts rounding down to zero.
  - *Koopa shell charge, `?`-block cards, & followers:* Paced Koopa shell charges to original speed at all frame rates, prevented `?`-block cards from getting stuck on top of blocks during launches or frame hitches, and expanded follower step-assist to flat and downward ledges so companions no longer get stuck on obstacles like the rolled-up bridge.
  - *More timed physics & animations:* Wind and flower-pot pushes, poison slowness, cutout drop/exit/cancel animations, falling enemies and items, Kiwano Temple drops, Draggadon movement and turning, rumble/burn/blink timers, scene fades, card info timers, and slow card flicks now all follow real time.
- **Accurate European version mapping:** Replaced our older 4-range offset heuristic with an exact multi-range address map and automated verification so European builds stay aligned on the paint meter, card painting, battle timers, and stair fixes.

> *Several features and fixes in this release were adapted from [`SomeComputerGuy/paintsplash`](https://github.com/SomeComputerGuy/paintsplash) (`v0.7.1-rc1` / `v0.7.2`) and [`Kaito-Shirakumo/Project-Lumen-Etherion`](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion) (`v1.5.0`) under MPL-2.0.*

## How to install or update

- **Updating from an earlier v0.1.x-beta?** Close Recolored, extract the new ZIP into an empty folder, and copy your entire `data-pmcs/` folder into it to keep your saves and settings. Hold **Shift** while opening the launcher and select **Update to this release**.
- **First install?** Extract the ZIP, open **Paper Mario Color Splash Recompiled.exe**, and pick either your extracted US/European *Paper Mario: Color Splash* folder or a `.wua` archive (game not included). You need about 10 GiB free and a Vulkan-compatible GPU.

[Installation guide](https://github.com/Flunnk/Recolored/blob/v0.2.0-beta/README.md#portable-setup-for-windows-x64)

---

## Español

[**Descargar Recolored para Windows x64 (38,6 MiB)**](https://github.com/Flunnk/Recolored/releases/download/v0.2.0-beta/Recolored-v0.2.0-beta-windows-x86_64.zip) · [SHA256SUMS.txt](https://github.com/Flunnk/Recolored/releases/download/v0.2.0-beta/SHA256SUMS.txt)

### Qué cambió

#### Gráficos y pantalla
- **Interfaz HD (activada por defecto):** Mejora la nitidez de textos, contadores, botones, globos de diálogo e iconos seleccionados a cualquier resolución interna preparando texturas a 2× en segundo plano (mostrando las originales hasta que están listas). Procesar las letras y los gráficos sombreados por separado conserva fielmente los colores, degradados y reflejos de paneles translúcidos. Puedes activarla o desactivarla en **F1 → Graphics → HD interface**.
- **Ultrawide real y modo Expand (`16:10`, `21:9` y ajuste a ventana):** En lugar de quedar limitado a 16:9 con barras negras en monitores ultrawide o pantallas 16:10, ahora puedes elegir **Expand** en **F1 → Graphics** (`16:9 Original` sigue siendo el valor predeterminado). Amplía la cámara 3D y el rango lateral para evitar que aparezcan objetos tarde en los bordes, mantiene cartas, banners y luces de la ruleta bien proporcionados, suaviza los bordes en salas cortas y conserva alineados los clics del mouse y los iconos de mando.
- **Resplandor del sol corregido a resoluciones altas:** Al subir la resolución interna, el resplandor del sol blanqueaba la parte superior de la pantalla porque el juego contaba más píxeles visibles. Ahora Vulkan devuelve ese recuento a escala original automáticamente.
- **Resolución de sombras independiente:** Antes los mapas de sombras crecían junto con la resolución interna o dinámica, lo que podía cambiar el aspecto de sus bordes. Ahora puedes elegir `1×` (predeterminado, 1024×1024), `1.5×`, `2×` o `3×` en directo desde **F1 → Graphics → Shadow resolution**, y tu elección se mantiene aunque uses resolución dinámica.
- **Mejor uso de VRAM y Resolución Dinámica ajustada:** Vulkan ahora reserva memoria de GPU y buffers de subida en bloques más compactos para desperdiciar menos VRAM, y la Resolución Dinámica apunta ahora a la tasa de FPS nativa que elegiste en lugar de quedarse en 30 FPS fijos.

#### Instalador, calidad de vida (QoL) y controles
- **Soporte directo de archivos `.wua`:** Antes era necesario descomprimir manualmente el juego a formato Loadiine antes de instalarlo. Ahora el instalador incluye el botón **Choose .wua archive...**, que valida, extrae y mezcla automáticamente la actualización v16 incluida en archivos `.wua` de Cemu.
- **Nueva pestaña `QoL` en `F1` (todo opcional y desactivado por defecto salvo el menú rápido de combate):**
  - *Combate y mazo:* **Recuperar cartas de combate no usadas** (devuelve cartas no lanzadas y reembolsa pintura parcial), **Intercambio inteligente con 99 cartas** (ofrece cambiar una carta vieja más débil por monedas, localizado incluido español), **Las réplicas cuentan como reales**, **Catálogo completo en la tienda de cartas**, **Permitir Cosas duplicadas** y **Cosas reales en la Ruleta de combate**.
  - *Ritmo:* **Texto instantáneo** (mantiene canciones, bailes y escenas finales sincronizadas con el audio) y **Saltar película de intro**.
  - *Cheats opcionales:* **El primer golpe gana** (solo combates normales), **Desactivar emboscadas de Kamek**, **Ruleta de combate gratis** y **Multiplicador de recortes de martillo** (`2×`, `5×` o `10×`).
- **Corrección del menú de pausa (`+`) tras diálogos y opción `Restart Game`:** Tras ciertos diálogos, un indicador interno se quedaba activo y bloqueaba el botón `+` aunque Mario ya pudiera moverse; ahora la comprobación coincide con la del juego y `+` responde siempre. También se añadió **F1 → Restart Game** junto a *Quit Game* para reiniciar de forma limpia.
- **Mejoras en recortes y control con mando en Museo y Ayuda:** Los recortes ahora muestran un indicador animado de la palanca derecha (o del ratón) en la esquina e incluyen el ajuste opcional **Cutout line assist** en **F1 → Controls** para guiar con suavidad la palanca por la línea punteada y sus esquinas sin perder la prioridad instantánea del ratón. Las pantallas de cartas del Museo Prisma y la pestaña Ayuda (`?`) del menú de pausa ahora también se navegan por completo con palanca o cruceta a velocidad real.

#### Jugabilidad a altos FPS y compatibilidad regional
- **Grandes correcciones a altos FPS nativos (60–240+ FPS):**
  - *Ruedas de agua y caída del Shy Guy:* Se sincronizaron las ruedas con los pulsos de evento para que el Shy Guy cruce el hueco correctamente a 60–240+ FPS reales sin tener que bajar a 30 FPS.
  - *Viento y scripts bloqueados por encima de 60 FPS:* Mario, los enemigos y las flores del fondo ya no se sacuden 2×–6× demasiado rápido con el viento, y los Shy Guys empujados por el viento (junto con más de 200 scripts similares) ya no se quedan flotando en el sitio por encima de 60 FPS por redondeos de fracciones de fotograma a cero.
  - *Embestida del Koopa, cartas de bloques `?` y acompañantes:* La embestida del Koopa en caparazón mantiene su velocidad original a cualquier tasa de FPS, las cartas de bloques `?` ya no quedan atascadas encima del bloque al salir o durante tirones, y la asistencia de paso para acompañantes funciona en terrenos planos o descendentes para que no se atasquen en obstáculos como el puente desenrollado.
  - *Más físicas y animaciones a tiempo real:* El empuje del viento y macetas, la lentitud en veneno, las animaciones de entrada/salida/cancelación en recortes, la caída de enemigos y objetos, la caída del Templo Kiwano, el movimiento y giro de Draggadon, la duración de vibración/quemaduras/parpadeo, los fundidos de escena, los avisos de cartas y el deslizamiento lento de cartas ahora siguen el tiempo real.
- **Mapeo corregido para la versión europea:** Se reemplazó la tabla aproximada de 4 rangos por un mapa exacto de múltiples rangos con validación automática para mantener alineados el medidor de pintura, el pintado de cartas, los temporizadores de combate y las correcciones de escaleras en copias europeas.

> *Varias funciones y correcciones de esta versión se adaptaron desde [`SomeComputerGuy/paintsplash`](https://github.com/SomeComputerGuy/paintsplash) (`v0.7.1-rc1` / `v0.7.2`) y [`Kaito-Shirakumo/Project-Lumen-Etherion`](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion) (`v1.5.0`) bajo licencia MPL-2.0.*

### Cómo instalar o actualizar

- **¿Actualizas desde una v0.1.x-beta anterior?** Cierra Recolored, extrae el ZIP nuevo en una carpeta vacía y copia dentro toda tu carpeta `data-pmcs/` para conservar partidas y ajustes. Mantén pulsada **Mayús** al abrir el lanzador y elige **Update to this release**.
- **¿Primera instalación?** Extrae el ZIP, abre **Paper Mario Color Splash Recompiled.exe** y elige tu carpeta extraída de *Paper Mario: Color Splash* (USA o Europa) o directamente tu archivo `.wua` (el juego no viene incluido). Necesitas unos 10 GiB libres y una GPU compatible con Vulkan.

[Guía de instalación](https://github.com/Flunnk/Recolored/blob/v0.2.0-beta/README.es.md#instalación-portátil-para-windows-x64)
