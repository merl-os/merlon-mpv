# Reproductor multimedia: plan

Estado a 24 de diciembre de 2026: las fases 0 y 1 están hechas y de las fases 2 y 3 queda lo que dice el
apartado 6. Lo marcado como **por probar** es una hipótesis.

El motor es de **Rust** (`engine/`): mpv, la superficie de vídeo, el color, la cadencia, los ajustes, el historial, las
miniaturas y el juicio de la fidelidad. En C++ solo va lo que Qt exige (`src/`): la ventana, MPRIS y la luz nocturna, que van
por el D-Bus de Qt. La interfaz es QML, con las piezas del Administrador de tareas.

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

**Motor: mpv.** Ya usa libplacebo para HDR10, HDR10+, Dolby Vision, HLG, conversión de tonos, ICC y escalado.
No se reimplementa nada de eso.

**Interfaz: la del Administrador de tareas.** `Look`, `TitleBar`, `Menu`, `Dialog`, `ResizeHandles`,
`windowframe`, `appearance`, los iconos Fluent, el contenedor de Podman, `sandbox.sh`, el RPM y la CI.

**Un `mpv.conf` ya afinado** (el del Flatpak de este equipo), que es el punto de partida de los valores de
serie: `profile=high-quality` (hoy, la calidad «Máxima»), `gpu-next`, `nvdec`, `tone-mapping=spline` y passthrough de Dolby y DTS.

### Comprobado en este equipo

| Qué | Resultado | Consecuencia |
| --- | --- | --- |
| KWin 6.8.4 | Ofrece `wp_color_manager_v1` con PQ, HLG, BT.1886, BT.2020 y luminancias | El sistema admite HDR y color por ventana |
| Decodificación, 240 fotogramas HEVC 4K de 10 bits | GPU (`nvdec-copy`): 1,9 s de CPU. Sin GPU: 19 s | Unas 10 veces menos CPU, con un vídeo sintético |
| RTX 2080 Ti | Decodifica H.264, HEVC y VP9 por Vulkan, **no AV1** | AV1 va por CPU (dav1d) |
| FFmpeg de Fedora (`ffmpeg-free`) | **Sin H.264 ni HEVC** | Hace falta el de RPM Fusion (9.0.3, disponible) |
| mpv de Fedora 45 | 0.41, con libplacebo 7.360 | No vale: lo que necesitamos es posterior (apartado 3) |
| Pantalla Dell U2720Q | HDR10 de 400 nits declarados, sin VRR, 4K solo a 60 y 29,56 Hz | HDR modesto; el cine a 24 fps **va a tirones** a 60 Hz |
| Ajustes de esa pantalla | HDR desactivado, sin perfil ICC, tratada como sRGB | **Hoy nadie puede asegurar aquí el color**, ni con mpv ni con otro |

## 3. La decisión importante: cómo meter mpv en la ventana

Es lo que separa un reproductor bonito de uno fiel.

| Opción | HDR | Interfaz | Veredicto |
| --- | --- | --- | --- |
| **A.** Vídeo dentro de la escena de Qt Quick, como Haruna y `mpvqt` | No: dibuja en una ventana sin espacio de color declarado | Fácil | Descartada: mezcla vídeo e interfaz |
| **B.** Incrustar la ventana de mpv con `--wid` | — | — | Imposible: no existe en Wayland |
| **C.** mpv en su propia ventana, controlado desde fuera | Completo, según la documentación de mpv | Dos ventanas separadas | Solo como plan de reserva |
| **D.** El vídeo en **su propia superficie** de Wayland y la interfaz en otra encima | Posible desde el 22 de noviembre de 2026 | Integrada | **Elegida y probada** |
| **E.** Como la D, pero mpv maneja él mismo la superficie, con Vulkan | Completo | Integrada | Exige parchear mpv. Alternativa si la D no da la talla |

Con la D (y la E), KWin recibe el vídeo con su propio espacio de color y la interfaz aparte, en sRGB. Los controles
no tocan los píxeles de la película y, cuando se ocultan, su superficie desaparece.

**Por qué ahora sí.** Hasta hace un mes, la API para incrustar mpv usaba el renderizador antiguo. El
[PR #18845](https://github.com/mpv-player/mpv/pull/18845) puso en ella `gpu-next`, el moderno, y lo dejó de
serie. Saldrá en mpv 0.43; mientras, se compila mpv desde un commit fijo.

**Lo que mpv no hace por nosotros.** Incrustado, no sabe en qué pantalla está: da por hecho un monitor
corriente. Su código lo dice: *«There is no display to take a color space from and none to hint one to»*.
Nos toca una pieza propia, `ColorSurface`, que es el corazón del proyecto:

1. pregunta a KWin qué admite la pantalla;
2. decide la salida (PQ y BT.2020, o SDR) y se la dice a mpv (`target-trc`, `target-prim`, `target-peak`);
3. etiqueta la superficie con lo mismo, incluidas las luminancias y la gama en que se masterizó la película.

Si 2 y 3 no coinciden, los colores salen mal: es lo primero que hay que cubrir con pruebas. Qt 6.12 sabe
etiquetar una ventana, pero solo con el espacio de color y no con las luminancias, así que lo hará
`ColorSurface` directamente con el protocolo.

**Lo que se pierde con la D frente a la E.** El renderizador es el mismo, pero:

- va sobre OpenGL, porque la API no tiene Vulkan;
- mpv tampoco sabe a cuántos Hz va la pantalla ni cuándo se ve cada fotograma. Hay que decírselo
  (`display-fps-override` y `mpv_render_context_report_swap`), y de eso depende que el cine no dé tirones.

La E lo trae todo hecho, pero mpv abre su propia conexión con Wayland y no admite una ventana ajena, y una
superficie no puede colgar de la de otra conexión. Habría que añadírselo y mantenerlo en cada versión, o
conseguir que lo acepten. Por eso se empezó por la D, y **las medidas de la fase 0** le dan la razón.

### Lo que ha enseñado la prueba de concepto

- **NVIDIA no da ventanas de 10 bits por EGL en Wayland**, aunque KWin las admite. Se dibuja en coma flotante
  de 16 bits, que devuelve sin error cualquier valor de 10.
- **mpv no espera a la pantalla hasta el primer `report_swap`**, y se lanza a cientos de fotogramas por segundo.
  Hay que avisarle una vez al empezar.
- **Un fotograma en cola, siempre.** KWin empieza a componer en cuanto cambia algo, como los controles, y no
  espera a un vídeo que tarda 5 ms en dibujarse: se perdían 16 refrescos por segundo. Con `wp_fifo_v1` y un
  fotograma de adelanto, ninguno. A cambio el vídeo va un refresco por detrás (17 ms a 60 Hz) y mpv no lo
  sabe: en la fase 1 hay que retrasar el audio lo mismo.
- **Si la película cabe en la pantalla, hay que decirle a mpv que no toque nada.** Mide el pico de la imagen y
  se pasa (1053 nits en una de 1000), así que comprimía sin necesidad. El motor lo apaga en ese caso.
- **mpv pierde hasta medio nivel de 10 bits por paso**: guarda el trabajo intermedio en coma flotante de 16 bits y
  NVIDIA trunca. Al ampliar a 4K, un nivel de 1023 como mucho. No se ve, pero el panel no debe decir «exacto».
- **Una pantalla completa con escala del 170 % no mide lo que parece**: 1271 × 1,7 da 2161 líneas y hay 2160.
  El tamaño se toma del modo de la pantalla.

### Lo que ha enseñado el reproductor de diario

- **Las películas se cargan en pausa** y arrancan al verse el primer fotograma. Si no, se perdían de 4 a 6 mientras se
  acordaba el color.
- **Un hilo, una conexión con Wayland.** Con dos hilos esperando en la misma, uno podía llevarse la respuesta del otro:
  1 de cada 100 arranques se quedaba sin ventana.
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

### SDR

**Decidido:** los valores de la película no se tocan, como en MPC-HC. mpv convierte de BT.1886 a gamma 2.2 suponiendo
una pantalla de contraste 1000:1, y eso aclara las sombras (el nivel 43 de 1023 pasa a 69). Queda como opción.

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
| Procesado | Escalado, conversión de tonos, tiempo de GPU | `vo-passes`; la salida, de `ColorSurface`, porque incrustado mpv no da `video-target-params` |
| Salida | Espacio de color, bits y nits que se entregan | `ColorSurface` |
| Compositor | Si KWin transforma la imagen o la pasa directa | `wp_presentation` (`zero_copy`), imagen descrita de la salida |
| Pantalla | HDR, perfil ICC, Hz y nits declarados | KScreen, EDID |
| Cadencia | fps del vídeo frente a Hz y fotogramas a destiempo | `vsync-ratio`, `mistimed-frame-count` |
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
- HDR10, HDR10+, HLG y Dolby Vision (incluido el perfil 7), con la conversión adaptada al brillo de la pantalla.
- El perfil ICC lo aplica KWin. mpv no lo aplica además, porque el color se corregiría dos veces.
- Cambiar el HDR y la frecuencia al ver una película y **dejarlo como estaba** al salir, también si el
  programa se cierra mal. Pregunta la primera vez.
- Esta pantalla no tiene 24 Hz en 4K, pero acepta de 24 a 75 Hz. Un modo propio a 47,952 Hz (cada fotograma,
  dos veces) quitaría los tirones. **Por probar.**
- Perfiles: *Referencia* (sin mejoras ni interpolación), *Equilibrado* y *Bajo consumo*.
- Shaders propios (FSRCNNX, Anime4K…) e interpolación, siempre a petición. Cambian la imagen original, así
  que el panel de fidelidad lo dice.

**Subtítulos**
- SRT, ASS/SSA con sus fuentes, PGS, VobSub y WebVTT. Codificación detectada sola, con opción de corregirla.
- Cargar por menú, arrastrando o por nombre parecido en la carpeta. Dos a la vez.
- Retraso, tamaño, posición y estilo, con vista previa.
- Brillo propio en HDR: mpv pone los de imagen a 1000 nits, demasiado para una pantalla de 400.
- Buscarlos en Internet, más adelante y apagado de serie: revela qué estás viendo.

**Audio**
- Passthrough de Dolby y DTS, elección de salida, retraso y volumen por aplicación.
- El passthrough no admite ajustar la velocidad del audio a la pantalla: si chocan, se avisa.

**Manejo**
- Teclas de MPC-HC de serie y editables: fotograma a fotograma, ir a un tiempo, saltos, velocidad, A-B.
- Recordar la posición, capítulos, lista de la carpeta, miniaturas en la barra, capturas, siempre visible.
- Controles multimedia de Plasma (MPRIS), sin suspensión durante la reproducción y menús de DVD y Blu-ray.

**Aspecto**
- Barra de título propia y controles abajo que se ocultan, como el Reproductor multimedia de Windows 11, pero para quien
  quiere saber y mandar: el resumen de lo que se ve junto a los controles, paneles a un lado sin tapar la película y una
  paleta con todas las órdenes (`Ctrl+K`).
- Tema claro y oscuro con el acento del sistema; a pantalla completa, siempre oscuro.
- Nada de logotipos ni dibujos de Microsoft que no sean libres.

## 6. Fases

### Fase 0. Prueba de concepto
Una ventana mínima, sin aspecto ni ajustes. Contesta a lo que decide todo lo demás:

- [x] mpv (desde `af4a2cd` o posterior) y libplacebo ≥ 7.387 compilan en el contenedor con FFmpeg 9.
- [x] El vídeo sale en su superficie con `nvdec` y sin copias, y la interfaz se ve encima.
- [x] `ColorSurface` entrega PQ de 10 bits y KWin lo trata como tal. Sesión aislada, sin pantalla HDR.
- [x] La imagen coincide con la de `mpv --vo=gpu-next` en los mismos fotogramas. Vista por KWin a 8 bits, SDR: todo a
      ±1 nivel. Carta PQ: igual; película PQ: el 99,96 %. HDR convertido a SDR: hasta 5 niveles en cianes muy
      saturados, lo mismo que difiere mpv entre OpenGL y Vulkan.
- [x] Pasar de un vídeo SDR a uno HDR no da un fogonazo: comprobado a la vista en la pantalla de verdad.
- [x] La cadencia iguala a la de mpv solo: en diez minutos a 24 fps, 14 399 fotogramas y ninguno a destiempo, en los
      dos. Con los controles a la vista y un KWin aislado a 60 Hz. En la pantalla de verdad, ocho segundos en SDR
      y ocho en HDR: ninguno (mpv solo, en HDR, tres con retraso).
- [x] Con los controles ocultos, KWin **no** pasa el vídeo directo: 0 de 480, en SDR y en HDR. Lo compone siempre.
      En NVIDIA con HDR hay [fallos abiertos](http://www.mail-archive.com/kde-bugs-dist@kde.org/msg1226309.html).
- [x] Consumo en 4K HDR: GPU 14 % (mpv, 13 %) y CPU 11 % de un núcleo (mpv, 3 % con Vulkan y 9 % con OpenGL).

Lo de la pantalla real se repite con `scripts/real-screen.sh`: dura un minuto, enciende el HDR y lo deja como estaba.

**Si falla** el color o la cadencia, por orden: proponer a mpv lo que falte en la API; opción E; opción C.

### Fase 1. Reproductor de diario
- [x] Ventana, controles, menús, teclado y pantalla completa con el aspecto de los hermanos.
- [x] Subtítulos y pistas de audio completos. Recordar la posición, MPRIS y no suspender.
- [x] Ajustes (los de imagen, en el apartado 3) y traducción.
- [x] RPM, probado sin instalarlo en el equipo, y en la imagen de Kinoite.
- [ ] CI: escrita como la de los hermanos, pero sin estrenar. El repositorio aún no está en GitHub.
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
- [x] Calidad del dibujo: máxima, equilibrada y ligera. Con la RTX 2080 Ti, 1,9, 0,9 y 0,2 ms por fotograma 4K HDR en
      una ventana de 1800 × 1013.
- [ ] Menús de disco, búsqueda de subtítulos en Internet.
- [ ] Enlace con la página de pantalla de PlasmaCenter para el HDR y el perfil de color.

## 7. Cómo se prueba

- **Color:** patrones con valores conocidos (barras, rampas, picos de 100 a 10 000 nits), dibujados sin
  ventana y comparados con el valor calculado y con mpv. Falla si la diferencia se nota a la vista.
  Ojo al generarlos: un vídeo pedido a FFmpeg como PQ salió marcado como BT.1886. Hay que comprobar
  las etiquetas de cada patrón.
- **Lo medido en la fase 0** se repite con `scripts/fidelity.sh`, en un minuto y sin tocar la sesión: la carta de
  colores, el tamaño a pantalla completa y la cadencia con y sin controles.
- **Veredictos:** con datos de pantalla falsos, uno por cada caso.
- **Interfaz:** `scripts/ui.sh`, que la usa como una persona en la sesión aislada, con capturas.
- **Traducción:** una prueba dice si falta o sobra algún texto.
- **Paquete:** `scripts/rpmtest.sh` y `scripts/kinoite.sh`.
- **En la pantalla de verdad:** el HDR y los cambios de modo, solo a mano y avisando. Ninguna prueba
  automática toca los ajustes de pantalla de la sesión.

## 8. Por decidir

Las dos primeras están hechas según la recomendación, y se pueden cambiar.

| Pregunta | Recomendación |
| --- | --- |
| ¿RPM o Flatpak? | **RPM** con nuestro libmpv y libplacebo dentro, en carpeta propia, y el FFmpeg del sistema más `libavcodec-freeworld`, de RPM Fusion, que le añade H.264 y HEVC. Igual que los hermanos y listo para la imagen. En contra: hay que mantener mpv al día hasta que Fedora lleve la 0.43 |
| ¿Nombre? | «Reproductor multimedia», como en Windows, y `mediaplayer` el programa |
| ¿Cambiar solo el HDR y los Hz? | Preguntar la primera vez y recordarlo. No proponer el HDR si la pantalla no gana casi nada, como la Dell |

Para sacar partido a este equipo desde hoy, sin esperar al reproductor: ponerle a la Dell un perfil ICC (el del
fabricante o, mejor, uno medido con colorímetro) y dejar el HDR apagado, que en ella no aporta casi nada (apartado 3).
