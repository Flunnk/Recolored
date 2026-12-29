<p align="center">
  <img src="docs/assets/logo.png" alt="Recolored Logo" width="220" />
</p>

<h1 align="center">Recolored — Paper Mario: Color Splash Recompiled</h1>

<p align="center">
  <a href="README.md">English</a> | <strong>Español</strong> | <a href="https://flunnk.github.io/Recolored/">Sitio web</a>
</p>

<p align="center">
  <a href="https://recomplauncher.com/game/recolored"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>
</p>

> [!NOTE]
> **Estado del proyecto: Lanzamiento beta (`v0.2.2-beta`)** — Disponible como paquete portátil para Windows y como código fuente mientras continúan las pruebas (el inicio del juego, combates y controles ya funcionan bien, mientras que jefes, cartas Cosa, recortes avanzados y minijuegos aún requieren más pruebas).

Port nativo para **Windows x64 + Vulkan** mediante recompilación estática de ***Paper Mario: Color Splash*** (Wii U), enfocado en soporte completo para la versión **USA (`CNFE01`)** (conservando los mapeos de **EUR `CNFP01`**), **FPS nativos reales desbloqueados (30–240+ FPS)**, **Full Save States**, **controles cómodos en una sola pantalla con mouse híbrido** y grandes **optimizaciones de CPU, Vulkan y stuttering**.

> [!IMPORTANT]
> **Créditos y atribución**
>
> * **Motor base:** Construido sobre [**ZeldaWWHDRecomp**](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp), que aporta el recompilador estático PowerPC→C, los servicios HLE de Cafe OS, el renderizador GX2→Vulkan, el mezclador de audio, la interfaz ImGui y el lanzador.
> * **Proyecto base (fork):** Bifurcado de [**Kaito-Shirakumo / Project-Lumen-Etherion**](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion) (`v1.0.0`, commit `db644e0`, antes llamado `Prototyp-Project-Lumen-Etherion`).
> * **Librerías de terceros:** SDL3, Dear ImGui, LZ4, xxHash, Vulkan, glslang y llvm-mingw. Consulta [`third-party-licenses/`](third-party-licenses/) y [`LICENSE`](LICENSE) (MPL-2.0).
> * **Desarrollo asistido por IA:** Desarrollado y auditado con ayuda de **Google Antigravity** y **ChatGPT Codex**.

> [!CAUTION]
> **Archivos del juego necesarios**
>
> Este repositorio **no contiene archivos protegidos de Nintendo, ROMs, claves, cachés de shaders ni ejecutables compilados del juego** (los ejecutables heredados `sdk/pmcs/bin/pmcs-v*.exe` fueron excluidos del historial limpio). Debes aportar tu propia copia legal en formato Loadiine de *Paper Mario: Color Splash* para compilar y ejecutar Recolored.

---

## Novedades respecto a `Project-Lumen-Etherion v1.0.0`

### 1. Soporte nativo USA (`CNFE01`) y compatibilidad EUR (`CNFP01`)
* Mapeo completo de direcciones para **USA `CNFE01`** (`000500001F600A00`) junto con **EUR `CNFP01`** mediante [`runtime/src/pmcs_addrs.h`](runtime/src/pmcs_addrs.h) y las utilidades de desplazamiento de `.text` (`pmcs_delta` / `A()` / `H()` en [`tools/build_pmcs.py`](tools/build_pmcs.py)).
* Arranque directo de `data-pmcs/bin/recolored.exe` leyendo automáticamente `install.json` (antes se cerraba en silencio si se abría fuera del lanzador).
* Cachés de compilación aisladas por región (`build/pmcs/obj/<región>`, `build/pmcs/guest/<región>`) con dependencias `-MMD` y huella SHA-256 de flags y cabeceras.

### 2. FPS nativos reales (30 / 60 / 90 / 120 / 180 / 240 / Auto / Unlocked)
* Añade **`Native FPS`** (`pmcsFrameMode=0`), que impulsa el reloj interno `TimeMgr` (`frame_delta`) **sin *ghosting* por mezcla de fotogramas** y con menor latencia de entrada, conservando **`30 Hz + Blend (legacy)`** (`pmcsFrameMode=1`).
* Corrige subsistemas dependientes de la tasa de fotogramas:
  * **Comandos de acción y timing en combate:** Presupuesto fraccional a 60 Hz (`TickBudget` / `ActionSamples`) para evitar que `BtlActionCommandMgr::Update` descarte pulsaciones a 120 FPS (incluso una pulsación de **`A` de 1 fotograma a 120 FPS** logra *«Genial»*). `HammerWait`, `FlowerWait` y `TimingWait` duran exactamente **1.367 s** tanto a 30 como a 120 FPS.
  * **Animaciones y UI de combate:** Acercamiento de Mario (`_MovePosition`), integración vertical de gravedad, aceleración de pintado de cartas, tweens de selección, relojes separados de auto-repeat (`RepeatSamples`), retraso del botín enemigo y medidor de subida de tinta máxima (`PMeterLayout`).
  * **Diálogos, transiciones y NPCs:** Velocidad/esperas de texto, caminata al entrar/salir de zonas y escaleras (`fld::player::UpdateMove`), temporizador de llegada en el mapa del mundo >60 FPS (`wmap_arrival_timer`), duración y parpadeo de cartas/monedas/corazones/pintura soltados (`16.33 s` a 30 Hz), temporizadores de `RunAway`/`Chase` y recuperación de fotogramas saltados por `waitframe(1.0f)` en `pmcs_frac_loop60()` para que los enemigos perseguidores (como el Shy Guy de `TN_YellowArea` y Goombas) corran al 100% a 90–120+ FPS.
  * **Acompañantes (Sprints 2.6 y 2.7):** Solucionado el atasco de Peach y Toad en las escaleras de Puerto Prisma (`pmcs_party_step_assist`) y el bloqueo de Toad al primer paso hacia la izquierda en el muelle (`pmcs_party_contact`).
* **QoL opcional — `Fast battle card menu (QoL)`** (`F1 → Graphics`, activo por defecto en todos los FPS, incluido 30 FPS): acelera paneles y bandejas del menú de cartas ~2.5× manteniendo el desplazamiento, la colocación y los comandos de acción a velocidad original (1.0×).

#### Menú F1 y opciones de cartas (versión de desarrollo)

* **Restart Game** pide confirmación antes de reiniciar con el mismo perfil. Guarda antes de reiniciar para conservar tu progreso. El atajo **+** comprueba si hay diálogos o si una escena controla a Mario antes de abrir el menú.
* **F1 → QoL** incluye cinco opciones independientes, desactivadas por defecto. **First strike wins** permite ganar combates normales con el primer golpe y descarta la recompensa anterior. **Replicas count as real** permite usar réplicas como originales en combate y en recortes. **Full card shop** muestra el catálogo final a precios normales al volver a entrar. **Allow duplicate Things** permite conseguir varias copias de una Cosa. **Real Things in Battle Spin** entrega originales sin pintar fuera del tutorial y respeta la opción de duplicados.
* Cambios adaptados de [Paint Splash v0.7.2](https://github.com/SomeComputerGuy/paintsplash/releases/tag/v0.7.2) y [Project Lumen Etherion v1.5.0](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion/releases/tag/v1.5.0). Queda por verificar en partida la sincronización de los bloques ?, el Templo Kiwano y Draggadon.

### 3. Full Save States 2.3.1 (Formato `v2.2`, USA `CNFE01`)
* Implementación dedicada para PMCS ([`runtime/src/pmcs_savestate.cpp`](runtime/src/pmcs_savestate.cpp)) que reemplaza la ruta rota de WWHD:
  * **5 ranuras completas**, **persistencia entre reinicios** y **carga desde la pantalla de título (`F6` / `F2–F5`)** con enrutado dinámico al mapa, entrada `link` y estado guardados.
  * **Compresión LZ4**, **verificación SHA-256**, protección de cabecera con **DPAPI de Windows** y reemplazo atómico con respaldos **`slotN.bin.bak`**.
  * **Compatibilidad entre compilaciones** (`CNFE01-2.2-abi1`) mediante etiquetas canónicas de asignación en lugar de exigir el mismo hash del ejecutable.
  * **Restauración de máscaras de pintura GPU:** Captura y restaura máscaras `R8` de 64×64 para que Mario, Peach, Toad y actores pintados conserven su color tras cargar (incluso con `resScale > 1.0`).

### 4. Controles de una sola pantalla y mouse híbrido
* **Pantalla táctil híbrida con mouse:** El clic izquierdo toca directamente el GamePad incluso con mando conectado (bloqueando cámara/bindings accidentales del ratón). El cursor aparece al moverlo y **se oculta automáticamente tras 2 segundos**.
* **Controles mejorados de batalla:** Desactiva confirmar/cancelar con palanca izquierda arriba/abajo al navegar cartas. **`R`** (o **`Plus`**) avanza *Carta lista*, *Color listo* y *Lanzar*, y **`A`** lanza en la fase final (`L`/`R` se preservan para el giro si no hay cartas elegidas).
* **Indicadores adaptativos (Batalla y Pausa):** Insignias automáticas según tu control (**Nintendo / Xbox / PlayStation / GameCube / Teclado**) sobre los botones nativos, *fade-in* de `0.10 s` al inicio del combate e insignia `A` dinámica sobre la carta enfocada. Opcional en `F1 → Controls → Show button prompts (Battle & Pause)`.
* **Diálogo enemigo en batalla:** Muestra los globos de diálogo de los enemigos junto al cuadro de *Oponentes* en una sola pantalla, respetando la duración real del globo. Opcional en `F1 → Controls → Show enemy battle dialogue`.
* **Rediseño sin cursor del Menú de Pausa / Estado:** Elimina el cursor circular lento. Cambia pestañas con **`L` / `ZL`** y **`R` / `ZR`**, desplaza **Estado** de forma nativa, navega **Cartas** igual que en combate (`Y` Repartir, `X` Detalles, `A` Descartar) y recorre **Objetos** en cuadrícula de 2 columnas con marco naranja (`Y` Objetos clave / Correo, `A` Inspeccionar).

### 5. Optimizaciones de CPU, Vulkan y Stuttering

**F1 → Graphics → HD interface** mejora las fuentes, los contadores, los botones, los globos de diálogo y los iconos seleccionados. Está activa por defecto y se puede cambiar durante la partida. El juego prepara las texturas a 2× en segundo plano con el método de [Paint Splash](https://github.com/SomeComputerGuy/paintsplash/tree/v0.7.1-rc1) y usa las originales mientras tanto. El ajuste es independiente de la resolución interna. Para desactivarlo durante una sesión, usa `PMCS_HD_UI=0`.

**F1 → Graphics → Shadow resolution** permite elegir la resolución de los mapas de sombras independientemente de la resolución interna y dinámica. El valor predeterminado es **1× (1024×1024)**. También puedes elegir 1.5×, 2× o 3×. El cambio se aplica durante la partida y se guarda para el siguiente inicio.

Recolored incorpora la corrección de la neblina blanca por encima de 1× de [Project Lumen Etherion v1.1.0](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion/releases/tag/v1.1.0). Los shaders de posprocesado ajustan las dimensiones y los desplazamientos según la escala de cada textura. Además, Recolored convierte el recuento de muestras visibles de Vulkan a la resolución original para que el resplandor del sol mantenga su intensidad al cambiar de escala.

En **F1 → Graphics → GPU (Vulkan) → Vulkan compatibility** puedes elegir un perfil. Reinicia el juego para aplicarlo.

* **Automatic** (predeterminado) desactiva la reutilización de vértices solo si Vulkan selecciona una GPU NVIDIA. Mantiene la compilación asíncrona y respeta la configuración del segundo hilo.
* **Performance** conserva tus ajustes habituales en cualquier GPU.
* **Safe** aplica las medidas conservadoras en cualquier GPU. Desactiva las capas implícitas, el segundo hilo de grabación, la compilación asíncrona y varias optimizaciones. Puede reducir los FPS e interferir con superposiciones externas.

Si el controlador falla antes de abrir F1, escribe `pmcsVulkanCompatibility=safe` en `data-pmcs/user/settings.ini` con el juego cerrado. También puedes usar `PMCS_VK_COMPATIBILITY` con el valor `automatic`, `performance` o `safe` para una sesión. Las variables de entorno explícitas para cada opción tienen prioridad.

| Métrica | Antes | Después | Impacto |
|---|---:|---:|---:|
| **CPU total @ 30 FPS** (backoff en `OSYieldThread`) | `299.9%` núcleo | **`38.1%` núcleo** | **-87%** |
| **CPU total @ 120 FPS** (backoff en `OSYieldThread`) | `311.4%` núcleo | **`129.6%` núcleo** | **-58%** |
| **Congelamientos `pWait`** (shaders asíncronos) | `4,379.2 ms` (11 picos >100 ms) | **`59.7 ms` (0 >100 ms)** | **-98.6%** |
| **Costo por draw en `render`** (1,000–1,578 draws/f) | `6.82 µs/draw` | **`4.12 µs/draw`** | **-39.6%** |
| **Creación de texturas (`imgMk`)** (slab 64 MiB) | `75.8 ms` (59 tex: `22.7 ms`) | **`10.5 ms` (`0.4 ms`)** | **Hasta 57× más rápido** |

* Además incluye un **perfilador de CPU para Windows x64** ([`profile_cpu.bat`](profile_cpu.bat) con exportación a Speedscope) y registro automático `stutter.log`.

> Consulta [`docs/es/CHANGES_FROM_UPSTREAM.es.md`](docs/es/CHANGES_FROM_UPSTREAM.es.md) para el desglose técnico completo, tablas de rendimiento y atribución.

---

## Controles principales

| Contexto | Entrada | Acción |
|---|---|---|
| **Campo / Mapa** | `Plus (+)` / `Start` *(configurable)* | Abrir menú de pausa |
| **Campo** | `Minus (-)` / `Select` | Volver al mapa del mundo |
| **Recorte (`Y`)** | Palanca derecha + `A` (o mouse) | Mover tijeras y confirmar Cosas |
| **Batalla — Selección** | Palanca izq. / D-Pad ←→ | Desplazarse por las cartas |
| **Batalla — Selección** | `A` / `B` / `X` / `Y` | Elegir o pintar / Cancelar / Detalles / Repartir |
| **Batalla — Selección** | `ZL` (mantener) / `ZR` | Huir / Oponentes |
| **Batalla — Lista / Pintar / Lanzar** | `R` o `Plus (+)` *(también `A` al lanzar)* | Avanzar (*Carta lista* → *Color listo* → *Lanzar*) |
| **Menú de pausa (Todas)** | `L` / `ZL` y `R` / `ZR` | Cambiar pestaña izquierda / derecha |
| **Menú — Estado** | Palanca izq. / D-Pad ↑↓ | Desplazar lista de niveles |
| **Menú — Cartas** | Palanca izq. / D-Pad ←→ · `Y` / `X` / `A` | Desplazar mazo · Repartir / Detalles / Descartar |
| **Menú — Objetos** | Palanca izq. / D-Pad · `Y` / `A` | Cuadrícula 2 columnas · Clave/Correo / Inspeccionar |
| **Tienda de Cosas** | Palanca izq. / D-Pad · `A` · `ZL`/`ZR` · `B` | Navegar · Comprar · Cambiar página · Salir |
| **Mouse (Siempre activo)** | Clic / arrastre izquierdo | Toque directo al GamePad (auto-oculta tras 2 s) |
| **Overlay y Save States** | `F1` o `Esc` | Abrir / cerrar menú de ajustes de Recolored |
| **Save States (`CNFE01`)** | `Shift + F1..F5` | Guardar en ranuras 1–5 (solo exploración) |
| **Save States (`CNFE01`)** | `F6` / `F2..F5` | Cargar ranura 1 / ranuras 2–5 (título o mismo mapa) |

---

## Instalación portátil para Windows x64

1. Descarga [Recolored-v0.2.2-beta-windows-x86_64.zip](https://github.com/Flunnk/Recolored/releases/download/v0.2.2-beta/Recolored-v0.2.2-beta-windows-x86_64.zip) y [SHA256SUMS.txt](https://github.com/Flunnk/Recolored/releases/download/v0.2.2-beta/SHA256SUMS.txt). Compara la suma con el resultado de `Get-FileHash .\Recolored-v0.2.2-beta-windows-x86_64.zip` en PowerShell.
2. Extrae todo el ZIP en una carpeta con permisos de escritura. Abre **Paper Mario Color Splash Recompiled.exe** y selecciona tu carpeta del juego extraído (con `code/main.rpx`, `content/` y `meta/`) o directamente un archivo `.wua` de Cemu.
3. Deja unos 10 GiB libres. El asistente comprueba la versión USA (`CNFE01`) o EUR (`CNFP01`), copia y verifica `code/`, `content/` y `meta/` en `data-pmcs/game/`, descarga LLVM-MinGW (182 MiB) y compila el juego en tu equipo. El proceso tarda varios minutos. Necesitas una GPU y un controlador compatibles con Vulkan.
4. Pulsa **Play**. Cuando compruebes que el juego arranca, puedes eliminar la carpeta extraída original. Conserva **`data-pmcs/game/`**. Para trasladar la instalación, mueve toda la carpeta de Recolored, incluida `data-pmcs/` con tus partidas y ajustes. Mantén Mayús al abrir el lanzador para reparar la instalación.

**Cómo actualizar Recolored** — Cierra el juego y extrae el ZIP nuevo en una carpeta vacía. Copia en ella toda tu carpeta `data-pmcs/` para conservar el juego, las partidas y los ajustes. Mantén pulsada **Mayús** al abrir el nuevo lanzador y elige **Update to this release**. Si el juego está fuera de Recolored, mantén esa carpeta disponible durante la instalación. Conserva la instalación anterior hasta comprobar que puedes cargar tu partida. La carpeta instalada contiene archivos del juego y es de uso personal.

**Espacio en disco.** Tras compilar e instalar correctamente, el asistente elimina LLVM-MinGW y los archivos temporales. Si reparas el juego, volverá a descargar el compilador cuando haga falta. Para liberar unos 715 MiB en una instalación anterior sin recompilar, extrae el ZIP actualizado sobre ella y mantén **Mayús** al abrir el lanzador. Pulsa **Remove downloaded compiler**. El botón solo aparece si el asistente reconoce su propia descarga.

Para generar el ZIP y las sumas desde el repositorio, instala los requisitos de compilación indicados abajo, CMake y Git. Ejecuta `python tools/package_release.py` desde la raíz del proyecto. El script compila ambas variantes del runtime sin usar archivos del juego y guarda los resultados en `build/release/`.

### RecompLauncher y línea de comandos
Cada ZIP incluye `recomplauncher.json` junto a `Paper Mario Color Splash Recompiled.exe`. Usa opciones que solo se activan cuando se pasan explícitamente:
* `--prepare --game=<ruta>` extrae, verifica y compila tu copia (archivo `.wua` o carpeta Loadiine extraída) sin abrir ventana, imprimiendo líneas `progress <0-1> <texto>` y devolviendo `0` al terminar.
* `--game=<ruta>` inicia el juego ya compilado desde esa carpeta en lugar de la ruta guardada.
* Si `RECOMPLAUNCHER_DATA` está definida, los archivos del juego, partidas, ajustes y registros se guardan en esa carpeta en lugar de `data-pmcs/`. Si `RECOMPLAUNCHER=1`, el lanzador espera a que el proceso del juego se cierre.

---

## Compilar desde el código fuente (Windows x64)

### Requisitos
* **Windows 10/11 x64** con GPU compatible con Vulkan y drivers actualizados.
* **Tu propia copia legal extraída (Loadiine)** de *Paper Mario: Color Splash* (USA `CNFE01` o EUR `CNFP01`) con `code/main.rpx`, `content/` y `meta/meta.xml`.
* **Python 3** (3.11+ recomendado).
* **Vulkan SDK** (define `VULKAN_SDK`, o usa `VULKAN_INCLUDE`).
* **Cabeceras SDL3** en `sdk/include/SDL3/` (o define `SDL3_INCLUDE`).
* **Toolchain LLVM-MinGW** indicada en [`sdk/manifest.json`](sdk/manifest.json): extrae **`llvm-mingw-20260922-ucrt-x86_64`** en:
  ```text
  data/toolchain/llvm-mingw-20260922-ucrt-x86_64/
  ```

### Comandos
```powershell
# Carpeta del juego extraído (quita esta variable después de la primera compilación)
$env:PMCS_GAME_DIR = "C:\ruta\a\PAPER MARIO Color Splash [CNFE01]"

# Compilación completa e instalación local en data-pmcs/
python tools/build_pmcs.py

# Recompilación incremental rápida tras editar C++ del runtime
python tools/build_pmcs.py --runtime-only
```

Para ejecutarlo, abre **`Paper Mario Color Splash Recompiled.exe`** o directamente **`data-pmcs\bin\recolored.exe`**. Pulsa **`F1`** o **`Esc`** en el juego para ajustar FPS, `Fast battle card menu (QoL)`, escala, audio, save states, indicadores y diálogo enemigo.

---

## Limitaciones conocidas (`v0.2.2-beta`)

* **Cobertura de pruebas:** Probado principalmente al inicio del juego (`TN_PortArea`, `TN_RedArea`, `TN_YellowArea`, `R1_Tutorial` y primeros combates). Faltan pruebas extensas en jefes, Cosas, recortes avanzados y minijuegos a 60–240 FPS.
* **Full Save States (solo `CNFE01` USA):**
  * Solo permite guardar/cargar durante exploración interactiva (bloqueado en batallas, cinemáticas y menús).
  * Sensible al idioma del juego y a la pila de `AS_Build` de la sesión actual (si falla tras cargar otro slot en la misma sesión, reinicia y carga desde el título).
  * Un caso reportado de un Goomba parcialmente sin color (incluso a 30 FPS) sigue bajo investigación para la futura etapa Save States `2.3.2+`.
* **Probabilidad de tropiezo del Shy Guy:** La velocidad está restaurada al 100%, pero los scripts con `waitframe(1.0f)` corren a 60 Hz en vez de 30 Hz (mismo comportamiento que a 60 FPS).
* **Sincronización upstream:** Los releases `v1.0.1` / `v1.0.2` de `Project-Lumen-Etherion` (soporte de RecompLauncher) se publicaron tras nuestro fork en `v1.0.0` y aún no están integrados.

---

## Índice de documentación

* [README principal en inglés (`README.md`)](README.md)
* [Changelog (`CHANGELOG.md`)](CHANGELOG.md)
* [Cambios detallados respecto al original — Español (`docs/es/CHANGES_FROM_UPSTREAM.es.md`)](docs/es/CHANGES_FROM_UPSTREAM.es.md)
* [Detailed Changes From Upstream — English (`docs/CHANGES_FROM_UPSTREAM.md`)](docs/CHANGES_FROM_UPSTREAM.md)
* [Arquitectura técnica — Español (`docs/es/TECHNICAL_ARCHITECTURE.es.md`)](docs/es/TECHNICAL_ARCHITECTURE.es.md)
* [Technical Architecture — English (`docs/TECHNICAL_ARCHITECTURE.md`)](docs/TECHNICAL_ARCHITECTURE.md)
* [Notas de lanzamiento `v0.2.2-beta` (`docs/RELEASE_NOTES_v0.2.2-beta.md`)](docs/RELEASE_NOTES_v0.2.2-beta.md)
* [Notas de lanzamiento `v0.2.1-beta` (`docs/RELEASE_NOTES_v0.2.1-beta.md`)](docs/RELEASE_NOTES_v0.2.1-beta.md)
* [Notas de lanzamiento `v0.2.0-beta` (`docs/RELEASE_NOTES_v0.2.0-beta.md`)](docs/RELEASE_NOTES_v0.2.0-beta.md)
* [Notas de lanzamiento `v0.1.3-beta` (`docs/RELEASE_NOTES_v0.1.3-beta.md`)](docs/RELEASE_NOTES_v0.1.3-beta.md)
* [Notas de lanzamiento `v0.1.2-beta` (`docs/RELEASE_NOTES_v0.1.2-beta.md`)](docs/RELEASE_NOTES_v0.1.2-beta.md)
* [Notas de lanzamiento `v0.1.1-beta` (`docs/RELEASE_NOTES_v0.1.1-beta.md`)](docs/RELEASE_NOTES_v0.1.1-beta.md)
* [Notas de lanzamiento `v0.1.0-beta` (`docs/RELEASE_NOTES_v0.1.0-beta.md`)](docs/RELEASE_NOTES_v0.1.0-beta.md)
* [Changelog original de ZeldaWWHDRecomp (`docs/UPSTREAM_WWHD_CHANGELOG.md`)](docs/UPSTREAM_WWHD_CHANGELOG.md)

---

## Licencia

Licenciado bajo **Mozilla Public License Version 2.0 (MPL-2.0)** — consulta [`LICENSE`](LICENSE) y [`third-party-licenses/`](third-party-licenses/).
*Paper Mario: Color Splash* es marca registrada de Nintendo. Este es un proyecto independiente y no comercial sin afiliación con Nintendo.
