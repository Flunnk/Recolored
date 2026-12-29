(function () {
  'use strict';

  var DEFAULT_VERSION = 'v0.2.2-beta';
  var DEFAULT_SIZE_BYTES = 41279583; // 39.4 MiB fallback matching v0.2.2-beta release notes
  var DEFAULT_RELEASE_PAGE = 'https://github.com/Flunnk/Recolored/releases/latest';
  var DEFAULT_CHECKSUMS_URL = 'https://github.com/Flunnk/Recolored/releases/download/v0.2.2-beta/SHA256SUMS.txt';
  var API_URL = 'https://api.github.com/repos/Flunnk/Recolored/releases/latest';
  var RELEASE_CACHE_KEY = 'recolored-latest-release-v1';
  var RELEASE_CACHE_TTL_MS = 10 * 60 * 1000;
  var RELEASE_TIMEOUT_MS = 4000;
  var LANG_STORAGE_KEY = 'recolored-lang';
  var THEME_STORAGE_KEY = 'recolored-theme';
  var TRUSTED_URL_PREFIX = 'https://github.com/Flunnk/Recolored/';
  var DECK_INTERVAL_MS = 8000;
  var SCROLL_DURATION_MS = 620;

  var GALLERY_ASSETS = [
    'assets/shot-title.webp',
    'assets/shot-battle-action.webp',
    'assets/shot-battle-cards.webp',
    'assets/shot-world-map.webp',
    'assets/shot-f1-settings.webp'
  ];

  var DECK_COLORS = ['red', 'cyan', 'yellow', 'green', 'magenta'];

  var I18N = {
    en: {
      pageTitle: 'Recolored — Paper Mario: Color Splash Recompiled',
      metaDescription: 'Recolored is a native Windows x64 + Vulkan static recompilation of Paper Mario: Color Splash with 30–240+ FPS, HD interface, ultrawide support, single-screen controls, and save states',
      skip: 'Skip to content',
      'brand.logoAlt': 'Recolored Huey emblem',
      'nav.homeAria': 'Recolored home',
      'nav.primaryAria': 'Primary navigation',
      'nav.mobileAria': 'Mobile navigation',
      'nav.langAria': 'Language',
      'nav.githubAria': 'GitHub repository',
      'nav.menuOpen': 'Open menu',
      'nav.menuClose': 'Close menu',
      'nav.features': 'Features',
      'nav.gallery': 'Gallery',
      'nav.quickstart': 'Quick Start',
      'nav.faq': 'FAQ',

      'theme.toDark': 'Switch to dark mode',
      'theme.toLight': 'Switch to light mode',

      'hero.title': 'Paper Mario: <span class="title-highlight">Color Splash</span>, recompiled for PC',
      'hero.subtitle': 'A native static recompilation with 30–240+ FPS, HD interface, ultrawide Expand mode, single-screen controls, and save states',
      'hero.downloadCta': 'Download for Windows x64',
      'hero.launcherCta': 'RecompLauncher',
      'hero.githubLink': 'GitHub repository',
      'hero.gameNotice': 'Own legal copy required (CNFE01 / CNFP01 + v16)',
      'hero.shotAria': 'View full-size screenshot',

      'deck.aria': 'Featured screenshots',
      'deck.pipsAria': 'Choose featured screenshot',
      'deck.pipLabel': 'Screenshot',

      'strip.fpsLabel': 'Framerate',
      'strip.displayLabel': 'Display',
      'strip.displayValue': 'Up to 4K · 21:9',
      'strip.statesLabel': 'Save states',
      'strip.statesValue': '5 slots (USA)',
      'strip.setupLabel': 'Game input',
      'strip.setupValue': '.wua & Loadiine',

      'features.kicker': 'Key features',
      'features.title': 'Built for smooth, crisp single-screen play',
      'features.lead': 'Tuned for modern monitors, controllers, and high frame rates while preserving the original Wii U feel',

      'features.f1.title': 'Native High Framerate',
      'features.f1.body': "Run on the game's real clock without blend ghosting across 30, 60, 90, 120, 180, 240, Auto, or Unlocked FPS, plus legacy 30 Hz + Blend mode if you prefer.",

      'features.f2.title': 'Visual & Display Upgrades',
      'features.f2.body': 'Scale up to 4K with Dynamic Resolution targeting your chosen FPS, independent shadows (1×–3×), 2× HD Interface textures, and Ultrawide Expand without stretching the UI.',

      'features.f3.title': 'Single-Screen Controls',
      'features.f3.body': 'Full gamepad support in battles, menus, shops, museum, and cutouts with adaptive prompts, on-screen enemy dialogue, and auto-hiding hybrid mouse touch.',

      'features.f4.tag': 'USA CNFE01',
      'features.f4.title': 'Save States',
      'features.f4.body': 'Five full-state slots with automatic backups, preserved paint colors, cross-build compatibility, and direct loading from the Title Screen.',

      'features.f5.tag': 'F1 → QoL',
      'features.f5.title': 'QoL Tab & Optional Cheats',
      'features.f5.body': 'Fast battle card menu, recover unused cards, smart 99-card swap, instant dialogue, and skip intro. Optional cheats (First Strike Wins, Replicas as Real, Full Shop, Free Spin, Scraps 2×–10×) stay off by default.',

      'features.f6.title': 'Easy Setup & RecompLauncher',
      'features.f6.body': 'Pick a Cemu .wua archive or extracted Loadiine folder with no keys needed. RecompLauncher handles setup, live progress, settings, and save backups.',

      'gallery.kicker': 'Screenshots',
      'gallery.title': 'Running natively on Windows x64',
      'gallery.lead': 'Select any screenshot to inspect it full-size with keyboard navigation',
      'gallery.items': [
        {
          title: 'Title Screen Diorama',
          caption: 'Crisp papercraft title screen running at native 120 FPS with HD interface',
          alt: 'Paper Mario: Color Splash title screen papercraft diorama running at 120 FPS in Recolored'
        },
        {
          title: 'Responsive Action Commands',
          caption: '“Excelente” jump timing on a Koopa shell at full native 120 FPS',
          alt: 'Battle action command showing Excelente timing on a Koopa shell at 120 FPS'
        },
        {
          title: 'Single-Screen Card Selection',
          caption: 'Adaptive button prompts (ZL/ZR/A/Y/X) and on-screen enemy battle dialogue',
          alt: 'Single-screen battle card selection with adaptive controller prompts and on-screen enemy dialogue'
        },
        {
          title: 'Papercraft World Map',
          caption: 'Exploring Cherry Lake on the world map at smooth 120 FPS',
          alt: 'Paper Mario: Color Splash papercraft world map at Cherry Lake running at 120 FPS'
        },
        {
          title: 'In-Game F1 Settings Overlay',
          caption: 'Live controls for Native 120 FPS, HD interface, and 1.5× internal resolution',
          alt: 'Recolored F1 settings overlay displaying Native 120 FPS, HD interface, and 1.5x internal resolution'
        }
      ],

      'qs.kicker': 'Quick start',
      'qs.title': 'Requirements & setup',
      'qs.lead': 'Get playing in a few minutes using your own legal copy of Paper Mario: Color Splash',
      'qs.req1.title': 'Windows 10 / 11 x64',
      'qs.req1.body': '64-bit desktop operating system with a writable folder for game data and saves.',
      'qs.req2.title': 'Vulkan GPU & drivers',
      'qs.req2.body': 'A Vulkan-capable graphics card with up-to-date drivers installed.',
      'qs.req3.title': 'Free disk space',
      'qs.req3.body': 'Needed during initial local build; the temporary compiler is removed automatically afterward.',
      'qs.req4.title': 'Your legal game copy',
      'qs.req4.body': 'USA <code>CNFE01</code> or EUR <code>CNFP01</code> with update v16, as a Cemu <code>.wua</code> or Loadiine folder.',

      'qs.tabsAria': 'Installation method',
      'qs.tabLauncher': 'RecompLauncher',
      'qs.recommended': 'Recommended',
      'qs.tabStandalone': 'Standalone Installer',

      'qs.launcher.s1.title': 'Install or open RecompLauncher',
      'qs.launcher.s1.body': 'Get <a href="https://recomplauncher.com/game/recolored" target="_blank" rel="noopener noreferrer">RecompLauncher</a> and select <strong>Recolored</strong> from the library.',
      'qs.launcher.s2.title': 'Point to your game copy',
      'qs.launcher.s2.body': 'Pick your Cemu <code>.wua</code> archive or extracted Loadiine folder (USA <code>CNFE01</code> or EUR <code>CNFP01</code>). Easy Setup validates and builds in the background with live progress.',
      'qs.launcher.s3.title': 'Configure & Play',
      'qs.launcher.s3.body': 'Adjust display, framerate, and QoL options right inside the launcher, with isolated game data, playtime tracking, and automatic save backups.',

      'qs.standalone.s1.title': 'Download & extract the ZIP',
      'qs.standalone.s1.body': 'Download the Windows x64 ZIP (and optionally verify it with <code>SHA256SUMS.txt</code>). Extract the entire archive into a writable folder.',
      'qs.standalone.s2.title': 'Run the launcher & select your game',
      'qs.standalone.s2.body': 'Open <strong>Paper Mario Color Splash Recompiled.exe</strong> and choose either your extracted Loadiine folder or a Cemu <code>.wua</code> archive.',
      'qs.standalone.s3.title': 'Let the local build finish',
      'qs.standalone.s3.body': 'Setup copies verified files into <code>data-pmcs/game/</code>, temporarily downloads the compiler (~182 MiB), compiles locally (several minutes), and cleans up temporary files afterward.',
      'qs.standalone.s4.title': 'Select Play',
      'qs.standalone.s4.body': 'Once confirmed working, you can remove your original extracted dump. Keep <code>data-pmcs/</code> to preserve your game files, saves, and settings.',

      'qs.update.title': 'Updating to a newer release',
      'qs.update.body': 'Close the game, extract the new ZIP into an empty folder, and copy your entire <code>data-pmcs/</code> folder into it. Hold <kbd>Shift</kbd> while opening the new launcher and choose <strong>Update to this release</strong>. Keep your previous folder until your saves load cleanly.',

      'controls.title': 'Controls quick reference',
      'controls.sub': 'Single-screen ready out of the box',
      'controls.c1': 'Settings overlay (FPS, Graphics, Controls, QoL)',
      'controls.c2': 'Pause / Status menu (instant, cursor-free tabs)',
      'controls.c3': 'Advance Card Ready, Color Ready & Flick launch',
      'controls.c4Key': '<kbd>Mouse</kbd>',
      'controls.c4': 'Direct GamePad touch (cursor hides after 2 s)',
      'controls.c5': 'Save state to slots 1–5 (USA, field only)',
      'controls.c6': 'Load slot 1 / slots 2–5 (title screen or same area)',

      'beta.kicker': 'Transparency',
      'beta.title': 'Beta status & FAQ',
      'beta.lead': 'What has been thoroughly verified today and what still needs community playtesting',
      'beta.good.title': 'Well-tested',
      'beta.good.i1': 'Opening areas, Port Prisma, Red & Yellow areas, and early battles',
      'beta.good.i2': 'Native 60–240+ FPS action commands, card painting, and UI timing',
      'beta.good.i3': 'Single-screen controls, adaptive button prompts, and pause menu redesign',
      'beta.good.i4': 'HD interface, independent shadows, Ultrawide Expand, and sun glare fix',
      'beta.wip.title': 'Still needs testing',
      'beta.wip.i1': 'Boss battles, Thing cards, late-game Cutouts, and minigames at 60–240+ FPS',
      'beta.wip.i2': 'Save states are limited to interactive field play (not battles or cutscenes)',
      'beta.wip.i3': 'Some field timing fixes (? blocks, Kiwano Temple, Draggadon) need wider verification',
      'beta.wip.i4': 'Rare partial unpainted enemy surface case after loading a save state',
      'beta.region.title': 'USA vs EUR support',
      'beta.region.colFeature': 'Feature',
      'beta.region.r1': 'Gameplay & High FPS',
      'beta.region.r2': 'HD UI & Ultrawide',
      'beta.region.r3': '.wua & Loadiine setup',
      'beta.region.r4': 'Save States (5 slots)',
      'beta.region.usaOnly': 'USA only',
      'common.yes': 'Yes',

      'faq.q1.q': 'Are game files included in the download?',
      'faq.q1.a': 'No. Recolored contains no copyrighted Nintendo game files, ROMs, keys, shader caches, or compiled game executables. You must supply your own legally dumped copy of Paper Mario: Color Splash to build and run the game locally.',
      'faq.q2.q': 'Which game formats and regions are supported?',
      'faq.q2.a': 'Both USA (<code>CNFE01</code>) and EUR (<code>CNFP01</code>) copies are supported, either as a Cemu <code>.wua</code> archive (with bundled v16 update merged automatically) or as an extracted Loadiine folder containing <code>code/main.rpx</code>, <code>content/</code>, and <code>meta/meta.xml</code> (updated to v16). No console keys are required.',
      'faq.q3.q': 'Why does first-time setup need ~10 GiB and take several minutes?',
      'faq.q3.a': 'Recolored performs static recompilation on your own PC instead of shipping copyrighted binaries. Setup copies and verifies your game data, temporarily downloads the LLVM-MinGW compiler (~182 MiB), compiles the game natively, and removes the temporary compiler and build artifacts automatically once finished.',
      'faq.q4.q': 'What are the Vulkan compatibility profiles (Automatic / Performance / Safe)?',
      'faq.q4.a': 'Available under <strong>F1 → Graphics → GPU (Vulkan) → Vulkan compatibility</strong> (restart required). <strong>Automatic</strong> (default) disables vertex reuse only on NVIDIA GPUs while keeping async compilation active. <strong>Performance</strong> keeps standard settings on every GPU. <strong>Safe</strong> applies conservative defaults on any GPU for troubleshooting crashes or driver issues (note: it can lower FPS and affect external overlays).',
      'faq.q5.q': 'How do I update without losing my saves?',
      'faq.q5.a': 'With RecompLauncher, simply update from the launcher — your data and save backups stay managed automatically. For standalone installs, close the game, extract the new ZIP into an empty folder, copy your entire <code>data-pmcs/</code> folder over, hold <kbd>Shift</kbd> while opening the launcher, and choose <strong>Update to this release</strong>.',
      'faq.q6.q': 'Which operating systems are supported?',
      'faq.q6.a': 'Official prebuilt packages target Windows 10 and Windows 11 (x64) with a Vulkan-capable GPU and current drivers. Linux and macOS builds are not officially packaged in this beta.',

      'footer.disclaimer': 'No copyrighted Nintendo files, ROMs, keys, or compiled game executables are distributed by this project. Recolored is an independent, non-commercial preservation and compatibility effort licensed under MPL-2.0 and is not affiliated with Nintendo. Paper Mario: Color Splash is a trademark of Nintendo.',
      'footer.creditsTitle': 'Credits & Upstream',
      'footer.roleMaintainer': 'Recolored',
      'footer.roleEngine': 'Core engine',
      'footer.linksTitle': 'Project & Libraries',
      'footer.releases': 'Latest release',
      'footer.licenseLink': 'MPL-2.0 License',
      'footer.libs': 'Built with SDL3, Dear ImGui, LZ4, xxHash, Vulkan, glslang, and llvm-mingw.',

      'lightbox.close': 'Close gallery',
      'lightbox.prev': 'Previous screenshot',
      'lightbox.next': 'Next screenshot'
    },

    es: {
      pageTitle: 'Recolored — Paper Mario: Color Splash Recompiled',
      metaDescription: 'Recolored es una recompilación estática nativa para Windows x64 + Vulkan de Paper Mario: Color Splash con 30–240+ FPS, interfaz HD, soporte ultrawide, controles de una sola pantalla y save states',
      skip: 'Saltar al contenido',
      'brand.logoAlt': 'Emblema de Baldo para Recolored',
      'nav.homeAria': 'Inicio de Recolored',
      'nav.primaryAria': 'Navegación principal',
      'nav.mobileAria': 'Navegación móvil',
      'nav.langAria': 'Idioma',
      'nav.githubAria': 'Repositorio en GitHub',
      'nav.menuOpen': 'Abrir menú',
      'nav.menuClose': 'Cerrar menú',
      'nav.features': 'Características',
      'nav.gallery': 'Galería',
      'nav.quickstart': 'Inicio rápido',
      'nav.faq': 'FAQ',

      'theme.toDark': 'Cambiar a modo oscuro',
      'theme.toLight': 'Cambiar a modo claro',

      'hero.title': 'Paper Mario: <span class="title-highlight">Color Splash</span>, recompilado para PC',
      'hero.subtitle': 'Recompilación estática nativa con 30–240+ FPS, interfaz HD, modo Expand ultrawide, controles de una sola pantalla y save states',
      'hero.downloadCta': 'Descargar para Windows x64',
      'hero.launcherCta': 'RecompLauncher',
      'hero.githubLink': 'Repositorio en GitHub',
      'hero.gameNotice': 'Requiere copia legal propia (CNFE01 / CNFP01 + v16)',
      'hero.shotAria': 'Ver captura a tamaño completo',

      'deck.aria': 'Capturas destacadas',
      'deck.pipsAria': 'Elegir captura destacada',
      'deck.pipLabel': 'Captura',

      'strip.fpsLabel': 'Tasa de FPS',
      'strip.displayLabel': 'Pantalla',
      'strip.displayValue': 'Hasta 4K · 21:9',
      'strip.statesLabel': 'Save states',
      'strip.statesValue': '5 ranuras (USA)',
      'strip.setupLabel': 'Formato',
      'strip.setupValue': '.wua y Loadiine',

      'features.kicker': 'Características',
      'features.title': 'Pensado para jugar fluido y nítido en una sola pantalla',
      'features.lead': 'Ajustado para monitores modernos, mandos y altos FPS conservando la esencia original de Wii U',

      'features.f1.title': 'Altos FPS nativos',
      'features.f1.body': 'Funciona con el reloj real del juego sin ghosting por mezcla en 30, 60, 90, 120, 180, 240, Auto o Desbloqueado, manteniendo también el modo clásico 30 Hz + Blend.',

      'features.f2.title': 'Mejoras visuales y pantalla',
      'features.f2.body': 'Escala hasta 4K con Resolución Dinámica enfocada en tus FPS objetivo, sombras independientes (1×–3×), interfaz HD 2× y modo Expand ultrawide sin deformar el HUD.',

      'features.f3.title': 'Controles en una sola pantalla',
      'features.f3.body': 'Control total con mando en combates, menús, tiendas, museo y recortes, iconos adaptativos, diálogo enemigo en pantalla y ratón táctil híbrido.',

      'features.f4.tag': 'USA CNFE01',
      'features.f4.title': 'Save States',
      'features.f4.body': 'Cinco ranuras completas con respaldos automáticos, colores de pintura intactos, compatibilidad entre compilaciones y carga desde la pantalla de título.',

      'features.f5.tag': 'F1 → QoL',
      'features.f5.title': 'Pestaña QoL y cheats opcionales',
      'features.f5.body': 'Menú rápido de cartas, recuperar cartas no usadas, intercambio con 99 cartas, texto instantáneo y saltar intro. Los cheats (Primer golpe gana, Réplicas reales, Tienda completa, Ruleta gratis, Trozos 2×–10×) vienen desactivados.',

      'features.f6.title': 'Fácil instalación y RecompLauncher',
      'features.f6.body': 'Elige un archivo .wua de Cemu o carpeta Loadiine sin claves. RecompLauncher gestiona instalación, progreso en vivo, ajustes y respaldos.',

      'gallery.kicker': 'Capturas',
      'gallery.title': 'Corriendo de forma nativa en Windows x64',
      'gallery.lead': 'Pulsa cualquier captura para verla a tamaño completo y navegar con el teclado',
      'gallery.items': [
        {
          title: 'Diorama de pantalla de título',
          caption: 'Pantalla de título de papel a 120 FPS nativos con interfaz HD',
          alt: 'Pantalla de título de Paper Mario: Color Splash corriendo a 120 FPS en Recolored'
        },
        {
          title: 'Comandos de acción precisos',
          caption: 'Salto “Excelente” sobre un caparazón de Koopa a 120 FPS nativos',
          alt: 'Comando de acción Excelente al saltar sobre un Koopa a 120 FPS'
        },
        {
          title: 'Selección de cartas en una pantalla',
          caption: 'Iconos adaptativos (ZL/ZR/A/Y/X) y diálogo enemigo visible en batalla',
          alt: 'Selección de cartas en una sola pantalla con iconos adaptativos y diálogo enemigo'
        },
        {
          title: 'Mapa del mundo de papel',
          caption: 'Explorando Lago Cereza en el mapa del mundo a 120 FPS fluidos',
          alt: 'Mapa del mundo de Paper Mario: Color Splash en Lago Cereza a 120 FPS'
        },
        {
          title: 'Menú de ajustes F1 en juego',
          caption: 'Opciones en vivo: 120 FPS nativos, interfaz HD y resolución interna 1.5×',
          alt: 'Menú F1 de Recolored mostrando 120 FPS nativos, interfaz HD y resolución interna 1.5x'
        }
      ],

      'qs.kicker': 'Inicio rápido',
      'qs.title': 'Requisitos e instalación',
      'qs.lead': 'Empieza a jugar en unos minutos con tu propia copia legal de Paper Mario: Color Splash',
      'qs.req1.title': 'Windows 10 / 11 x64',
      'qs.req1.body': 'Sistema operativo de 64 bits con una carpeta con permisos de escritura para datos y partidas.',
      'qs.req2.title': 'GPU Vulkan y controladores',
      'qs.req2.body': 'Una tarjeta gráfica compatible con Vulkan y controladores actualizados.',
      'qs.req3.title': 'Espacio libre en disco',
      'qs.req3.body': 'Necesario durante la compilación inicial; el compilador temporal se elimina automáticamente al terminar.',
      'qs.req4.title': 'Tu copia legal del juego',
      'qs.req4.body': 'USA <code>CNFE01</code> o EUR <code>CNFP01</code> con actualización v16, en <code>.wua</code> de Cemu o carpeta Loadiine.',

      'qs.tabsAria': 'Método de instalación',
      'qs.tabLauncher': 'RecompLauncher',
      'qs.recommended': 'Recomendado',
      'qs.tabStandalone': 'Instalador independiente',

      'qs.launcher.s1.title': 'Instala o abre RecompLauncher',
      'qs.launcher.s1.body': 'Descarga <a href="https://recomplauncher.com/game/recolored" target="_blank" rel="noopener noreferrer">RecompLauncher</a> y selecciona <strong>Recolored</strong> en la biblioteca.',
      'qs.launcher.s2.title': 'Selecciona tu copia del juego',
      'qs.launcher.s2.body': 'Elige tu archivo <code>.wua</code> de Cemu o carpeta Loadiine extraída (USA <code>CNFE01</code> o EUR <code>CNFP01</code>). Easy Setup valida y compila en segundo plano mostrando el progreso.',
      'qs.launcher.s3.title': 'Configura y juega',
      'qs.launcher.s3.body': 'Ajusta pantalla, FPS y opciones QoL directamente desde el launcher, con datos aislados, registro de tiempo jugado y respaldos automáticos.',

      'qs.standalone.s1.title': 'Descarga y extrae el ZIP',
      'qs.standalone.s1.body': 'Descarga el ZIP para Windows x64 (opcionalmente compruébalo con <code>SHA256SUMS.txt</code>). Extrae todo el archivo en una carpeta con permisos de escritura.',
      'qs.standalone.s2.title': 'Abre el lanzador y elige tu juego',
      'qs.standalone.s2.body': 'Ejecuta <strong>Paper Mario Color Splash Recompiled.exe</strong> y selecciona tu carpeta Loadiine extraída o un archivo <code>.wua</code> de Cemu.',
      'qs.standalone.s3.title': 'Espera a que finalice la compilación',
      'qs.standalone.s3.body': 'El asistente copia y verifica los archivos en <code>data-pmcs/game/</code>, descarga temporalmente el compilador (~182 MiB), compila en tu equipo (varios minutos) y limpia los temporales al terminar.',
      'qs.standalone.s4.title': 'Pulsa Play',
      'qs.standalone.s4.body': 'Cuando confirmes que arranca, puedes borrar tu copia extraída original. Conserva <code>data-pmcs/</code> para mantener el juego, tus partidas y ajustes.',

      'qs.update.title': 'Cómo actualizar a una versión nueva',
      'qs.update.body': 'Cierra el juego, extrae el ZIP nuevo en una carpeta vacía y copia dentro toda tu carpeta <code>data-pmcs/</code>. Mantén pulsada <kbd>Shift</kbd> al abrir el nuevo lanzador y elige <strong>Update to this release</strong>. Conserva la instalación anterior hasta verificar tus partidas.',

      'controls.title': 'Referencia rápida de controles',
      'controls.sub': 'Listo para jugar en una sola pantalla',
      'controls.c1': 'Overlay de ajustes (FPS, Gráficos, Controles, QoL)',
      'controls.c2': 'Menú de pausa / Estado (instantáneo y sin cursor)',
      'controls.c3': 'Avanzar Carta lista, Color listo y lanzamiento',
      'controls.c4Key': '<kbd>Ratón</kbd>',
      'controls.c4': 'Toque directo en GamePad (se oculta tras 2 s)',
      'controls.c5': 'Guardar estado en ranuras 1–5 (USA, solo campo)',
      'controls.c6': 'Cargar ranura 1 / ranuras 2–5 (título o mismo mapa)',

      'beta.kicker': 'Transparencia',
      'beta.title': 'Estado de la beta y preguntas frecuentes',
      'beta.lead': 'Lo que ya está bien probado y lo que aún necesita más pruebas de la comunidad',
      'beta.good.title': 'Bien probado',
      'beta.good.i1': 'Inicio del juego, Puerto Prisma, zonas Roja y Amarilla y primeros combates',
      'beta.good.i2': 'Comandos de acción, pintado de cartas y tiempos de UI a 60–240+ FPS nativos',
      'beta.good.i3': 'Controles de una pantalla, iconos adaptativos y rediseño del menú de pausa',
      'beta.good.i4': 'Interfaz HD, sombras independientes, modo Expand ultrawide y brillo solar',
      'beta.wip.title': 'Aún necesita pruebas',
      'beta.wip.i1': 'Jefes, cartas Cosa, recortes avanzados y minijuegos a 60–240+ FPS',
      'beta.wip.i2': 'Save states limitados a exploración interactiva (no en batallas ni cinemáticas)',
      'beta.wip.i3': 'Algunos ajustes de campo (bloques ?, Templo Kiwano, Draggadon) por confirmar',
      'beta.wip.i4': 'Caso poco frecuente de enemigo parcialmente sin pintar tras cargar save state',
      'beta.region.title': 'Soporte USA vs EUR',
      'beta.region.colFeature': 'Función',
      'beta.region.r1': 'Juego y altos FPS',
      'beta.region.r2': 'Interfaz HD y ultrawide',
      'beta.region.r3': 'Instalación .wua y Loadiine',
      'beta.region.r4': 'Save States (5 ranuras)',
      'beta.region.usaOnly': 'Solo USA',
      'common.yes': 'Sí',

      'faq.q1.q': '¿La descarga incluye archivos del juego?',
      'faq.q1.a': 'No. Recolored no contiene archivos protegidos de Nintendo, ROMs, claves, cachés de shaders ni ejecutables compilados del juego. Debes aportar tu propia copia legal de Paper Mario: Color Splash para compilar y jugar.',
      'faq.q2.q': '¿Qué formatos y regiones son compatibles?',
      'faq.q2.a': 'Admite copias USA (<code>CNFE01</code>) y EUR (<code>CNFP01</code>), tanto en archivo <code>.wua</code> de Cemu (fusiona automáticamente la actualización v16) como en carpeta Loadiine extraída con <code>code/main.rpx</code>, <code>content/</code> y <code>meta/meta.xml</code> (actualizada a v16). No necesita claves de consola.',
      'faq.q3.q': '¿Por qué la primera instalación necesita ~10 GiB y tarda varios minutos?',
      'faq.q3.a': 'Recolored realiza recompilación estática en tu propio equipo en lugar de distribuir binarios protegidos. El asistente copia y verifica tus archivos, descarga temporalmente LLVM-MinGW (~182 MiB), compila de forma nativa y elimina automáticamente el compilador y archivos temporales al terminar.',
      'faq.q4.q': '¿Qué son los perfiles de compatibilidad Vulkan (Automatic / Performance / Safe)?',
      'faq.q4.a': 'Se encuentran en <strong>F1 → Graphics → GPU (Vulkan) → Vulkan compatibility</strong> (requiere reiniciar). <strong>Automatic</strong> (predeterminado) desactiva la reutilización de vértices solo en GPUs NVIDIA manteniendo compilación asíncrona. <strong>Performance</strong> mantiene los ajustes habituales en cualquier GPU. <strong>Safe</strong> usa valores conservadores para depurar cierres o fallos de driver (puede reducir FPS y afectar overlays externos).',
      'faq.q5.q': '¿Cómo actualizo sin perder mis partidas?',
      'faq.q5.a': 'Con RecompLauncher basta con actualizar desde el launcher: tus datos y respaldos se gestionan automáticamente. En instalación independiente, cierra el juego, extrae el ZIP nuevo en una carpeta vacía, copia tu carpeta <code>data-pmcs/</code> completa, mantén pulsada <kbd>Shift</kbd> al abrir el lanzador y selecciona <strong>Update to this release</strong>.',
      'faq.q6.q': '¿Qué sistemas operativos son compatibles?',
      'faq.q6.a': 'Los paquetes oficiales apuntan a Windows 10 y Windows 11 (x64) con GPU compatible con Vulkan y controladores actualizados. Esta beta no incluye paquetes oficiales para Linux ni macOS.',

      'footer.disclaimer': 'Este proyecto no distribuye archivos protegidos de Nintendo, ROMs, claves ni ejecutables compilados del juego. Recolored es un proyecto independiente y no comercial de preservación y compatibilidad bajo licencia MPL-2.0, sin afiliación con Nintendo. Paper Mario: Color Splash es marca registrada de Nintendo.',
      'footer.creditsTitle': 'Créditos y origen',
      'footer.roleMaintainer': 'Recolored',
      'footer.roleEngine': 'Motor base',
      'footer.linksTitle': 'Proyecto y librerías',
      'footer.releases': 'Última versión',
      'footer.licenseLink': 'Licencia MPL-2.0',
      'footer.libs': 'Construido con SDL3, Dear ImGui, LZ4, xxHash, Vulkan, glslang y llvm-mingw.',

      'lightbox.close': 'Cerrar galería',
      'lightbox.prev': 'Captura anterior',
      'lightbox.next': 'Captura siguiente'
    }
  };

  var state = {
    lang: 'en',
    theme: 'light',
    release: {
      version: DEFAULT_VERSION,
      downloadUrl: DEFAULT_RELEASE_PAGE,
      checksumsUrl: DEFAULT_CHECKSUMS_URL,
      sizeBytes: DEFAULT_SIZE_BYTES
    },
    deckIndex: 0,
    deckPaused: false,
    deckTimer: null,
    deckRemainingMs: DECK_INTERVAL_MS,
    deckStartedAt: 0,
    deckReasons: { hover: false, focus: false, lightbox: false, hidden: false },
    lightboxIndex: 0,
    lightboxOpener: null,
    scrollRaf: 0
  };

  var deckController = null;

  function prefersReducedMotion() {
    return window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }

  function getNested(dict, key) {
    if (Object.prototype.hasOwnProperty.call(dict, key)) {
      return dict[key];
    }
    var match = /^gallery\.items\.(\d+)\.(title|caption|alt)$/.exec(key);
    if (match) {
      var list = dict['gallery.items'];
      var item = Array.isArray(list) ? list[parseInt(match[1], 10)] : null;
      return item ? item[match[2]] : undefined;
    }
    var parts = key.split('.');
    var cur = dict;
    for (var i = 0; i < parts.length; i++) {
      if (cur == null || typeof cur !== 'object') return undefined;
      cur = cur[parts[i]];
    }
    return cur;
  }

  function formatMiB(bytes, lang) {
    if (!bytes || bytes <= 0) return '';
    var num = (bytes / (1024 * 1024)).toFixed(1);
    if (lang === 'es') {
      num = num.replace('.', ',');
    }
    return num + ' MiB';
  }

  function updateThemeButtonLabel() {
    var btn = document.getElementById('theme-toggle');
    if (!btn) return;
    var dict = I18N[state.lang];
    var label = state.theme === 'dark' ? dict['theme.toLight'] : dict['theme.toDark'];
    btn.setAttribute('aria-label', label);
    btn.setAttribute('title', label);
  }

  function applyTheme(theme, persist) {
    var target = theme === 'dark' ? 'dark' : 'light';
    state.theme = target;
    document.documentElement.dataset.theme = target;

    var metaTheme = document.querySelector('meta[name="theme-color"]');
    if (metaTheme) {
      metaTheme.setAttribute('content', target === 'dark' ? '#17151C' : '#F7F3EA');
    }

    updateThemeButtonLabel();

    if (persist) {
      try {
        window.localStorage.setItem(THEME_STORAGE_KEY, target);
      } catch (_) {}
    }
  }

  function setupThemeToggle() {
    var initial = document.documentElement.dataset.theme === 'dark' ? 'dark' : 'light';
    applyTheme(initial, false);

    var btn = document.getElementById('theme-toggle');
    if (btn) {
      btn.addEventListener('click', function () {
        applyTheme(state.theme === 'dark' ? 'light' : 'dark', true);
      });
    }

    if (window.matchMedia) {
      var mq = window.matchMedia('(prefers-color-scheme: dark)');
      var onChange = function (ev) {
        try {
          var saved = window.localStorage.getItem(THEME_STORAGE_KEY);
          if (saved === 'dark' || saved === 'light') return;
        } catch (_) {}
        applyTheme(ev.matches ? 'dark' : 'light', false);
      };
      if (typeof mq.addEventListener === 'function') {
        mq.addEventListener('change', onChange);
      } else if (typeof mq.addListener === 'function') {
        mq.addListener(onChange);
      }
    }
  }

  function updateReleaseUI() {
    var badge = document.getElementById('version-badge');
    var downloadBtn = document.getElementById('download-btn');
    var downloadMeta = document.getElementById('download-meta');
    var checksumsLink = document.getElementById('checksums-link');

    if (badge) {
      badge.textContent = state.release.version;
      badge.href = state.release.downloadUrl && state.release.downloadUrl.indexOf('/releases/download/') !== -1
        ? state.release.downloadUrl.replace(/\/download\/([^/]+)\/.*$/, '/tag/$1')
        : DEFAULT_RELEASE_PAGE;
    }

    if (downloadBtn) {
      downloadBtn.href = state.release.downloadUrl || DEFAULT_RELEASE_PAGE;
    }

    if (downloadMeta) {
      var sizeStr = formatMiB(state.release.sizeBytes, state.lang);
      downloadMeta.textContent = sizeStr
        ? state.release.version + ' · ' + sizeStr
        : state.release.version;
    }

    if (checksumsLink) {
      checksumsLink.href = state.release.checksumsUrl || DEFAULT_CHECKSUMS_URL;
    }
  }

  function updateDeckCopy() {
    var items = I18N[state.lang]['gallery.items'];
    var item = items[state.deckIndex] || items[0];
    var img = document.getElementById('deck-img');
    var title = document.getElementById('deck-title');
    var caption = document.getElementById('deck-caption');
    var tag = document.getElementById('deck-index-tag');
    var card = document.getElementById('deck-card');
    var deck = document.getElementById('hero-deck');

    if (deck) {
      deck.setAttribute('data-slide-color', DECK_COLORS[state.deckIndex % DECK_COLORS.length]);
    }
    if (img) img.alt = item.alt;
    if (title) title.textContent = item.title;
    if (caption) caption.textContent = item.caption;
    if (tag) tag.textContent = (state.deckIndex + 1) + ' / ' + GALLERY_ASSETS.length;
    if (card) {
      card.setAttribute('aria-label', I18N[state.lang]['hero.shotAria'] + ': ' + item.title);
    }

    var pips = document.querySelectorAll('.deck-pip');
    for (var i = 0; i < pips.length; i++) {
      var active = i === state.deckIndex;
      pips[i].classList.toggle('is-active', active);
      pips[i].setAttribute('aria-label', I18N[state.lang]['deck.pipLabel'] + ' ' + (i + 1) + ' — ' + items[i].title);
      if (active) {
        pips[i].setAttribute('aria-current', 'true');
      } else {
        pips[i].removeAttribute('aria-current');
      }
    }
  }

  function updateLightboxContent(animateSwap) {
    var items = I18N[state.lang]['gallery.items'];
    var item = items[state.lightboxIndex] || items[0];
    var img = document.getElementById('lightbox-img');
    var title = document.getElementById('lightbox-title');
    var caption = document.getElementById('lightbox-caption');
    var counter = document.getElementById('lightbox-counter');

    if (img) {
      img.src = GALLERY_ASSETS[state.lightboxIndex];
      img.alt = item.alt;
      if (animateSwap && !prefersReducedMotion()) {
        img.classList.remove('is-swapping');
        void img.offsetWidth;
        img.classList.add('is-swapping');
      }
    }
    if (title) title.textContent = item.title;
    if (caption) caption.textContent = item.caption;
    if (counter) counter.textContent = (state.lightboxIndex + 1) + ' / ' + GALLERY_ASSETS.length;
  }

  function applyLanguage(lang) {
    var target = lang === 'es' ? 'es' : 'en';
    var dict = I18N[target];
    state.lang = target;

    document.documentElement.lang = target;
    document.title = dict.pageTitle;

    var metaDesc = document.querySelector('meta[name="description"]');
    if (metaDesc) metaDesc.setAttribute('content', dict.metaDescription);

    var textNodes = document.querySelectorAll('[data-i18n]');
    for (var i = 0; i < textNodes.length; i++) {
      var el = textNodes[i];
      var val = getNested(dict, el.getAttribute('data-i18n'));
      if (typeof val === 'string') {
        el.textContent = val;
      }
    }

    var htmlNodes = document.querySelectorAll('[data-i18n-html]');
    for (var j = 0; j < htmlNodes.length; j++) {
      var hEl = htmlNodes[j];
      var hVal = getNested(dict, hEl.getAttribute('data-i18n-html'));
      if (typeof hVal === 'string') {
        hEl.innerHTML = hVal;
      }
    }

    var ariaNodes = document.querySelectorAll('[data-i18n-aria]');
    for (var k = 0; k < ariaNodes.length; k++) {
      var aEl = ariaNodes[k];
      var aVal = getNested(dict, aEl.getAttribute('data-i18n-aria'));
      if (typeof aVal === 'string') {
        aEl.setAttribute('aria-label', aVal);
      }
    }

    var altNodes = document.querySelectorAll('[data-i18n-alt]');
    for (var m = 0; m < altNodes.length; m++) {
      var mEl = altNodes[m];
      var mVal = getNested(dict, mEl.getAttribute('data-i18n-alt'));
      if (typeof mVal === 'string') {
        mEl.setAttribute('alt', mVal);
      }
    }

    var langButtons = document.querySelectorAll('.lang-btn');
    for (var b = 0; b < langButtons.length; b++) {
      var active = langButtons[b].getAttribute('data-lang') === target;
      langButtons[b].classList.toggle('is-active', active);
      langButtons[b].setAttribute('aria-pressed', active ? 'true' : 'false');
    }

    var menuToggle = document.getElementById('menu-toggle');
    if (menuToggle) {
      var isOpen = menuToggle.getAttribute('aria-expanded') === 'true';
      menuToggle.setAttribute('aria-label', dict[isOpen ? 'nav.menuClose' : 'nav.menuOpen']);
    }

    updateThemeButtonLabel();
    updateReleaseUI();
    updateDeckCopy();

    var lb = document.getElementById('lightbox');
    if (lb && !lb.hidden) {
      updateLightboxContent(false);
    }
  }

  function detectInitialLanguage() {
    try {
      var params = new URLSearchParams(window.location.search);
      var qLang = params.get('lang');
      if (qLang === 'en' || qLang === 'es') return qLang;
    } catch (_) {}

    try {
      var saved = window.localStorage.getItem(LANG_STORAGE_KEY);
      if (saved === 'en' || saved === 'es') return saved;
    } catch (_) {}

    return 'en';
  }

  function persistLanguage(lang) {
    try {
      window.localStorage.setItem(LANG_STORAGE_KEY, lang);
    } catch (_) {}
  }

  function isTrustedUrl(url) {
    return typeof url === 'string' && url.indexOf(TRUSTED_URL_PREFIX) === 0;
  }

  function parseReleasePayload(data) {
    if (!data || typeof data !== 'object' || typeof data.tag_name !== 'string') {
      return null;
    }

    var assets = Array.isArray(data.assets) ? data.assets : [];
    var zipAsset = null;
    var sumsAsset = null;

    for (var i = 0; i < assets.length; i++) {
      var asset = assets[i];
      if (!asset || typeof asset.name !== 'string') continue;
      if (asset.name.toLowerCase().endsWith('-windows-x86_64.zip')) {
        zipAsset = asset;
      } else if (!zipAsset && asset.name.toLowerCase().endsWith('.zip')) {
        zipAsset = asset;
      } else if (asset.name === 'SHA256SUMS.txt') {
        sumsAsset = asset;
      }
    }

    var downloadUrl = zipAsset && isTrustedUrl(zipAsset.browser_download_url)
      ? zipAsset.browser_download_url
      : (isTrustedUrl(data.html_url) ? data.html_url : DEFAULT_RELEASE_PAGE);

    var checksumsUrl = sumsAsset && isTrustedUrl(sumsAsset.browser_download_url)
      ? sumsAsset.browser_download_url
      : DEFAULT_CHECKSUMS_URL;

    return {
      version: data.tag_name,
      downloadUrl: downloadUrl,
      checksumsUrl: checksumsUrl,
      sizeBytes: zipAsset && typeof zipAsset.size === 'number' ? zipAsset.size : 0
    };
  }

  function loadLatestRelease() {
    var cached = null;
    try {
      var raw = window.sessionStorage.getItem(RELEASE_CACHE_KEY);
      if (raw) {
        var parsed = JSON.parse(raw);
        if (parsed && parsed.ts && (Date.now() - parsed.ts < RELEASE_CACHE_TTL_MS) && parsed.release) {
          cached = parsed.release;
        }
      }
    } catch (_) {}

    if (cached && cached.version) {
      state.release = cached;
      updateReleaseUI();
      return;
    }

    if (typeof window.fetch !== 'function') return;

    var controller = typeof window.AbortController === 'function' ? new AbortController() : null;
    var timer = controller ? window.setTimeout(function () {
      controller.abort();
    }, RELEASE_TIMEOUT_MS) : null;

    window.fetch(API_URL, {
      headers: { Accept: 'application/vnd.github+json' },
      signal: controller ? controller.signal : undefined
    })
      .then(function (res) {
        if (!res.ok) return null;
        return res.json();
      })
      .then(function (data) {
        var release = parseReleasePayload(data);
        if (!release) return;
        state.release = release;
        updateReleaseUI();
        try {
          window.sessionStorage.setItem(RELEASE_CACHE_KEY, JSON.stringify({
            ts: Date.now(),
            release: release
          }));
        } catch (_) {}
      })
      .catch(function () {
        // Silent fallback to static v0.2.1-beta release info
      })
      .finally(function () {
        if (timer) window.clearTimeout(timer);
      });
  }

  /* Smooth anchor scrolling (fixes sticky #top bug) */
  function cancelSmoothScroll() {
    if (state.scrollRaf) {
      window.cancelAnimationFrame(state.scrollRaf);
      state.scrollRaf = 0;
    }
  }

  function smoothScrollToY(targetY) {
    cancelSmoothScroll();
    var startY = window.scrollY || window.pageYOffset || 0;
    var distance = targetY - startY;

    if (Math.abs(distance) < 2 || prefersReducedMotion()) {
      window.scrollTo(0, targetY);
      return;
    }

    var startTime = performance.now();

    function easeInOutCubic(t) {
      return t < 0.5 ? 4 * t * t * t : 1 - Math.pow(-2 * t + 2, 3) / 2;
    }

    function step(now) {
      var elapsed = now - startTime;
      var t = Math.min(1, elapsed / SCROLL_DURATION_MS);
      window.scrollTo(0, startY + distance * easeInOutCubic(t));
      if (t < 1) {
        state.scrollRaf = window.requestAnimationFrame(step);
      } else {
        state.scrollRaf = 0;
      }
    }

    state.scrollRaf = window.requestAnimationFrame(step);
  }

  function setupSmoothScrollAndSpy() {
    var header = document.querySelector('.site-header');
    var drawer = document.getElementById('mobile-drawer');
    var toggle = document.getElementById('menu-toggle');

    window.addEventListener('wheel', cancelSmoothScroll, { passive: true });
    window.addEventListener('touchstart', cancelSmoothScroll, { passive: true });

    document.addEventListener('click', function (ev) {
      var link = ev.target && ev.target.closest('a[href^="#"]');
      if (!link) return;
      var hash = link.getAttribute('href');
      if (!hash || hash === '#') return;

      var targetEl = hash === '#top' ? document.getElementById('top') : document.querySelector(hash);
      if (!targetEl && hash !== '#top') return;

      ev.preventDefault();

      if (drawer && !drawer.hidden && toggle) {
        drawer.hidden = true;
        toggle.setAttribute('aria-expanded', 'false');
        toggle.setAttribute('aria-label', I18N[state.lang]['nav.menuOpen']);
      }

      var headerHeight = header ? header.offsetHeight : 64;
      var destY = hash === '#top'
        ? 0
        : Math.max(0, targetEl.getBoundingClientRect().top + (window.scrollY || 0) - headerHeight - 12);

      smoothScrollToY(destY);

      try {
        var newUrl = hash === '#top'
          ? window.location.pathname + window.location.search
          : window.location.pathname + window.location.search + hash;
        window.history.replaceState(null, '', newUrl);
      } catch (_) {}
    });

    // Scroll-spy for nav Color Splash paint underlines
    var sections = ['features', 'gallery', 'quickstart', 'faq']
      .map(function (id) { return document.getElementById(id); })
      .filter(Boolean);
    var navLinks = Array.prototype.slice.call(document.querySelectorAll('#site-nav a[href^="#"], #mobile-drawer a[href^="#"]'));

    function setActiveNav(activeId) {
      for (var i = 0; i < navLinks.length; i++) {
        var href = navLinks[i].getAttribute('href');
        navLinks[i].classList.toggle('is-active', activeId && href === '#' + activeId);
      }
    }

    if (typeof window.IntersectionObserver !== 'function' || sections.length === 0) return;

    var visibleRatios = {};
    var spy = new IntersectionObserver(function (entries) {
      for (var i = 0; i < entries.length; i++) {
        visibleRatios[entries[i].target.id] = entries[i].isIntersecting ? entries[i].intersectionRatio : 0;
      }
      if ((window.scrollY || 0) < 120) {
        setActiveNav('');
        return;
      }
      var bestId = '';
      var bestScore = 0;
      for (var j = 0; j < sections.length; j++) {
        var id = sections[j].id;
        var score = visibleRatios[id] || 0;
        if (score > bestScore) {
          bestScore = score;
          bestId = id;
        }
      }
      if (bestId) setActiveNav(bestId);
    }, {
      rootMargin: '-22% 0px -48% 0px',
      threshold: [0, 0.15, 0.35, 0.6]
    });

    for (var s = 0; s < sections.length; s++) {
      spy.observe(sections[s]);
    }

    window.addEventListener('scroll', function () {
      if ((window.scrollY || 0) < 120) setActiveNav('');
    }, { passive: true });
  }

  function setupScrollReveal() {
    var nodes = document.querySelectorAll('.reveal');
    if (nodes.length === 0) return;

    if (prefersReducedMotion() || typeof window.IntersectionObserver !== 'function') {
      for (var i = 0; i < nodes.length; i++) {
        nodes[i].classList.add('is-revealed');
      }
      return;
    }

    var observer = new IntersectionObserver(function (entries) {
      var batchIdx = 0;
      for (var i = 0; i < entries.length; i++) {
        var entry = entries[i];
        if (!entry.isIntersecting) continue;
        var el = entry.target;
        el.style.setProperty('--reveal-delay', Math.min(batchIdx, 5) * 45 + 'ms');
        el.classList.add('is-revealed');
        observer.unobserve(el);
        batchIdx++;
      }
    }, {
      rootMargin: '0px 0px -40px 0px',
      threshold: 0.08
    });

    for (var j = 0; j < nodes.length; j++) {
      var rect = nodes[j].getBoundingClientRect();
      if (rect.top < window.innerHeight * 0.96) {
        nodes[j].classList.add('is-revealed');
      } else {
        observer.observe(nodes[j]);
      }
    }
  }

  /* Hero 8-Second Auto-Rotating Battle Card Deck */
  function setupHeroDeck(openLightboxAt) {
    var deck = document.getElementById('hero-deck');
    var cardBtn = document.getElementById('deck-card');
    var img = document.getElementById('deck-img');
    var ghost = document.getElementById('deck-ghost');
    var progressFill = document.getElementById('deck-progress-fill');
    var prevBtn = document.getElementById('deck-prev');
    var nextBtn = document.getElementById('deck-next');

    if (!deck || !cardBtn || !img || !ghost || !progressFill) return null;

    // Warm image cache for smooth flick transitions
    function preloadAll() {
      for (var i = 0; i < GALLERY_ASSETS.length; i++) {
        var im = new Image();
        im.src = GALLERY_ASSETS[i];
      }
    }
    if (document.readyState === 'complete') {
      preloadAll();
    } else {
      window.addEventListener('load', preloadAll, { once: true });
    }

    function isPaused() {
      var r = state.deckReasons;
      return r.hover || r.focus || r.lightbox || r.hidden;
    }

    function restartProgressBar() {
      progressFill.classList.remove('is-running');
      void progressFill.offsetWidth;
      progressFill.classList.add('is-running');
    }

    function clearTimer() {
      if (state.deckTimer) {
        window.clearTimeout(state.deckTimer);
        state.deckTimer = null;
      }
    }

    function scheduleNext(delayMs) {
      clearTimer();
      state.deckRemainingMs = Math.max(0, delayMs);
      if (isPaused()) return;
      state.deckStartedAt = performance.now();
      state.deckTimer = window.setTimeout(function () {
        goTo(state.deckIndex + 1, 'next');
      }, state.deckRemainingMs);
    }

    function syncPauseState() {
      var pausedNow = isPaused();
      if (pausedNow === state.deckPaused) return;
      state.deckPaused = pausedNow;
      deck.setAttribute('data-paused', pausedNow ? 'true' : 'false');

      if (pausedNow) {
        if (state.deckTimer) {
          var elapsed = performance.now() - state.deckStartedAt;
          state.deckRemainingMs = Math.max(200, state.deckRemainingMs - elapsed);
          clearTimer();
        }
      } else {
        scheduleNext(state.deckRemainingMs);
      }
    }

    function goTo(targetIdx, direction) {
      var nextIdx = (targetIdx + GALLERY_ASSETS.length) % GALLERY_ASSETS.length;
      if (nextIdx === state.deckIndex) {
        restartProgressBar();
        scheduleNext(DECK_INTERVAL_MS);
        return;
      }

      var prevSrc = GALLERY_ASSETS[state.deckIndex];
      state.deckIndex = nextIdx;

      if (!prefersReducedMotion()) {
        ghost.src = prevSrc;
        ghost.classList.remove('is-flicking-next', 'is-flicking-prev');
        void ghost.offsetWidth;
        ghost.classList.add(direction === 'prev' ? 'is-flicking-prev' : 'is-flicking-next');

        img.classList.remove('is-entering');
        img.src = GALLERY_ASSETS[nextIdx];
        void img.offsetWidth;
        img.classList.add('is-entering');
      } else {
        img.src = GALLERY_ASSETS[nextIdx];
      }

      updateDeckCopy();
      restartProgressBar();
      scheduleNext(DECK_INTERVAL_MS);
    }

    cardBtn.addEventListener('click', function () {
      if (typeof openLightboxAt === 'function') {
        openLightboxAt(state.deckIndex, cardBtn);
      }
    });

    if (prevBtn) {
      prevBtn.addEventListener('click', function () {
        goTo(state.deckIndex - 1, 'prev');
      });
    }

    if (nextBtn) {
      nextBtn.addEventListener('click', function () {
        goTo(state.deckIndex + 1, 'next');
      });
    }

    var pips = deck.querySelectorAll('.deck-pip');
    for (var i = 0; i < pips.length; i++) {
      (function (pip) {
        pip.addEventListener('click', function () {
          var idx = parseInt(pip.getAttribute('data-deck-index'), 10);
          if (isNaN(idx)) return;
          goTo(idx, idx < state.deckIndex ? 'prev' : 'next');
        });
      })(pips[i]);
    }

    deck.addEventListener('pointerenter', function () {
      state.deckReasons.hover = true;
      syncPauseState();
    });

    deck.addEventListener('pointerleave', function () {
      state.deckReasons.hover = false;
      syncPauseState();
    });

    deck.addEventListener('focusin', function () {
      state.deckReasons.focus = true;
      syncPauseState();
    });

    deck.addEventListener('focusout', function (ev) {
      if (!deck.contains(ev.relatedTarget)) {
        state.deckReasons.focus = false;
        syncPauseState();
      }
    });

    document.addEventListener('visibilitychange', function () {
      state.deckReasons.hidden = Boolean(document.hidden);
      syncPauseState();
    });

    updateDeckCopy();
    restartProgressBar();
    scheduleNext(DECK_INTERVAL_MS);

    return {
      setLightboxOpen: function (isOpen) {
        state.deckReasons.lightbox = Boolean(isOpen);
        syncPauseState();
      }
    };
  }

  function setupHeader() {
    var header = document.querySelector('.site-header');
    var toggle = document.getElementById('menu-toggle');
    var drawer = document.getElementById('mobile-drawer');

    if (header) {
      var onScroll = function () {
        header.classList.toggle('is-scrolled', window.scrollY > 12);
      };
      onScroll();
      window.addEventListener('scroll', onScroll, { passive: true });
    }

    if (!toggle || !drawer) return;

    function setDrawerOpen(open) {
      toggle.setAttribute('aria-expanded', open ? 'true' : 'false');
      toggle.setAttribute('aria-label', I18N[state.lang][open ? 'nav.menuClose' : 'nav.menuOpen']);
      drawer.hidden = !open;
    }

    toggle.addEventListener('click', function () {
      setDrawerOpen(drawer.hidden);
    });

    drawer.addEventListener('click', function (ev) {
      if (ev.target && ev.target.closest('a')) {
        setDrawerOpen(false);
      }
    });

    document.addEventListener('keydown', function (ev) {
      if (ev.key === 'Escape' && !drawer.hidden) {
        setDrawerOpen(false);
        toggle.focus();
      }
    });

    window.addEventListener('resize', function () {
      if (window.innerWidth > 820 && !drawer.hidden) {
        setDrawerOpen(false);
      }
    });
  }

  function setupTabs() {
    var tablist = document.querySelector('.tablist[role="tablist"]');
    if (!tablist) return;

    var tabs = Array.prototype.slice.call(tablist.querySelectorAll('[role="tab"]'));

    function activateTab(tab, focusTab) {
      for (var i = 0; i < tabs.length; i++) {
        var t = tabs[i];
        var isActive = t === tab;
        t.classList.toggle('is-active', isActive);
        t.setAttribute('aria-selected', isActive ? 'true' : 'false');
        t.setAttribute('tabindex', isActive ? '0' : '-1');
        var panelId = t.getAttribute('aria-controls');
        var panel = panelId ? document.getElementById(panelId) : null;
        if (panel) {
          panel.hidden = !isActive;
          if (isActive) {
            panel.classList.remove('is-visible');
            void panel.offsetWidth;
            panel.classList.add('is-visible');
          }
        }
      }
      if (focusTab) tab.focus();
    }

    tablist.addEventListener('click', function (ev) {
      var btn = ev.target && ev.target.closest('[role="tab"]');
      if (!btn) return;
      activateTab(btn, false);
    });

    tablist.addEventListener('keydown', function (ev) {
      var idx = tabs.indexOf(document.activeElement);
      if (idx === -1) return;

      if (ev.key === 'ArrowRight' || ev.key === 'ArrowDown') {
        ev.preventDefault();
        activateTab(tabs[(idx + 1) % tabs.length], true);
      } else if (ev.key === 'ArrowLeft' || ev.key === 'ArrowUp') {
        ev.preventDefault();
        activateTab(tabs[(idx - 1 + tabs.length) % tabs.length], true);
      } else if (ev.key === 'Home') {
        ev.preventDefault();
        activateTab(tabs[0], true);
      } else if (ev.key === 'End') {
        ev.preventDefault();
        activateTab(tabs[tabs.length - 1], true);
      }
    });
  }

  function setupLightbox() {
    var lb = document.getElementById('lightbox');
    if (!lb) return null;

    var closeBtn = document.getElementById('lightbox-close');
    var prevBtn = document.getElementById('lightbox-prev');
    var nextBtn = document.getElementById('lightbox-next');

    function openLightbox(index, opener) {
      state.lightboxIndex = (index + GALLERY_ASSETS.length) % GALLERY_ASSETS.length;
      state.lightboxOpener = opener || null;
      updateLightboxContent(false);

      var scrollbarWidth = window.innerWidth - document.documentElement.clientWidth;
      document.body.style.paddingRight = scrollbarWidth > 0 ? scrollbarWidth + 'px' : '';
      document.body.classList.add('lightbox-open');
      lb.hidden = false;
      if (deckController) deckController.setLightboxOpen(true);
      if (closeBtn) closeBtn.focus();
    }

    function closeLightbox() {
      if (lb.hidden) return;
      lb.hidden = true;
      document.body.classList.remove('lightbox-open');
      document.body.style.paddingRight = '';
      if (deckController) deckController.setLightboxOpen(false);
      if (state.lightboxOpener && typeof state.lightboxOpener.focus === 'function') {
        state.lightboxOpener.focus();
      }
      state.lightboxOpener = null;
    }

    function stepLightbox(delta) {
      state.lightboxIndex = (state.lightboxIndex + delta + GALLERY_ASSETS.length) % GALLERY_ASSETS.length;
      updateLightboxContent(true);
    }

    var triggers = document.querySelectorAll('[data-lightbox-index]');
    for (var i = 0; i < triggers.length; i++) {
      (function (btn) {
        btn.addEventListener('click', function () {
          var idx = parseInt(btn.getAttribute('data-lightbox-index'), 10);
          openLightbox(isNaN(idx) ? 0 : idx, btn);
        });
      })(triggers[i]);
    }

    lb.addEventListener('click', function (ev) {
      if (ev.target && ev.target.hasAttribute('data-lightbox-close')) {
        closeLightbox();
      }
    });

    if (closeBtn) closeBtn.addEventListener('click', closeLightbox);
    if (prevBtn) prevBtn.addEventListener('click', function () { stepLightbox(-1); });
    if (nextBtn) nextBtn.addEventListener('click', function () { stepLightbox(1); });

    document.addEventListener('keydown', function (ev) {
      if (lb.hidden) return;

      if (ev.key === 'Escape') {
        ev.preventDefault();
        closeLightbox();
      } else if (ev.key === 'ArrowLeft') {
        ev.preventDefault();
        stepLightbox(-1);
      } else if (ev.key === 'ArrowRight') {
        ev.preventDefault();
        stepLightbox(1);
      } else if (ev.key === 'Tab') {
        var focusables = [closeBtn, prevBtn, nextBtn].filter(Boolean);
        var currentIdx = focusables.indexOf(document.activeElement);
        if (ev.shiftKey) {
          if (currentIdx <= 0) {
            ev.preventDefault();
            focusables[focusables.length - 1].focus();
          }
        } else if (currentIdx === -1 || currentIdx === focusables.length - 1) {
          ev.preventDefault();
          focusables[0].focus();
        }
      }
    });

    return openLightbox;
  }

  function setupLanguageSwitcher() {
    var buttons = document.querySelectorAll('.lang-btn');
    for (var i = 0; i < buttons.length; i++) {
      (function (btn) {
        btn.addEventListener('click', function () {
          var lang = btn.getAttribute('data-lang');
          if (lang !== 'en' && lang !== 'es') return;
          applyLanguage(lang);
          persistLanguage(lang);
        });
      })(buttons[i]);
    }
  }

  function init() {
    setupThemeToggle();
    applyLanguage(detectInitialLanguage());
    setupLanguageSwitcher();
    setupHeader();
    setupSmoothScrollAndSpy();
    setupTabs();
    var openLightbox = setupLightbox();
    deckController = setupHeroDeck(openLightbox);
    setupScrollReveal();
    loadLatestRelease();
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }
})();
