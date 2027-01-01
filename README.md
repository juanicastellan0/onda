# Onda

Reproductor de música y video locales para Linux, escrito en C++20. Interfaz nativa JUCE y
reproducción con GStreamer sobre PulseAudio/PipeWire.

## Uso

Abrí **Onda** desde Aplicaciones, ejecutá `onda [archivos...]`, o hacé doble clic en
un archivo de audio o video después de instalarlo como predeterminado.

- Abrir varios archivos, agregar carpetas y arrastrar archivos/carpetas a la ventana.
- La onda ocupa toda la ventana. **Biblioteca** y **Cola** abren un panel a la
  izquierda solo cuando hace falta; Onda recuerda cuál quedó abierto.
- **Biblioteca** empieza en `~/music/neobox`, con carpetas primero y los archivos de
  audio de cada nivel. Doble clic o Enter abre una carpeta o reproduce una canción;
  **+** o Shift + Enter la agrega a la cola sin interrumpir. Los iconos de arriba
  suben de nivel, vuelven al inicio y releen la carpeta.
- **Cola** permite agregar carpetas, vaciar y quitar temas.
- Cola con anterior/siguiente, aleatorio y repetición de tema o cola. El aleatorio
  pasa por todos los temas antes de repetir, y **Anterior** vuelve al que sonó antes.
- Doble clic en una canción de la cola para escucharla; Supr o **×** la quita.
- Forma de onda en colores: cada línea tiene un único color, el promedio de sus graves
  (verde), medios (azul) y agudos (claro) según cuánto suena cada uno. La altura es el
  pico real del audio y lo ya escuchado se atenúa. La línea amarilla queda fija en el
  centro y el audio se desplaza detrás, también al buscar en pausa y en los extremos
  del archivo.
  Abre con 8 segundos visibles, con análisis cada 2 ms (500 puntos por segundo),
  dibujo a la resolución física de la pantalla y actualización de hasta 60 Hz.
  Se calcula en segundo plano y se guarda en caché. Los resúmenes por niveles
  conservan los picos al alejar el zoom sin recorrer toda la canción por cuadro.
- Clic sobre la onda para buscar; arrastrarla a la derecha retrocede y a la
  izquierda avanza. Rueda para zoom hasta una ventana de 100 ms; Shift + rueda
  para buscar. La franja inferior permite navegar por toda la canción. El valor
  entre − y + indica los segundos visibles; un clic vuelve a 8.
- **Video:** ocupa el lugar de la onda, que se achica y comparte una sola línea con los
  controles; ahí sirve para buscar. **V**
  alterna entre el video y la onda de su sonido. **F** o doble clic activa la pantalla
  completa, donde los controles se esconden al dejar quieto el mouse; Esc sale. La
  rueda y ↑/↓ cambian el volumen, y la pantalla no se apaga mientras se reproduce.
- **Subtítulos:** usa los incluidos en el video y los archivos `.srt`, `.ass`, `.ssa` o
  `.vtt` con el mismo nombre (`peli.srt`, `peli.es.srt`). **S** los cambia o apaga; el
  botón de pistas permite elegir también el idioma del audio.
- Si el procesador no llega a decodificar un video muy pesado, saltea imágenes y
  mantiene el sonido al día.
- Elegir la salida en **Escuchar en**: sistema, parlantes, USB, HDMI o Bluetooth
  conectado, según los dispositivos que exponga el sistema. La posición y el
  estado de pausa se conservan al cambiar. Si una salida se desconecta, usa la
  del sistema y vuelve a la elegida cuando se conecta de nuevo. No cambia la salida global de otras aplicaciones.
- Guarda cola, volumen y salida seleccionada. Los archivos que no estén disponibles,
  por ejemplo en un disco desconectado, conservan su lugar y se saltean. Al iniciar desde el menú, recupera
  la cola en pausa. Abrir un archivo desde el escritorio inicia su reproducción.
- Una sola instancia: los archivos abiertos desde el escritorio van a la ventana existente.
  Se envían por un socket privado de la sesión (`$XDG_RUNTIME_DIR/onda.sock`).

Atajos: Espacio para reproducir/pausar; ←/→ para retroceder/avanzar 5 segundos;
Ctrl+O para abrir; +/− para zoom; 0 para ver la canción completa; B para la
biblioteca; C para la cola; F para pantalla completa; V para video u onda; S para subtítulos.

WAV, MP3, FLAC, Ogg/Vorbis, Opus, M4A/AAC y videos MP4, WebM y MKV (H.264, VP8) están
cubiertos por las pruebas. MPEG-TS (`.ts`) y AV1 necesitan `gstreamer1.0-plugins-bad`. Otros
formatos dependen de los decodificadores GStreamer instalados. Asociar todos los
tipos MIME de audio del escritorio no implica que exista un decodificador para
cada formato histórico o propietario. Las listas M3U/PLS y archivos auxiliares de
otros formatos no son canciones decodificables.

## Compilar en Ubuntu 24.04

Necesita CMake, Ninja, un compilador C++20, los headers que pide JUCE en Linux y
GStreamer con sus plugins base/good/bad/ugly/libav:

```bash
sudo apt install build-essential cmake ninja-build pkg-config \
  libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
  gstreamer1.0-plugins-{base,good,bad,ugly} gstreamer1.0-libav \
  libx11-dev libxext-dev libxrandr-dev libxinerama-dev libxcursor-dev \
  libfreetype-dev libfontconfig1-dev
git clone --depth 1 --branch 9.0.2 https://github.com/juce-framework/JUCE.git ../JUCE
```

Sin `-DJUCE_SOURCE_DIR`, CMake busca JUCE en `../neobox/third_party/JUCE`.

Con headers de GStreamer/GLib ya instalados:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DJUCE_SOURCE_DIR="$PWD/../JUCE"
cmake --build build -j 2
ctest --test-dir build --output-on-failure
```

Si faltan esos headers, `bash scripts/bootstrap.sh` descarga los paquetes de
desarrollo con APT y los extrae únicamente en `.deps/`, sin sudo ni cambios a
los paquetes del sistema. Los runtimes se siguen usando desde el sistema.

## Instalar / desinstalar

```bash
bash scripts/install.sh --default
# Si ya está compilado y probado:
bash scripts/install.sh --no-build --default
# Quitar la instalación y restaurar asociaciones que todavía usen Onda:
bash scripts/install.sh --uninstall
```

La instalación copia el binario a `~/.local/share/onda/Onda`, crea el comando
`~/.local/bin/onda`, un icono y una entrada en el menú. `--default` registra y
verifica las asociaciones `audio/*` y `video/*` del escritorio y sus contenedores.
Antes guarda las aplicaciones predeterminadas anteriores en
`~/.local/share/onda/previous-defaults.json` para poder restaurarlas.
Sin `--default` instala la aplicación sin cambiar las asociaciones.

Preferencias: `${XDG_CONFIG_HOME:-~/.config}/onda/settings.json`.
Ondas: `${XDG_CACHE_HOME:-~/.cache}/onda/waveforms/`; ocupan hasta
512 MB y se borran primero las que hace más que no se usan. Se regeneran si cambia el tamaño, la fecha del archivo o la versión del análisis. Las ondas anteriores de
64 puntos/s se regeneran una vez al abrir el audio. No convierte ni modifica los
archivos originales.

## Validación

`onda_tests` verifica bandas por frecuencia, picos, caché, zoom, seis formatos,
reproducción/pausa, búsqueda, cambio de salida conservando posición, fin de pista
y recuperación después de un archivo inválido. Usa una salida silenciosa.

`bash scripts/check.sh` compila y ejecuta las pruebas del motor, de instalación,
del explorador gráfico, de instancia única, de restauración de sesión y de video (requiere Xvfb).
La prueba del instalador usa directorios XDG temporales: comprueba asociaciones,
restauración y respeto de una elección posterior sin cambiar las del usuario.

`build/onda_tests --real-output` repite el recorrido con los dispositivos reales
a volumen cero, sin cambiar los valores del sistema.

El modo de integración `Onda --smoke-test /ruta/fixture.wav /ruta/captura.png`
abre la GUI real, reproduce en silencio, pausa, busca, hace zoom y cambia de
salida; captura la ventana y termina con código 0 si las verificaciones pasan.
Ejecutarlo con `XDG_CONFIG_HOME` y `XDG_CACHE_HOME` temporales para aislar ajustes.

`python3 tests/test_browser.py` prueba el explorador en una GUI real con Xvfb y
directorios temporales: carpeta inicial, filtrado de audio, navegación, reproducción,
agregado a cola, estados de carpetas vacías o inexistentes y que ningún control se
superponga, también a 720×420. Guarda capturas en `build/test-artifacts/browser*.png`. No modifica la biblioteca del usuario.

`python3 tests/test_video.py` genera un video con subtítulos y lo reproduce en la ventana
real: imagen, búsqueda exacta, vista de onda, pantalla completa y todos los tamaños.

`python3 tests/test_keys.py` comprueba que el teclado funcione antes del primer clic.

`python3 tests/test_instance.py` abre Onda varias veces con ajustes temporales y verifica
que los archivos lleguen a la primera ventana, también tras un cierre inesperado.

`xvfb-run -a build/onda_artefacts/Release/Onda --waveform-tests build/test-artifacts/waveform`
verifica la línea central, movimiento de un mismo transitorio entre cuadros,
espacios antes/después del archivo, zoom, gestos de búsqueda y dibujo HiDPI.
Las capturas quedan en el directorio indicado.

## Referencias y reutilización

- NeoBox: adaptación en streaming del análisis de onda con filtros Linkwitz-Riley
  de cuarto orden a 150 Hz y 2,5 kHz, mezcla de colores y navegación con overview.
- Los reproductores web locales aportan el flujo de abrir/previsualizar y controles
  directos; no se incorpora una web ni un servidor a la aplicación.
- API oficial: [playbin](https://gstreamer.freedesktop.org/documentation/playback/playbin.html),
  [appsink](https://gstreamer.freedesktop.org/documentation/app/appsink.html),
  [DeviceMonitor](https://gstreamer.freedesktop.org/documentation/gstreamer/gstdevicemonitor.html).

## Licencia

Onda se distribuye bajo la [GNU AGPLv3](LICENSE). JUCE y GStreamer mantienen sus
propias licencias; Onda usa JUCE bajo la AGPLv3.
