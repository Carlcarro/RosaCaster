# RosaCaster

Encoder de streaming para radio, hecho para **Rosa.FM 107.5**. Toma el audio de la PC (lo que suena en
RadioBOSS, una entrada de línea, un micrófono o una tarjeta ASIO), lo pasa por una cadena de procesamiento
con **plugins VST** y lo envía a uno o varios servidores **Icecast 2 / Shoutcast v1 / v2** al mismo tiempo.

```
 Fuente (loopback / tarjeta / ASIO / stream)
        │
        ▼
 Bus DSP en serie: ganancia → EQ 5 bandas → compresor → plugins VST3/VST2/Winamp → ganancia → limitador
        │
        ├──► Encoder 1: ffmpeg (MP3 128)  ──► Icecast  /rosa
        ├──► Encoder 2: ffmpeg (AAC 64)   ──► Icecast  /rosa-movil
        └──► Encoder 3: ffmpeg (MP3 128)  ──► Shoutcast v2 SID 1
             (cada encoder es un proceso aparte: si uno falla, los demás siguen)
```

## Descargar

Cada vez que se sube un cambio, GitHub compila los programas automáticamente:

1. Entra a la pestaña **Actions** del repositorio y abre la última ejecución verde de
   *Compilar Windows (32 y 64 bits)*.
2. Abajo, en **Artifacts**, descarga:
   - `RosaCaster-win64` — para plugins VST de 64 bits (recomendado).
   - `RosaCaster-win32` — para plugins VST de 32 bits y plugins Winamp DSP (`dsp_*.dll`).
3. Descomprime la carpeta donde quieras (por ejemplo `C:\RosaCaster`) y abre `RosaCaster.exe`.

El zip ya trae `ffmpeg.exe` (el codificador). No hace falta instalar nada más.

> La arquitectura del programa debe coincidir con la de tus plugins. Si tienes plugins de 32 y de 64 bits,
> puedes usar las dos versiones a la vez, cada una con su propia instancia (ver abajo).

## Uso rápido (RadioBOSS → RosaCaster → servidor)

1. **Fuente**: elige *Capturar lo que suena en un dispositivo de reproducción (loopback)* y selecciona la
   tarjeta por la que suena RadioBOSS. Si quieres enviar solo la señal del aire (sin los sonidos de Windows),
   haz que RadioBOSS reproduzca por un cable virtual (VB-Cable, Voicemeeter) y captura ese dispositivo.
   También puedes elegir *Tarjeta de sonido* para una entrada de línea, micrófono o ASIO.
2. **DSP / VST**: activa EQ/compresor si quieres y agrega tus procesadores con *Agregar plugin...*
   (VST3, VST2 `.dll` o Winamp DSP). Doble clic abre la ventana del plugin. Se ejecutan de arriba hacia abajo.
3. **Encoders**: *Agregar* → formato (MP3, AAC, Ogg, Opus, FLAC), bitrate, tipo de servidor, dirección,
   puerto, punto de montaje y contraseña.
4. **Metadatos**: elige *Archivo XML* y apunta al archivo "now playing" que exporta RadioBOSS
   (elemento `TRACK`, plantilla `{ARTIST} - {TITLE}`), o un archivo de texto.
5. Pulsa **INICIAR TRANSMISIÓN**.

La configuración se guarda sola en `%APPDATA%\RosaCaster\<instancia>\config.xml` junto al registro
`rosacaster.log`.

**Escuchar lo que sale al aire:** en *Fuente → Escuchar (monitor)* elige una salida (por ejemplo unos
audífonos USB) y oirás exactamente lo que va a los encoders, con DSP y plugins, sin el retardo del stream.
No elijas la misma salida que estás capturando con el loopback: el audio volvería a entrar y haría eco.

**Respaldo:** en *Opciones → Exportar respaldo (.zip)* se guarda toda la configuración (fuente, DSP,
plugins con sus ajustes, encoders con contraseñas, metadatos, programador). *Importar respaldo (.zip)*
la restaura y reinicia RosaCaster; antes guarda una copia automática de la configuración actual.
Los plugins Winamp DSP (como Stereo Tool) guardan sus propios ajustes: respalda también sus presets.

**Stereo Tool:** la versión Winamp DSP (`dsp_stereo_tool.dll`) es de 32 bits y solo carga en
RosaCaster-win32. Con RosaCaster-win64 usa la versión VST de 64 bits de Stereo Tool.

## Funciones

| Área | Qué hace |
|---|---|
| Captura | Loopback WASAPI (con relleno de silencio para que el servidor no corte), tarjeta WASAPI / DirectSound / ASIO, retransmisión de una URL, tono de prueba |
| DSP | Ganancia de entrada/salida, EQ paramétrico de 5 bandas, compresor, limitador final de picos, opción "plugins antes del EQ" |
| Plugins | VST3 (vía JUCE), VST2 (host propio, sin SDK de Steinberg), Winamp DSP (solo 32 bits). El estado de cada plugin se guarda |
| Encoders | Varios a la vez, cada uno en su propio proceso ffmpeg: MP3, AAC-LC, AAC+ (si tu ffmpeg tiene libfdk_aac), Ogg Vorbis, Opus, FLAC, o un comando personalizado |
| Servidores | Icecast 2 (PUT o SOURCE), Shoutcast v1, Shoutcast v2 (SID). Reconexión automática configurable |
| Metadatos | Texto manual, archivo de texto (primera línea), XML con plantilla, URL. Prefijo, sufijo, filtro de palabras ("jingle;cortina") y texto por defecto. Codificación UTF-8 / Latin-1 automática |
| Estadísticas | Oyentes actuales y pico por encoder y total |
| 24/7 | Programador horario por días, inicio con Windows, reinicio automático si el programa se cae, impedir suspensión, bandeja del sistema, aviso de silencio |
| Monitor | Escucha en otra salida de audio lo mismo que va a los encoders (después del DSP) |
| Respaldo | Exportar / importar toda la configuración en un archivo .zip |
| Instancias | `RosaCaster.exe --instance=Nombre` abre un perfil independiente (otra cadena DSP, otros encoders) |

### Mensajes de error comunes

| Mensaje | Causa |
|---|---|
| Usuario o contraseña incorrectos (401) | Revisa usuario (`source` en Icecast) y contraseña |
| El punto de montaje ya está en uso (403) | Otro encoder ya está conectado a ese mount |
| No se puede conectar a host:puerto | Servidor apagado, puerto bloqueado o dirección mal escrita. En Shoutcast se usa el puerto + 1 |
| El codificador se detuvo | ffmpeg no encontrado o el formato no está disponible (Opciones → *Probar ffmpeg*) |

## Herramienta de prueba (sin interfaz)

```
RosaCasterCli.exe --icecast=servidor:8000/prueba --password=clave --seconds=30 --codec=mp3
RosaCasterCli.exe --shoutcast=servidor:8000 --v2 --password=clave --source=loopback
```

## Compilar uno mismo

Requisitos: Visual Studio 2022 (o más nuevo) con "Desarrollo para el escritorio con C++", CMake 3.22+ y Git.

```bat
git clone https://github.com/Carlcarro/RosaCaster.git
cd RosaCaster
:: 64 bits
cmake -S . -B build64 -A x64
cmake --build build64 --config Release
:: 32 bits
cmake -S . -B build32 -A Win32
cmake --build build32 --config Release
```

JUCE se descarga solo. Para activar ASIO descarga el ASIO SDK de Steinberg y agrega
`-DROSACASTER_ASIO_SDK_DIR=C:\ruta\asiosdk`. Copia `ffmpeg.exe` junto a `RosaCaster.exe`.

En Linux también compila (útil para probar el motor): `cmake -S . -B build -G Ninja && cmake --build build`.

## Licencias

Ver [docs/LICENCIAS.md](docs/LICENCIAS.md).
