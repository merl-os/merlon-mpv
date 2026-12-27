# Reproductor multimedia: plan

Estado a 25 de diciembre de 2026: las fases 0 y 1 están hechas (ahora con la **opción E**: `vo=gpu-next` nativo
sobre Vulkan + libplacebo en subsuperficie de Wayland, y motor en **C++20**) y de las fases 2 y 3 queda lo que dice
el apartado 6. Lo marcado como **por probar** es una hipótesis.

El motor y la aplicación están escritos íntegramente en **C++20** (`src/engine/` y `src/`) con Qt 6, KDE Frameworks 6
y QML (con las piezas del Administrador de tareas), sin FFI ni serialización JSON intermedia. El reproductor embebe
nuestra versión parcheada de `libmpv` (`patches/mpv/`, publicada en el repositorio para cumplir con GPL-2.0-or-later)
con `vo=gpu-next` sobre Vulkan (`waylandvk`) dibujando directamente en una `wl_subsurface` hija de la ventana de Qt.

## 1. Qué queremos

Lo que MPC-HC hace bien en Windows (abre al instante, no estorba, todo con el teclado y calidad de
referencia), con aspecto de Windows 11 y algo que casi ningún reproductor da: **que diga la verdad sobre lo
que se está viendo**.

1. **Fidelidad comprobable.** Un panel explica cada paso, del archivo a la pantalla, y avisa de lo que
   degrada la imagen y de cómo arreglarlo.
2. **HDR de verdad** si la pantalla puede, y una buena conversión a SDR si no.
3. **Color correcto**, con el perfil de la pantalla aplicado una vez: ni ninguna, ni dos.
4. **Cadencia correcta**: 24 fps sin tirones.
5. **Subtítulos** sin pelearse: cargar, arrastrar, sincronizar y ajustar.
6. **Los recursos justos**: decodifica la GPU y la CPU descansa.

**No es** una biblioteca de películas, ni un servidor, ni un cliente de streaming.

## 2. Qué tenemos

**Motor: libmpv + libplacebo (`vo=gpu-next` sobre Vulkan).** Ya hace HDR10, HDR10+, Dolby Vision (perfiles 5, 7 y
8), HLG, conversión de tonos dinámica, gestión de color Wayland (`wp-color-management-v1`), `libass`, shaders
GLSL/Vulkan y escalado de referencia. No se reimplementa nada de eso.

**La segunda capa de Dolby Vision 7 (FEL), la de los Blu-ray, también la suma mpv** (26-12-2026): separa las dos con
`dovi_split` de FFmpeg, las decodifica la GPU y libplacebo añade el residuo. Medido con una película hecha a propósito
(`tests/README.md`): +29,1 y −29,0 niveles de 1023 donde tocan ±29, y nada donde no hay residuo. El panel decía que
ningún decodificador libre sabía hacerlo; ahora solo avisa si la capa falta. Con un Blu-ray de verdad
(27-12-2026, 92 Mb/s): lo que suma coincide con el residuo calculado aparte (pendiente 1,00, 0,98 y 1,00 en tres
escenas; error de 0,03 a 0,18 niveles de 1023), 239 fotogramas en 4K sin ninguno fuera de ritmo, y un 11,1 % de un
núcleo frente a un 10,6 % sin ella.

**Interfaz: la del Administrador de tareas.** `Look`, `TitleBar`, `Menu`, `Dialog`, `ResizeHandles`,
`windowframe`, `appearance`, los iconos Fluent, el contenedor de Podman, `sandbox.sh`, el RPM y la CI.

**Un `mpv.conf` ya afinado** (el del Flatpak de este equipo), que es el punto de partida de los valores de
serie: `profile=high-quality` (hoy, la calidad «Máxima»), `vo=gpu-next` sobre Vulkan, `nvdec`, `tone-mapping=spline`
y passthrough de Dolby y DTS.

### Comprobado en este equipo

| Qué | Resultado | Consecuencia |
| --- | --- | --- |
| KWin 6.8.4 | Ofrece `wp_color_manager_v1` con PQ, HLG, BT.1886, BT.2020 y luminancias | El sistema admite HDR y color por ventana |
| Decodificación, 240 fotogramas HEVC 4K de 10 bits | GPU (`vulkan`): 5,4 % de un núcleo con `vo=gpu-next` Vulkan | CPU casi en reposo, sin contexto CUDA |
| RTX 2080 Ti | Decodifica H.264, HEVC y VP9 por hardware (`nvdec`/Vulkan), **no AV1** | AV1 va por CPU (dav1d) |
| FFmpeg de Fedora (`ffmpeg-free`) | **Sin H.264 ni HEVC** | Hace falta el de RPM Fusion (9.0.3, disponible) |
| mpv de Fedora 45 | 0.41, con libplacebo 7.360 | No vale: compilamos nuestro mpv (0.42+ parcheado) y libplacebo 7.420 |
| Pantalla Dell U2720Q | HDR10 de 400 nits declarados, sin VRR, 4K solo a 60 y 29,56 Hz | HDR modesto; el cine a 24 fps **va a tirones** a 60 Hz |
| Ajustes de esa pantalla | HDR desactivado, sin perfil ICC, tratada como sRGB | **Hoy nadie puede asegurar aquí el color**, ni con mpv ni con otro |

## 3. La decisión importante: cómo meter mpv en la ventana

Es lo que separa un reproductor bonito de uno fiel.

| Opción | HDR | Interfaz | Veredicto |
| --- | --- | --- | --- |
| **A.** Vídeo dentro de la escena de Qt Quick, como Haruna y `mpvqt` | No: dibuja en una ventana sin espacio de color declarado | Fácil | Descartada: mezcla vídeo e interfaz |
| **B.** Incrustar la ventana de mpv con `--wid` | — | — | Imposible: no existe en Wayland |
| **C.** mpv en su propia ventana, controlado desde fuera | Completo, según la documentación de mpv | Dos ventanas separadas | Descartada: rompe la integración |
| **D.** Render API (`MPV_RENDER_API_TYPE_OPENGL`) en una subsuperficie propia | Completo vía `ColorSurface` propia, pero solo OpenGL/EGL | Integrada | Superada por la E |
| **E.** **`vo=gpu-next` sobre Vulkan gestionando su propia `wl_subsurface`** | Completo, nativo en mpv/libplacebo | Integrada | **Elegida y probada** |

Con la E, KWin recibe el vídeo directamente de `libplacebo` sobre Vulkan (`A2B10G10R10_UNORM`)
con su descripción de color `wp-color-management-v1` y la interfaz aparte, en sRGB. Los controles no tocan los píxeles
de la película y, cuando se ocultan, su superficie desaparece.

**Qué hace nuestro parche de mpv (`patches/mpv/0001-wayland-embed-subsurface.patch`).** Añade una pequeña API C en
`<mpv/wayland_embed.h>` (`mpv_wayland_embed_set`, `_resize`, `_place_below`, `_set_sdr_gamma22`, `_capture`,
`_get_info`) para que el backend `waylandvk` de `vo=gpu-next`:

1. comparta el `wl_display` de Qt usando una `wl_event_queue` privada (sin interferir con el hilo GUI de Qt) y cree
   una `wl_subsurface` hija del `wl_surface` de nuestra ventana (sin `xdg_toplevel`, ni cursor, ni teclado);
2. deje que mpv y libplacebo gestionen directamente el swapchain Vulkan, `wp_presentation`, `wp_fifo_v1`,
   `wp-color-management-v1` (incluidos metadatos de masterizado con `target-colorspace-hint-mode=source`) y la
   frecuencia del monitor;
3. recorte las cuatro esquinas redondeadas en modo ventana con un pase ligero de `libplacebo` y permita capturar el
   fotograma a 10 bits para `scripts/fidelity.sh`.

**Qué se gana con la E y C++20 frente a la D y Rust:**

- **Vulkan puro (`-Dgl=disabled -Degl-wayland=disabled`):** desaparece toda la capa EGL/OpenGL manual, la caché de
  reloj manual (`display-fps-override` / `report_swap`) y el retraso artificial de 1 fotograma en el audio.
- **Mitad de CPU, menos RAM y menor arranque:** con `hwdec=vulkan,vaapi` (Vulkan Video compartiendo dispositivo
  con `vo=gpu-next`, VA-API en AMD/Intel y sin sondear `nvdec`/CUDA en códecs no soportados) y `vd-lavc-threads`
  limitado a 6 hilos, la CPU en 4K HDR baja del 11 % al **5,4 %** de un núcleo, el arranque caliente baja en
  ~400–500 ms y la RAM (`VmRSS`) queda en ~357–383 MiB (~72–94 MiB de heap privado `RssAnon`) en códecs por
  Vulkan y ~360–480 MiB en fallback CPU (AV1 10-bit HDR y H.264 High 10 bajan en 210–340 MiB frente al sondeo
  CUDA + 16 hilos por defecto), con `vsyncJitter` de 6 µs y 0 fotogramas fuera de cadencia.
- **Mejor precisión HDR:** 0,65 niveles de 1023 en carta PQ 4K (frente a 0,95–1,01 anterior), entregando a KWin 10 bits
  con tramado.
- **Un solo lenguaje (C++20 + Qt 6 + QML):** se elimina por completo Rust, Cargo, `bindgen`, `clang-devel`, el
  vendoring de crates y la frontera FFI/JSON, manteniendo el 100 % de las pruebas y la interfaz QML intacta.

### Lo que han enseñado las pruebas

- **Compartir `wl_display` entre hilos en Wayland:** cada hilo (el VO de mpv, `Screens`, `Awake`, `toggleOnTop`)
  debe usar su propia `wl_event_queue` con `wl_proxy_create_wrapper()`. Nunca se debe invocar una petición destructora
  de Wayland sobre un proxy wrapper: se envuelve la fábrica padre (`wp_color_manager_v1`) antes de crear el objeto.
- **Si la película cabe en la pantalla, hay que decirle a mpv que no toque nada.** Mide el pico de la imagen y se
  pasa (1053 nits en una de 1000), así que comprimía sin necesidad. El motor apaga `hdr-compute-peak` y pone
  `tone-mapping=clip` en ese caso.
- **`target-colorspace-hint-mode=source`:** conserva los primarios de masterizado, `max_cll` y `max_fall` de la
  película mientras `target-trc`, `target-prim` y `target-peak` controlan la salida.
- **mpv pierde hasta medio nivel de 10 bits por paso intermedio en fp16** porque NVIDIA trunca en vez de redondear.
  Con la superficie final también en fp16 y sin tramado, al ampliar a 4K eran 0,88 niveles en HDR y 1,39 en SDR. Con
  la superficie en 10 bits (`0002` de mpv y de libplacebo) hay tramado y quedan **0,65 y 1,06**, y ahorra 96 MiB de
  memoria de vídeo a pantalla completa en 4K. Quedan 2 bits de alfa para el borde de las esquinas: no se nota.
- **Una pantalla completa con escala del 170 % no mide lo que parece:** 1271 × 1,7 da 2161 líneas y hay 2160. El
  tamaño se toma del modo de la pantalla.
- **Las películas se cargan en pausa** y arrancan al verse el primer fotograma, para no perder fotogramas mientras se
  acuerda el color. En Vulkan `PlaybackRestart` puede llegar antes que la notificación `track-list` con la pista de
  vídeo seleccionada, así que la carátula (`makeFace`) se dispara desde ambos eventos.
- **KWin dice de cada pantalla** si admite HDR, si está puesto, su perfil, sus modos y sus bits
  (`kde_output_device_v2`). De ahí salen los veredictos de pantalla.
- **La luz nocturna** cambia los colores de todo, también de la película. Se detecta y se puede pausar mientras se ve.

### HDR convertido a SDR

Lo hace libplacebo dentro de mpv, y en la Dell es **lo recomendable**. Con el HDR encendido, KWin pone el blanco
normal a 322 nits y la pantalla llega a 400: a la película le queda 1,24 veces el blanco. Es casi SDR.

La conversión de serie (`spline`, midiendo cada escena) deja la imagen apagada. Luz que sale, en % del blanco, con una
carta gris que llega a 1000 nits:

| En la película | 39 nits | 142 nits | 412 nits | 1000 nits |
| --- | --- | --- | --- | --- |
| `spline`, midiendo (de serie) | 12 | 30 | 52 | 72 |
| `spline`, sin medir | 15 | 37 | 67 | 100 |
| `bt.2390`, sin medir | 19 | 54 | 88 | 100 |

Sin medir se aprovecha toda la pantalla, pero depende de lo que diga la película de sí misma. **Decidido:** de serie,
`spline` midiendo cada escena, y las demás como opción.

### Arranque

Medianas de tres, por turnos, en este equipo y en sesión aislada, con una película 4K HDR y los sombreadores ya
guardados. **Las cifras que valen son las del RPM**, que es lo que se publica: con el FFmpeg de Fedora y
`libavcodec-freeworld`, tal como queda al instalarlo en Kinoite. «Antes» es el RPM de `c1e1760`.

| | RPM, antes | RPM, ahora | `dev.sh install`, ahora |
| --- | --- | --- | --- |
| Se ve la ventana | 519 ms | **267 ms** | 150 ms |
| La película se mueve | 1537 ms | **782 ms** | 708 ms |
| CPU gastada a los 2,4 s | 1870 ms | **1050 ms** | 980 ms |
| Memoria con la película (propia) | 439 MiB (131) | **322 MiB (100)** | 293 MiB (93) |
| Inicio: se ve la ventana | 438 ms | **270 ms** | 148 ms |
| Inicio: memoria (propia) | 283 MiB (61) | **233 MiB (54)** | 204 MiB (48) |

La diferencia entre las dos últimas columnas son las bibliotecas que arrastra el FFmpeg del sistema.

Estos tiempos salen de marcas dentro del programa, con los arranques seguidos, y sirven para comparar versiones entre sí.
Lo que ve una persona se mide desde fuera, mirando la pantalla, con el equipo en reposo: **1,05 s** en 4K HDR con el RPM.
Es la cifra que se publica, junto con la de los demás reproductores, en `docs/comparison.md`.

Lo que más costaba:

- **Crear las 27 colas de Vulkan de NVIDIA (600 ms).** libplacebo las creaba todas y usa una por familia.
- **La interfaz antes que la película.** Ahora se pide la película y se enseña la ventana, y después se carga el QML.
- **El FFmpeg de RPM Fusion,** que arrastra unas 200 bibliotecas (codificadores, Samba, voz…). El nuestro es el
  original sin tocar, solo con lo que usa un reproductor.
- **Mesa y LLVM,** que EGL y Vulkan cargan «por si acaso» aunque solo haya una NVIDIA.

### Memoria y espacio en disco

Residente (`VmRSS`), con las cachés vacías y la compilación de `scripts/dev.sh`, no el RPM:

| | Antes | Ahora |
| --- | --- | --- |
| Inicio, con carátulas | 327 MiB | 254 MiB |
| 1080p | 546 MiB | 378 MiB |
| 4K HDR a pantalla completa | 638 MiB | 417 MiB |
| AV1 por CPU | 669 MiB | 510 MiB |
| Al cerrar la película | 390 MiB | 309 MiB |

Con los sombreadores ya guardados, que es siempre menos la primera vez, valen las cifras de la tabla del arranque.
Los ~140 de más de la primera vez son el compilador de sombreadores. Quedan 34 MiB de tablas de movimiento de HEVC que
FFmpeg reserva aunque decodifique la gráfica: quitarlos obligaría a modificar FFmpeg, y no compensa mantenerlo.
Soltar los gráficos de la interfaz oculta ahorraba 7 MiB y los controles tardaban 111 ms en salir en vez de 38: no.

- `Memory::setUp()` (`mallopt` con 4 arenas y umbral `mmap` de 256 KiB) se ejecuta al inicio de `main()` antes de
  crear hilos de Qt o drivers, y `malloc_trim(0)` devuelve arenas liberadas.
- **Miniaturas en la barra y carátulas (`src/engine/thumbnails.cpp`):** decodificación directa de un único fotograma
  clave en CPU con `libavformat`/`libavcodec`/`libswscale` (4 hilos por franjas: 160 ms en 4K en vez de 380; sin segunda instancia de `libmpv`, descartando
  pistas de audio/subtítulos, liberando el `AVCodecContext` y su pool DPB 4K al instante tras escalar a 400×300, con
  caché LRU de 16 miniaturas y cierre a los 5 s). Barrer toda la barra en 4K HDR solo añade **~2,5 MB** de `RssAnon`
  (y 0 hilos extra), frente a los +340–1500 MB de la segunda instancia de `libmpv`.
- **Reproducción y caché:** `demuxer-max-bytes=32MiB`, `demuxer-max-back-bytes=16MiB`, `Main.qml` con carga perezosa
  (`Loader`) de diálogos y paneles, y poda automática de `~/.cache/mediaplayer/shaders/` a un máximo de 16 MiB.
- **Bibliotecas locales:** `scripts/dev.sh` excluye todas las librerías ya presentes en `/usr/lib64` (incluidas
  Samba, PulseAudio y JACK), desactiva `libavdevice` y `dvbin`, y hace `strip` de `libmpv` y `libplacebo` (77 → 13
  bibliotecas en `~/.local/lib64/mediaplayer/`).

### Licencias y parches

- **FFmpeg va sin modificar,** en GPLv3 o posterior y sin nada `nonfree`. `scripts/licences.sh` instala las licencias
  de todo lo que acompaña al reproductor y `LIBRARIES.txt`, con versiones, opciones y dónde está el código.
- **Versiones nuevas:** cada lunes `.github/workflows/updates.yml` mira si hay de mpv, libplacebo, FFmpeg o las cabeceras
  de NVIDIA (`scripts/update.sh`), compila, prueba y abre una PR con un paquete de prueba (`scripts/propose.sh`). Si un
  parche no encaja, retiene solo esa biblioteca y avisa. Lo de Fedora (Qt, KDE, libass, dav1d…) es siempre lo último al
  compilar, y las acciones de GitHub las lleva Dependabot. La fidelidad y los códecs se pasan aquí antes de aceptarla.
- El RPM no lleva FFmpeg: H.264 y HEVC tienen patentes en algunos países, y distribuirlos es otra decisión.
- **Parches pequeños y uno por asunto,** aplicados sin holgura. `scripts/dev.sh upstream` prueba cada semana en GitHub que
  encajan y compilan con lo último de mpv y libplacebo. Los dos de libplacebo no dependen del reproductor y se
  podrían proponer allí; el de la subsuperficie es el grande y el que habrá que vigilar.

### SDR

**Decidido:** los valores de la película no se tocan, como en MPC-HC. mpv convierte de BT.1886 a gamma 2.2 suponiendo
una pantalla de contraste 1000:1, y eso aclara las sombras (el nivel 43 de 1023 pasa a 69). Con `sdr-gamma=keep`,
`Director` pone `target-trc` a la curva de la película y marca la superficie Wayland como `gamma22` + `sRGB`
(`mpv_wayland_embed_set_sdr_gamma22`) para que ni mpv ni KWin aclaren las sombras. Queda como opción convertirlo.

### Opciones de imagen

En Configuración, en el panel de imagen y con `--option`.

| Ajuste | De serie | Alternativas | Opción |
| --- | --- | --- | --- |
| Gamma de SDR | No convertir | Convertir a 2.2, como mpv | `sdr-gamma=keep`, `convert` |
| Curva de HDR a SDR | `spline` | `bt.2390`, `bt.2446a`, `hable`… | `tone-mapping=…` |
| Brillo de HDR a SDR | Medir cada escena | Lo que diga la película | `hdr-compute-peak=yes`, `no` |

## 4. El panel de fidelidad

Es lo que hace distinto al reproductor. Un resumen de una línea y, al desplegarlo, la cadena completa:

| Paso | Qué enseña | De dónde sale |
| --- | --- | --- |
| Archivo | Códec, resolución, bits, HDR o Dolby Vision, fps | `video-params`, `track-list` |
| Decodificación | GPU o CPU, y fotogramas perdidos | `hwdec-current`, `decoder-frame-drop-count` |
| Procesado | Escalado, conversión de tonos, tiempo de GPU | `vo-passes`, `mpv_wayland_embed_get_info` |
| Salida | Espacio de color, bits y nits que se entregan | `OutputColor` + formato del swapchain Vulkan |
| Compositor | Si KWin transforma la imagen o la pasa directa | `wp_presentation` (`zero_copy`), descripción de la superficie |
| Pantalla | HDR, perfil ICC, Hz y nits declarados | `kde_output_device_v2` |
| Cadencia | fps del vídeo frente a Hz y fotogramas a destiempo | `PresentClock`, `vsync-ratio`, `mistimed-frame-count` |
| Audio | Formato original y si llega sin tocar | `audio-params`, `audio-out-params` |

Tres veredictos, siempre con el motivo y, si se puede, un botón que lo arregla:

- **Fiel**: nada altera la imagen más de lo que la pantalla obliga.
- **Adaptado**: hay una conversión necesaria. «HDR convertido a SDR: el HDR está desactivado».
- **Degradado**: se pierde calidad sin necesidad. «24 fps a 60 Hz: movimiento irregular».

Los que dependen de la pantalla abren hoy la página del sistema donde se cambia. Que lo haga el propio programa es lo que
queda de la fase 2.

Lo que no se sepa se dice («no se puede saber»), nunca se da por bueno. **El límite honesto:** el programa
puede asegurar la señal que entrega, no lo que hace el panel. Para eso hace falta un colorímetro, y el panel
de fidelidad lo dirá.

## 5. Funciones

**Imagen**
- HDR10, HDR10+, HLG y Dolby Vision (perfiles 5, 7 y 8), con la conversión adaptada al brillo de la pantalla.
- El perfil ICC lo aplica KWin. mpv no lo aplica además, porque el color se corregiría dos veces.
- Cambiar el HDR y la frecuencia al ver una película y **dejarlo como estaba** al salir, también si el
  programa se cierra mal. Pregunta la primera vez.
- Esta pantalla no tiene 24 Hz en 4K, pero acepta de 24 a 75 Hz. Un modo propio a 47,952 Hz (cada fotograma,
  dos veces) quitaría los tirones. **Por probar.**
- Perfiles: *Referencia* (sin mejoras ni interpolación), *Equilibrado* y *Bajo consumo*.
- Shaders propios (FSRCNNX, Anime4K…) e interpolación, siempre a petición. Cambian la imagen original, así
  que el panel de fidelidad lo dice.

**Subtítulos**
- SRT, ASS/SSA con sus fuentes (`libass`), PGS, VobSub y WebVTT. Codificación detectada sola, con opción de corregirla.
- Cargar por menú, arrastrando o por nombre parecido en la carpeta. Dos a la vez.
- Retraso, tamaño, posición y estilo, con vista previa.
- Brillo propio en HDR: mpv pone los de imagen a 1000 nits, demasiado para una pantalla de 400.
- Buscarlos en Internet, más adelante y apagado de serie: revela qué estás viendo.

**Audio**
- Passthrough de Dolby y DTS, elección de salida, retraso y volumen por aplicación.
- El passthrough no admite ajustar la velocidad del audio a la pantalla: si chocan, se avisa.
- Solo se envía sin tocar lo que la salida admite, según PipeWire (`pw-dump`). Si no admite nada, se decodifica aquí y
  el panel lo dice. Si no se puede saber, se envía.

**Manejo**
- Teclas de MPC-HC de serie y editables: fotograma a fotograma, ir a un tiempo, saltos, velocidad, A-B.
- Recordar la posición, capítulos, lista de la carpeta, miniaturas en la barra, capturas, siempre visible.
- Controles multimedia de Plasma (MPRIS), sin suspensión durante la reproducción y soporte de imágenes ISO.

**Aspecto**
- Barra de título propia y controles abajo que se ocultan, como el Reproductor multimedia de Windows 11, pero para quien
  quiere saber y mandar: el resumen de lo que se ve junto a los controles, paneles a un lado sin tapar la película y una
  paleta con todas las órdenes (`Ctrl+K`). Los datos principales, encima de la película, con `Ctrl+J`.
- Inicio, sin película abierta: lo último que has visto y los vídeos de tu carpeta Vídeos y de las que agregues.
- Tema claro y oscuro con el acento del sistema; a pantalla completa, siempre oscuro.
- Nada de logotipos ni dibujos de Microsoft que no sean libres.

## 6. Fases

### Fase 0. Prueba de concepto (y migración a opción E + C++20)
- [x] mpv parcheado (`af4a2cd` + `patches/mpv/0001-wayland-embed-subsurface.patch`) y libplacebo `7.420` compilan
      en el contenedor con FFmpeg 9, solo Vulkan y Wayland (`-Dgl=disabled -Degl-wayland=disabled`).
- [x] `vo=gpu-next` (`waylandvk`) dibuja en su propia `wl_subsurface` con `nvdec` y sin copias, y la interfaz QML
      se ve encima con esquinas redondeadas.
- [x] `wp-color-management-v1` entrega PQ/BT.2020 (con primarios de masterizado y luminancias de la película) y
      SDR intacto en 10 bits.
- [x] Carta 10 bits en 4K (`scripts/fidelity.sh`): **0,65 niveles de 1023** en HDR y **1,06** en SDR.
- [x] Cadencia en 4K HDR a 24 fps en KWin aislado a 60 Hz (`scripts/fidelity.sh`): 239 fotogramas, **0 fuera de
      cadencia, 0 huecos**, pulldown exacto `{'2': 119, '3': 120}`, tanto sin controles como con controles visibles.
- [x] Consumo en 4K HDR (RTX 2080 Ti): **5,4 % de un núcleo de CPU** con `hwdec=vulkan` (`vsyncJitter` de 6 µs,
      0 fotogramas perdidos; la memoria, en el apartado 3); 0,3 ms/fotograma
      en GPU en 1080p.
- [x] Motor completo migrado de Rust a C++20 + Qt 6 (incluidos `tools/poke` y las pruebas unitarias y de traducción).
- [x] Con los controles ocultos, KWin sigue componiendo el vídeo (0 directos). En NVIDIA con HDR hay
      [fallos abiertos](http://www.mail-archive.com/kde-bugs-dist@kde.org/msg1226309.html).

Lo de la pantalla real se repite con `scripts/real-screen.sh`: dura un minuto, enciende el HDR y lo deja como estaba.

### Fase 1. Reproductor de diario
- [x] Ventana, controles, menús, teclado y pantalla completa con el aspecto de los hermanos.
- [x] Subtítulos y pistas de audio completos. Recordar la posición, MPRIS y no suspender.
- [x] Ajustes (los de imagen, en el apartado 3) y traducción.
- [x] RPM (sin dependencias de Rust/Cargo/EGL, aplicando `patches/mpv/`), probado sin instalarlo en el equipo.
- [x] CI en GitHub, como la de los hermanos.
- [ ] Bot semanal de versiones: escrito y ensayado aquí; se estrena al llegar a `main`, y necesita que el repositorio
      permita a las Actions crear PR.
- [x] Soltar archivos desde Dolphin, «siempre visible» y cambiar teclas: probados en la sesión aislada.
- [ ] Usarlo a diario. El receptor con Dolby y DTS está sin probar.

Hecha cuando sustituya a mpv y a Haruna en el uso diario.

### Fase 2. Fidelidad
- [x] Panel de fidelidad con sus tres veredictos y una prueba por cada caso.
- [x] Pruebas de color y de cadencia automáticas: `scripts/fidelity.sh`.
- [ ] HDR y frecuencia automáticos, con restauración segura. Cambia los ajustes de la pantalla de verdad: hay que hacerlo
      contigo delante.
- [ ] Comprobación con la TV HDR y con un perfil ICC puesto: hasta ahora, solo con datos de mentira.

Hecha cuando cada veredicto tenga una prueba que lo provoque.

### Fase 3. Comodidades
- [x] Miniaturas en la barra, carátulas en Inicio y lista. Dos subtítulos a la vez.
- [x] Calidad del dibujo: máxima, equilibrada y ligera.
- [ ] Menús de disco interactivos, búsqueda de subtítulos en Internet.
- [ ] Enlace con la página de pantalla de PlasmaCenter para el HDR y el perfil de color.

### Pendiente: la comparativa con otros reproductores
- [ ] Repetir `docs/comparison.md` con gráficas de AMD e Intel. En la web se dice que es un solo equipo con NVIDIA.
- [ ] Bajar el arranque: VLC empieza 0,4 s antes en 4K. Y la memoria en 1080p: mpv con la gráfica gasta 8 MiB menos.

## 7. Cómo se prueba

- **Color:** patrones con valores conocidos (barras, rampas, picos de 100 a 10 000 nits) y `scripts/fidelity.sh`
  (carta PQ y carta SDR a 4K con tolerancia ≤ 1,2 niveles de 1023).
- **Cadencia:** `scripts/fidelity.sh` en KWin aislado a 4K 60 Hz, con y sin controles.
- **Códecs, HDR/HLG/SDR y memoria:** `scripts/codecs.sh` (16 casos sobre 12 vídeos: H.264 8/10 bits/retrato 90°/1080i,
  HEVC 8 bits/HDR10/HLG, VP9 8/10 bits HDR, AV1 8/10 bits HDR, MPEG-2 PAL anamórfico BT.601, ASS y audio
  AAC/Opus/AC-3/E-AC-3/FLAC, con verificación de captura 10 bits, informe, límites de memoria RAM y miniatura).
- **Veredictos y motor:** `scripts/dev.sh test` (`tests/test_engine.cpp` vía CTest).
- **Interfaz:** `scripts/ui.sh`, que la usa como una persona en la sesión aislada, con capturas.
- **Traducción:** comprobada en `tests/test_engine.cpp`.
- **Paquete:** `scripts/rpmtest.sh` y `scripts/kinoite.sh`.
- **En la pantalla de verdad:** el HDR y los cambios de modo, solo a mano y avisando. Ninguna prueba
  automática toca los ajustes de pantalla de la sesión.

## 8. Por decidir

Las dos primeras están hechas según la recomendación, y se pueden cambiar.

| Pregunta | Recomendación |
| --- | --- |
| ¿RPM o Flatpak? | **RPM** con nuestro libmpv parcheado y libplacebo dentro, en carpeta propia, y el FFmpeg del sistema más `libavcodec-freeworld`, de RPM Fusion, que le añade H.264 y HEVC. Igual que los hermanos y listo para la imagen. Los parches se mantienen publicados en `patches/` |
| ¿Nombre? | «Reproductor multimedia», como en Windows, y `mediaplayer` el programa |
| ¿Cambiar solo el HDR y los Hz? | Preguntar la primera vez y recordarlo. No proponer el HDR si la pantalla no gana casi nada, como la Dell |

Para sacar partido a este equipo desde hoy, sin esperar al reproductor: ponerle a la Dell un perfil ICC (el del
fabricante o, mejor, uno medido con colorímetro) y dejar el HDR apagado, que en ella no aporta casi nada (apartado 3).
