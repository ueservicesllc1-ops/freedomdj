# Freedom DJ — Paridad completa con el Manual de VirtualDJ

Basado en el índice oficial de `https://virtualdj.com/manuals/virtualdj.html`.
Estado: `[x]` Implementado · `[~]` Parcial · `[ ]` Pendiente.

## 1. Top Section & Layout (COMPLETO)
- [x] Barra superior con Layouts (`Starter`, `Essentials`, `Pro`, `Performance`), logo rojo/plateado, reloj del sistema
- [x] Rhythm Wave (doble waveform central con playhead al centro, CBG, Zoom slider/rueda del mouse, Lyrics `.lrc` overlay)
- [x] Beat Keeper (4 beats) + Phrase Indicator (16 beats en Pro)
- [x] Sandbox Mode (preescucha de mezcla en cascos sin afectar el Master en vivo)
- [x] ShoutOut (generador de anuncios de voz TTS nativo con Generate / PFL / Play Master)
- [x] Event Scheduler (automatización por línea de tiempo: Sample, Mix Now, Automix, ShoutOut, Video Text Overlay)

## 2. Decks
- [x] Track Info Display (título, BPM, tiempo restante, overview interactivo)
- [x] Basic Controls (Play/Pause, Cue, Set Cue, Sync, Pitch fader, Master Tempo / Key Lock, Key Shift)
- [x] Jog Wheel giratorio con scratch/scrub + video en vivo dentro del plato
- [x] Loops (`1/2`, `1`, `2`, `4`, `8`, `16` beats, `< [N] >`)
- [x] Pads (`Hot Cues`, `Rolls`, `Loops`, `Sampler`)
- [x] Effects por deck (`Filter`, `Flanger`, `Echo`, `Reverb`, `Cut`)
- [ ] 4 Decks simultáneos (A, B, C, D)
- [ ] Slip Mode, Vinyl Brake / Backspin, Custom Buttons

## 3. Mixer & Stems 2.0
- [x] Audio Mixer: Trim, EQ 3 bandas con Kill, DJ Filter, Faders, VU LED, Limiter, Crossfader (3 curvas), PFL
- [~] Stems 2.0: perillas `VOCAL / INSTRU / BEAT` en tiempo real (DSP inmediato; luego ONNX HTDemucs DirectML)
- [x] Video Mixer: vista previa central, 10 transiciones (`Fade`, `Cut`, `Wipe`, `Slide`, `Vertical Slide`, `Doors`, `Zoom`, `Satellite`, `Blinds`, `Additive`), ventana `VIDEO OUT`
- [ ] Video Visuals / Overlays de texto y logos / 2ª pantalla fullscreen directa
- [ ] Scratch panel / Master panel dedicado

## 4. Browser & Database
- [x] Folder List (Local Music, Videos, Desktop, Downloads, Drives C:/D:/...)
- [x] File List con búsqueda, carga rápida A/B y Drag & Drop
- [x] SideView: `Sidelist`, `Sampler` (8 pads), `Automix` (mezcla automática + Mix Now)
- [ ] SideView: `Karaoke` (CDG/MP4 + cola de cantantes), `Remixes`, `Clone`
- [~] Database persistente (caché de BPM, Key Camelot, duración, historial, ratings, comentarios)
- [ ] Smart Folders / Playlists / Importar iTunes/Rekordbox/Serato / OneLibrary

## 5. Editors
- [~] BPM / Beatgrid Editor (Tap BPM, x2 / ÷2, ajustar primer beat)
- [ ] POI / Cue Editor, Tag Editor, Automix Editor, Pads Editor, Sample Editor, Lyrics Editor, Video Editor, Track Cleaner

## 6. Settings & Hardware
- [x] Audio Setup (WASAPI por dispositivo, ASIO, Speaker Only, Speaker+Headphone, Stereo-to-Mono Splitter)
- [ ] Audio Inputs (Micrófono, Line-In, Timecode DVS, Loopback)
- [x] Interface (4 layouts)
- [x] Controllers (mapa visual QWERTY completo + atajos activos + detección MIDI USB)
- [ ] Mapeo MIDI/HID completo + VDJscript / Lua scripting
- [x] Options & Tweaks (panel con búsqueda y categorías)
- [x] Record (grabador WAV 48 kHz en vivo)
- [ ] Broadcast real (Icecast / Shoutcast / RTMP) y Remote App (móvil/tablet)
