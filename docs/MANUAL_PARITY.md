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
- [x] Slip Mode y Vinyl Brake (`BRK`) en ambos decks
- [ ] 4 Decks simultáneos (A, B, C, D) y Custom Buttons

## 3. Mixer & Stems 2.0
- [x] Audio Mixer: Trim, EQ 3 bandas con Kill, DJ Filter, Faders, VU LED, Limiter, Crossfader (3 curvas), PFL
- [~] Stems 2.0: perillas `VOCAL / INSTRU / BEAT` en tiempo real (DSP inmediato; luego ONNX HTDemucs DirectML)
- [x] Video Mixer: vista previa central (clic abre/cierra Video Out), Visualizador de audio en vivo (`Spectrum Bars`, `Neon Tunnel`, `Pulse Rings`), 10 transiciones, 5 Video FX (`Strobe`, `Zoom Pulse`, `Cinema Bars`, `Neon Tint`), ventana `VIDEO OUT`
- [x] Scratch Mixer (waveforms verticales duales) y Master Panel (dial Master, Limiter ON, REC directo, diales de Cascos VOL/MIX)

## 4. Browser & Database
- [x] Folder List (Local Music, Videos, Desktop, Downloads, Drives C:/D:/...)
- [x] File List con búsqueda, carga rápida A/B y Drag & Drop
- [x] Side Toolbar (volver a carpeta anterior `<`, anclar accesos directos `+` de carpetas)
- [x] SideView completo de 6 pestañas: `Sidelist`, `Remixes` (recomendaciones por BPM/Key), `Sampler` (8 pads), `Automix`, `Karaoke` (cola de cantantes + banner en Video Out), `Clone` (carpeta clonada)
- [x] Database persistente (caché de BPM, Key Camelot, duración, historial, ratings, regiones Track Cleaner)
- [x] Batch Analyzer (analizar carpeta o archivo en segundo plano), Smart Folders (`History`, `Top Rated`, `120-130 BPM`), `My Lists` (Playlists persistentes) y Pre-Listen Preview Player en File Info
- [ ] Importar iTunes/Rekordbox/Serato / OneLibrary

## 5. Editors
- [x] BPM / Beatgrid Editor (Tap BPM, x2 / ÷2, ajustar primer beat)
- [x] Track Cleaner (regiones Mute/Censor no destructivas en vivo) y Pads Editor
- [ ] POI / Cue Editor, Tag Editor, Automix Editor, Sample Editor, Lyrics Editor, Video Editor

## 6. Settings & Hardware
- [x] Audio Setup (WASAPI por dispositivo, ASIO, Speaker Only, Speaker+Headphone, Stereo-to-Mono Splitter)
- [ ] Audio Inputs (Micrófono, Line-In, Timecode DVS, Loopback)
- [x] Interface (4 layouts)
- [x] Controllers (mapa visual QWERTY completo + atajos activos + detección MIDI USB)
- [ ] Mapeo MIDI/HID completo + VDJscript / Lua scripting
- [x] Options & Tweaks (panel con búsqueda y categorías)
- [x] Record (grabador WAV 48 kHz en vivo)
- [ ] Broadcast real (Icecast / Shoutcast / RTMP) y Remote App (móvil/tablet)
