# Seguimiento de incidencias de Project Lumen Etherion

Revisión de los [siete reportes abiertos](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion/issues?q=is%3Aissue%20state%3Aopen) al investigar la versión 1.1.0. Las pruebas de juego se hicieron con Recolored en Windows, edición USA (CNFE01) y Radeon RX 6400. La edición EUR (CNFP01) solo se comprobó al compilar el componente nativo.

## [#5 · Cierres en Ruddy Road](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion/issues/5)

En la carga de `R1_Tutorial` a 1.5×, la validación de Vulkan detectó que `vkCmdBeginQuery` y `vkCmdEndQuery` se ejecutaban antes de `vkBeginCommandBuffer`. La consulta de visibilidad se ejecutaba en el hilo principal de renderizado mientras el segundo hilo aún tenía pendientes el inicio del búfer, el reinicio de las consultas y el dibujo.

Las dos operaciones ahora se encolan junto al dibujo. Con la corrección, la primera consulta devolvió 518 400 muestras tanto con el segundo hilo activo como desactivado. Ambas ejecuciones terminaron sin errores de validación. Se mantiene el procesamiento asíncrono de la configuración automática.

La [prueba del usuario de NVIDIA](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion/issues/5#issuecomment-8114868917) cambiaba varias opciones a la vez. Falta comprobar en NVIDIA la carga, el armario de la primera casa y el combate. Conviene repetir el mismo recorrido en Automatic y Safe y guardar el registro de cada sesión.

### Cómo repetir las pruebas

Con una instalación USA, las capas de validación de Vulkan y la compilación de pruebas creada con `--state-preview`, ejecutar desde la raíz del repositorio.

```powershell
python runtime/tools/pmcs_vulkan_smoke.py --ruddy-road build/ss-preview/app/bin/recolored.exe
python runtime/tools/pmcs_vulkan_smoke.py
python runtime/tools/pmcs_state_restart_test.py --installed --title --native --slot 5
```

La primera prueba usa el selector de mapa exclusivo de la compilación de pruebas. La segunda comprueba los tres perfiles en el ejecutable instalado. La tercera guarda y restaura una partida en procesos distintos. Todas usan perfiles temporales.

## [#8 · Venta de cartas en Puerto Prisma](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion/issues/8)

La tienda de cartas (`TN_Shop`) tiene su propia interfaz. Los controles de [la tienda de Cosas](../../runtime/src/pmcs_shop.cpp) corresponden a otra pantalla. Para llegar a la venta hay que hablar con el vendedor y elegir **Vender**. El botón **Tus cartas** de la pantalla de compra abre el inventario, donde aparece la papelera.

En la configuración probada, **ZR** corresponde al gatillo derecho o a la tecla **C**. Se puede reasignar desde **F1 → Controls → Bindings**. El cambio afecta al botón en todo el juego. ZR muestra oponentes en batalla, cambia de pestaña en pausa y pasa de página en la tienda de Cosas. La palanca derecha ya sirve para trazar recortes.

Prueba con una copia del guardado y entradas simuladas a 60 FPS en la pantalla de venta

| Entrada | Resultado observado |
|---|---|
| Palanca derecha a izquierda y derecha | Sin desplazamiento visible de la selección. |
| ZR mantenido | El juego recibió el botón (0x0040). El importe y la selección no cambiaron. |
| A, arriba y A | No se añadió ninguna carta a la bandeja. |
| Arrastre táctil a la bandeja | Apareció el botón **Vender** con un importe de 3 monedas. |
| Prototipo con palanca derecha y ZR | Con la pantalla de venta ya abierta, se arrastró una carta y se pulsó **Vender**. El saldo pasó de 176 a 179 monedas. |

Si se incorpora el cursor, conviene limitarlo a la pantalla de venta. Activarlo para todo `TN_Shop` afectaría también al diálogo, la compra y el inventario. La palanca derecha puede mover el puntero y ZR mantener el contacto hasta soltarlo. Conviene ofrecer una asignación independiente para el toque y permitir desactivarla. El mouse debe conservar prioridad y cualquier arrastre debe cancelarse al salir, abrir F1 o restaurar una partida.

El prototipo solo se probó en un ejecutable temporal. La compilación instalada conserva las asignaciones actuales.

## Otras incidencias

| Reporte | Resultado en Recolored | Qué queda por comprobar |
|---|---|---|
| [#7 · Cierre en el título](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion/issues/7) | El error de GLSL coincide con el que se reprodujo al adaptar el escalado. El generador de shaders agrupa las variables uniformes de vértice en un bloque válido para Vulkan. El título funcionó durante 1908 fotogramas sin pulsar A y la prueba con A llegó a `TN_PortArea`. | Repetir con el controlador del equipo afectado. |
| [#6 · Neblina sobre 1×](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion/issues/6) | El ajuste del escalado ya está integrado. Los cambios entre 1×, 1.5×, 2× y 3× pasaron la validación. La neblina tampoco aparecía antes en el equipo de prueba. | Comparar la misma escena a 1× y 2× en una RTX 3060. |
| [#4 · Ranuras de guardado](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion/issues/4) | USA guardó la ranura 5 y la restauró desde el título en otro proceso, en el mismo mapa y paso. | EUR queda fuera de esta revisión. |
| [#2 · Linux](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion/issues/2) | El instalador y la cadena de compilación dependen de Windows. Las películas usan Media Foundation y los estados usan DPAPI y BCrypt. | Probar primero la instalación y el juego con Proton o Wine, incluida la carga de estados tras reiniciar. |
| [#1 · USA y Reshuffled](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion/issues/1) | USA ya funciona. [Reshuffled](https://github.com/L5050/Color-Splash-Reshuffled#installation) depende de componentes de Cemu. El adaptador actual rechaza paquetes mixtos, módulos RPL y parches de código. | Evaluar por separado las sustituciones de contenido y las funciones que requieren código. |
