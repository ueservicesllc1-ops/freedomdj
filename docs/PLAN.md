# Freedom DJ – Plan de proyecto

> [!IMPORTANT]
> Se clona la **funcionalidad y flujo de trabajo** (decks, mixer, FX, sampler, video, karaoke, automix, browser, controladores). **No** se copiará código, nombre, logos, skins, sonidos ni textos de VirtualDJ (propiedad de Atomix). La UI será "inspirada en" con identidad propia. Con esto el proyecto es legalmente seguro.

## 1. Investigación: cómo está hecho un DJ software (resumen del manual y de la industria)

Áreas del manual de VirtualDJ (virtualdj.com/manuals/virtualdj.html) a replicar:

| Módulo | Contenido clave |
|---|---|
| **Decks** | Play/Cue/Sync, pitch ±8/16/50 %, Master Tempo (key lock), scratch/vinilo/jog, loops (auto, roll, slicer), hot cues (hasta 32+), saved loops, beatgrid editor, waveform (varias skins/zoom), key/BPM, slip mode, brake/backspin |
| **Stems 2.0** | Separación en vocal / instruments / bass / kick / hihat en tiempo real; pads y faders por stem; Acapella/Instru con Sync de BPM+Key |
| **Mixer** | Gain, EQ 3-4 bandas con kill, filtro por canal, faders, crossfader con curvas, master/booth/headphones (cue/PFL, split cue), VU, limiter, grabación |
| **Efectos** | Más de 100 FX de audio (echo, reverb, flanger, phaser, filter, gater, brake, loop roll…), beat-synced, multi‑FX slots (hasta 5/deck), FX de video y transiciones |
| **Sampler** | Bancos, pads, modos trigger/hold/loop/stutter, samples de audio/video, grabación de samples, Sample editor |
| **Video / Karaoke** | Mezcla de video, scratch de video, salida a 2º monitor/proyector, visuales, textos, logos, CDG/MP4 karaoke, singer queue (Sidelist) |
| **Automix / Sandbox** | Transiciones automáticas, cue‑in/out, Automix editor, Sandbox para preparar mezclas |
| **Browser / Library** | Carpetas, VDJfolders, Smart folders, filtros, búsqueda, historial, iTunes/Rekordbox/Serato import, analizador BPM/Key/Stems, tags, cloud/streaming (Tidal, Beatport, SoundCloud, Beatsource) |
| **Controladores** | MIDI/HID mapping, soporte de Pioneer/Numark/Denon/etc., mapper, scripting (VDJscript), skins XML, plugins (SDK) |
| **Config** | Audio I/O (ASIO/WASAPI/CoreAudio), latencia, timecode (DVS), Broadcast/Record, Remote (app móvil), opciones avanzadas |

### Arquitectura técnica estándar (investigada)
- **3 capas/hilos**: UI · Audio en tiempo real (sin malloc/mutex/IO) · Workers de análisis (BPM, key, waveform, stems).
- **Motor de audio**: Decks → time-stretch/pitch → EQ/FX → mixer → master/cue → driver (ASIO/WASAPI).
- **Beat detection**: onset + tempo + grid (aubio / algoritmos propios).
- **Stems**: modelos Demucs/ONNX con caché offline (y opción near-real-time con GPU).
- **Sync**: reloj maestro con fase y BPM.

## 2. Stack tecnológico recomendado

| Pieza | Elección | Nota de licencia |
|---|---|---|
| Lenguaje | **C++20** (motor) | – |
| Framework app/UI/audio | **JUCE 8** o **Qt 6 + miniaudio/PortAudio** | JUCE es GPL/comercial; Qt LGPL |
| Time‑stretch | **Signalsmith Stretch** (MIT) o Rubber Band (GPL/comercial) | preferir MIT |
| Decodificación | FFmpeg (LGPL) / libsndfile | |
| BPM/Key | aubio (GPL) / **libKeyFinder**/ algoritmo propio | revisar GPL |
| Stems | ONNX Runtime + Demucs/HTDemucs | |
| Video | FFmpeg + OpenGL/Vulkan | |
| BD biblioteca | SQLite | |
| Scripting | Lua o mini‑lenguaje tipo VDJscript | |
| Controladores | RtMidi + hidapi | |
| Plataformas | Windows primero, luego macOS | |

> [!NOTE]
> Alternativa más rápida: UI en **Tauri/Electron + React** con motor C++ vía N-API. Más fácil visualmente pero peor latencia; no recomendado para un clon "exacto".

## 3. Arquitectura

```mermaid
flowchart TD
  UI[UI: decks, mixer, browser, waveforms] --> CMD[Command bus / Scripting]
  CMD --> ENG[Audio Engine RT]
  MIDI[MIDI/HID controllers] --> CMD
  ENG --> D1[Deck 1..4] --> STEM[Stem mixer] --> FX[FX rack] --> MIX[Mixer + EQ + Crossfader]
  SMP[Sampler] --> MIX
  MIX --> MST[Master / Booth / Headphones / Record]
  LIB[(SQLite library)] --> UI
  WORK[Analysis workers: BPM, key, waveform, stems] --> LIB
  VID[Video engine] --> OUT[2nd monitor]
  ENG -.sync.-> VID
```

Módulos (carpetas): `engine/`, `dsp/`, `fx/`, `analysis/`, `library/`, `video/`, `karaoke/`, `controllers/`, `scripting/`, `ui/`, `skins/`, `plugins-sdk/`, `app/`.

## 4. Roadmap por fases

| Fase | Objetivo | Entregable | Est. |
|---|---|---|---|
| **0** | Setup: repo, CMake, CI, estándares, identidad visual "Freedom DJ" | Proyecto compila, ventana vacía | 1–2 sem |
| **1** | Motor de audio: 2 decks, decodificación, play/cue/pitch, mixer básico, salida WASAPI/ASIO | Reproduce 2 pistas y mezcla | 4–6 sem |
| **2** | Análisis: BPM, beatgrid, key, waveform, caché SQLite | Waveforms + BPM correcto | 4 sem |
| **3** | Time‑stretch, Master Tempo, Sync, loops, hot cues, slip, scratch | Mezcla beat‑matched | 4–6 sem |
| **4** | Browser/biblioteca: carpetas, búsqueda, smart folders, tags, importar iTunes/Rekordbox | Biblioteca usable | 4 sem |
| **5** | Mixer completo: EQ, filtros, crossfader curves, PFL/headphones, VU, record | Mixer profesional | 3 sem |
| **6** | FX: framework + 30 efectos base, beat‑sync, multi‑slot | Rack de FX | 5 sem |
| **7** | Sampler + pads (modos de pad) + editor | Sampler completo | 3 sem |
| **8** | Controladores MIDI/HID, mapper, scripting | 3–5 controladores populares | 6 sem |
| **9** | Stems (ONNX), acapella/instru | Stems por deck | 5–6 sem |
| **10** | Video, visuales, 2ª pantalla, transiciones | Mezcla de video | 6–8 sem |
| **11** | Karaoke (CDG/MP4), singer queue | Modo karaoke | 3 sem |
| **12** | Automix + Sandbox | Mezcla automática | 3 sem |
| **13** | Skins XML, plugins SDK, streaming (Tidal/SoundCloud, licencias), Remote app, DVS | Ecosistema | 8+ sem |
| **14** | QA, rendimiento (<10 ms latencia), instalador, beta | v1.0 | 6 sem |

Total aproximado: **12–18 meses** con equipo de 3–5 personas; en solitario mucho más. MVP útil (fases 0–5) ≈ 5–6 meses.

## 5. Riesgos
1. **Latencia/estabilidad del audio** → reglas estrictas de hilo RT, tests de xruns.
2. **Licencias** (GPL, catálogos de streaming, códecs MP3/AAC) → elegir librerías permisivas, acuerdos con proveedores.
3. **Alcance "exacto"** → imposible en un solo release; priorizar por fases/MVP.
4. **Stems en tiempo real** requiere GPU/optimización.
5. **Compatibilidad de hardware** → necesita equipos físicos para probar.

## 6. Decisiones que necesito de ti
1. ¿Plataforma inicial: **Windows**, macOS o ambas?
2. ¿Framework: **JUCE** (más rápido, licencia GPL/comercial) o **Qt** (LGPL)?
3. ¿Equipo/tiempo disponible? ¿Empezamos por el **MVP (fases 0–5)**?
4. ¿Proyecto open‑source o comercial? (afecta licencias)

---

# 7. Decisiones finales: Windows nativo, máxima calidad de sonido

| Área | Decisión |
|---|---|
| Plataforma | Windows 10/11 x64 (luego ARM64). Solo Windows, sin capas multiplataforma que añadan latencia |
| Lenguaje | C++20, MSVC, CMake + vcpkg, instalador MSIX/WiX |
| Audio I/O | **ASIO** (principal, latencia <5 ms) + **WASAPI Exclusive/Event-driven** (respaldo) + WASAPI shared. Multi-salida: master, booth, cascos (cue) en tarjetas distintas |
| Calidad interna | Procesado en **float 32/64-bit**, hasta 96 kHz, headroom interno, dither TPDF en salida, resampler de alta calidad (SoX-VHQ style / libsoxr) |
| Time-stretch | **Rubber Band R3** (mejor calidad, licencia comercial si es cerrado) con fallback a Signalsmith Stretch (MIT); motor "Master Tempo" y key-shift |
| EQ/Filtros | Biquads/linkwitz-riley de fase controlada, EQ 3/4 bandas con kill, filtros resonantes por canal, limiter true-peak en master |
| Decodificación | Media Foundation + FFmpeg (MP3, AAC, FLAC, WAV, AIFF, OGG, ALAC), streaming a RAM con caché |
| UI | **Qt 6 (QML/Qt Quick con backend Direct3D 11/12)** o UI propia sobre Direct2D/DirectComposition; waveforms GPU. Multi‑monitor, DPI‑aware |
| Video | Media Foundation/FFmpeg + D3D11 hardware decode (DXVA), salida a 2ª pantalla |
| Stems | ONNX Runtime con **DirectML** (GPU NVIDIA/AMD/Intel) + caché offline |
| Controladores | WinMM/WinRT MIDI + HID (hidapi), mapper propio |
| Hilos | Audio RT con prioridad MMCSS "Pro Audio", sin asignaciones ni locks en el callback; colas lock‑free |
| Pruebas | Medición de latencia round‑trip, tests de xruns, CI Windows, null‑tests de audio |

**Objetivo de rendimiento:** latencia ≤ 5 ms con ASIO, 0 dropouts en 8 h de uso, 4 decks + 4 stems + 5 FX/deck sin pasar del 25 % de CPU en un i7 reciente.

## Siguiente paso
Fase 0: crear el repositorio en `d:\freedomdj`, estructura de módulos, CMake/vcpkg, app vacía y un test de salida de audio ASIO/WASAPI (tono de prueba).

> [!NOTE]
> Pendiente: ¿open-source o comercial? Define si podemos usar Rubber Band/aubio (GPL) o debemos usar solo librerías MIT/LGPL.

---

# 8. Licencia y modelo de negocio (open source + ingresos)

**Licencia del proyecto: GPL‑3.0.** Es compatible con todo lo que queremos, sin pagar nada:

| Componente | Licencia | ¿Costo? |
|---|---|---|
| Rubber Band R3 (time‑stretch) | GPL | Gratis bajo GPL‑3 |
| aubio (BPM/beats) | GPL | Gratis |
| ASIO SDK (Steinberg) | GPLv3 o propietaria | Gratis bajo GPLv3 |
| Qt 6 | LGPL/GPL | Gratis |
| FFmpeg (build LGPL), libsoxr, SQLite, ONNX Runtime, Demucs | LGPL / MIT / dominio público | Gratis |

> [!NOTE]
> GPL **permite cobrar**. Lo que no se puede es cerrar el código. Verifica con un abogado antes de lanzar, pero este es el modelo estándar (Ardour, Mixxx, Blender).

**Cómo monetizar sin cerrar el código (suscripción opcional):**
1. **Freedom DJ Cloud**: respaldo/sincronización de biblioteca, cue points y playlists entre equipos.
2. **Stems en la nube** para PCs sin GPU (local gratis, nube de pago).
3. **Instalador firmado + actualizaciones automáticas + soporte** (el código es libre; el binario oficial con soporte es de pago).
4. **Packs** de samples, skins y efectos; donaciones/patrocinios (GitHub Sponsors, Open Collective).
5. **Streaming** (Tidal/Beatport/SoundCloud): requiere acuerdos con cada proveedor; se deja para el final.

Alternativa de referencia: **Mixxx** ya es un DJ software GPL; podemos estudiar su arquitectura (no copiar sin respetar GPL, aunque al ser GPL‑3 podríamos incluso reutilizar partes con atribución).
