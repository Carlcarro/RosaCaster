# Licencias de RosaCaster y sus componentes

RosaCaster es código original escrito para Rosa.FM. No contiene código, binarios ni marcas de RadioCaster
(DJSoft.net); solo implementa funciones parecidas.

| Componente | Licencia | Qué implica |
|---|---|---|
| **JUCE 9** (interfaz, audio, host VST3) | AGPLv3 **o** licencia comercial de JUCE | Uso libre bajo AGPLv3: si **distribuyes** RosaCaster a terceros debes entregar también el código fuente. Para uso propio de la emisora no hay obligación. Si algún día se quisiera vender o distribuir cerrado, hace falta una licencia JUCE (existe un plan "Starter" gratuito para ingresos bajos; revisa los términos vigentes en juce.com). |
| **VST3 SDK** (incluido en JUCE) | MIT (desde la versión 3.8) | Sin restricciones prácticas. |
| **Host VST2** (`Source/Dsp/Vst2Host*`, `Vst2Abi.h`) | Código propio | No usa el SDK VST2 de Steinberg (ya no se distribuye). Implementa la interfaz binaria para cargar efectos. |
| **ASIO SDK** (opcional) | GPLv3 (Steinberg lo liberó en 2025) o licencia propietaria de Steinberg | Compatible con AGPLv3. Si se compila sin el SDK, ASIO simplemente no aparece. "ASIO" es marca de Steinberg. |
| **ffmpeg.exe** (se entrega junto al programa) | GPL (compilación de BtbN con libmp3lame, libopus, libvorbis) | Se usa como programa separado (proceso externo), no se enlaza. Se incluye su licencia en `ffmpeg-LICENSE.txt`. Su código está en ffmpeg.org y github.com/BtbN/FFmpeg-Builds. |
| **LAME** (dentro de ffmpeg) | LGPL | Cubierto por lo anterior. |
| **Logo y fondo de Rosa.FM** | Propiedad de Rosa.FM | Aportados por la emisora para su uso en este programa. |
