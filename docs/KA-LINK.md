# KA Link: external modes for OnAir

Version 1.0 (draft, 2026-12-20). This document is dedicated to the public domain (CC0 1.0): anyone may implement it.

KA Link lets OnAir receive and transmit modes that live in a separate program (a "mode app": KAAL, KAVL, KAMS, ...). OnAir does not contain the modes and never needs the app's code. Any OnAir version that speaks protocol major 1 works with any mode app that speaks major 1. A new mode in an app appears in OnAir with no OnAir update.

## 1. Discovery

Each running mode app writes a manifest file and removes it on exit:

| OS | Folder |
|---|---|
| macOS | `~/Library/Application Support/KA Link/apps/` |
| Linux | `$XDG_RUNTIME_DIR/ka-link/apps/` (else `~/.local/state/ka-link/apps/`) |
| Windows | `%LOCALAPPDATA%\KA Link\apps\` |

File name `<app-id>.json`, readable by the user only:

```json
{"app": "kaal", "name": "OnAir KAAL", "version": "2.7", "protocol": [1, 0],
 "port": 53917, "token": "9f1c...32 hex...", "pid": 4242}
```

OnAir reads the folder at start and when it changes, ignores files whose pid is not running, and connects to `127.0.0.1:<port>`. Fallback when no manifest is found: port 7373, no token, only behind an explicit OnAir setting that is off by default. Only localhost is ever used.

## 2. Transport

TCP on 127.0.0.1. Every message is a frame:

| Bytes | Field |
|---|---|
| 4 | length of the rest, little endian |
| 1 | kind: 0 = JSON control, 1 = IQ, 2 = audio, 3 = video, 4 = image, 5 = data |
| 4 | channel id (0 = control; otherwise the id from `open`) |
| n | payload |

All multi-byte binary fields, in frame headers and payload headers, are little endian. The largest frame is 16 MiB (length field ≤ 16,777,216); a bigger one is a protocol error and the receiver closes the connection.

JSON control messages are UTF-8 objects with a `"type"` field. Unknown types and unknown fields are ignored. Binary payloads start with a small header given per kind below.

## 3. Hello and the mode list

OnAir sends first:

```json
{"type": "hello", "protocol": [1, 0], "client": "OnAir", "version": "5.4", "token": "9f1c...", "caps": ["rx", "tx", "audio", "video", "video_av1", "image", "data", "map", "table", "status", "log", "signal", "station", "settings", "audio_live", "video_live"]}
```

The app checks the token (wrong token: `{"type":"error","code":"token"}` and close). If the protocol major differs, it answers with an error and closes. Otherwise:

```json
{"type": "welcome", "protocol": [1, 0], "app": "kaal", "name": "OnAir KAAL", "version": "2.7",
 "modes": [
  {"id": "kaantv", "name": "KAAN-TV", "family": "KAAN", "group": "KA modes",
   "rx": true, "tx": true,
   "rate": 768000, "rates": [768000, 1000000], "width": 470000,
   "outputs": ["audio", "video", "status", "log"],
   "tx_inputs": ["video_file", "audio_file", "text"],
   "settings": [{"key": "colour", "label": "Colour", "kind": "bool", "value": true}],
   "help": "Analog TV with sound, 470 kHz wide."}
 ]}
```

- `rate`: the IQ sample rate the mode wants (centred). `rates`: others it accepts.
- `width`: occupied width in Hz, for OnAir's display and filters.
- `settings`: generic controls OnAir draws (kinds `bool`, `int`, `float`, `choice` with `choices`, `text`, `file`). Changes go back as `set`.
- OnAir lists each mode as its own entry in the group (default "KA modes"), labelled with the app name and version. The app may send `modes` again at any time when its list changes.

## 4. Receive

OnAir opens a receive channel:

```json
{"type": "open", "channel": 1, "mode": "kaantv", "dir": "rx", "rate": 768000, "format": "cs16", "centre_hz": 433920000}
```

Formats: `cs16` (default), `cf32`, `cs8`. The app answers `{"type":"opened","channel":1}` or an error.

IQ frames (kind 1) from OnAir carry a 16-byte header, then the samples:

| Bytes | Field |
|---|---|
| 8 | sample counter of the first sample (from 0 at open) |
| 8 | centre frequency in Hz (float64; may change while open) |

The sample counter counts every sample since open, including samples OnAir dropped, so the app sees a gap as a jump in the counter. A different sample rate needs close and a new open; the centre frequency may change while open.

Flow control: the app sends `{"type":"credit","channel":1,"samples":N}` to allow N more samples. OnAir never blocks its radio: when it has no credit it drops samples and counts them in `{"type":"dropped","channel":1,"samples":N}`. The app sends its first credit for about 0.5 s of samples.

The app sends results back on the same channel:

| Kind / type | Payload | OnAir shows it as |
|---|---|---|
| 2 audio | header: rate u32, channels u8, then float32 interleaved PCM | the audio output |
| 3 video | header: codec u8 (0 = raw I420, 1 = raw RGBA, 2 = AV1 OBU stream), width u16, height u16, pts u64 µs; then the frame (codec 2: the OBUs of one temporal unit) | the video window |
| 4 image | the same `id` replaces the earlier picture with that id (slideshow); a new id adds a picture | |
| 4 image | header: format u8 (0 = PNG, 1 = JPEG), id u32; then the file | the picture panel |
| 5 data | a file or text, header: kind u8 (0 file, 1 text), name length u16, name; then bytes | received files list |
| JSON `status` | `{"items":[{"key":"Lock","text":"Locked","lamp":"good"}]}` (`lamp`: good, warn, bad, off) | status lamps |
| JSON `log` | `{"text":"Station: Radio Kris"}` | the result log |
| JSON `table` | `{"name":"Services","columns":[...],"rows":[[...]]}` (replaces) | a table |
| JSON `map` | `{"id":"LY1ABC","lat":..,"lon":..,"label":"..","icon":".."}` | the map |
| JSON `signal` | `{"snr_db":17.2,"locked":true,"offset_hz":-120}` | the signal meter |
| JSON `station` | `{"name":..,"bio":..,"services":[..],"now":..,"next":..}` | the station panel |

Video: raw frames (kind 3, codec 0/1) for small sizes, or AV1 (codec 2) when OnAir lists `video_av1` in its caps; OnAir may ask for a smaller raw size with `{"type":"set","channel":1,"key":"video_size","value":"640x360"}` when it cannot decode AV1. Patented codecs (H.264, HEVC) are not part of the protocol. an app may instead send `{"type":"video_url","url":"http://127.0.0.1:.../"}` for its own stream. Unknown kinds are ignored.

OnAir closes with `{"type":"close","channel":1}`.

## 5. Transmit

OnAir opens a transmit channel and pulls IQ from the app:

```json
{"type": "open", "channel": 2, "mode": "kaantv", "dir": "tx", "rate": 768000, "format": "cs16", "centre_hz": 433920000}
```

Content for the transmitter is set with `set` (the mode's `settings`, including `file` inputs: OnAir passes a path the user chose, or sends the file as a kind 5 frame when the app is remote from the file). `{"type":"start","channel":2}` and `{"type":"stop","channel":2}` control it.

Live inputs: a mode whose `tx_inputs` lists `audio_live` or `video_live` takes live sound or pictures from OnAir: OnAir sends kind 2 audio frames (same header as receive) and kind 3 video frames (codec 0, I420) on the tx channel, within credit the app gives with `{"type":"credit","channel":2,"input":"audio","ms":N}` (or `"input":"video","frames":N`). Files work as before.

OnAir asks for samples with credit (`{"type":"credit","channel":2,"samples":N}`), and the app sends IQ frames (kind 1, same header) up to that credit. If the app falls behind, OnAir sends zeros (the sample counter still counts them) and counts `underruns`; it never stops the transmission for this. OnAir never blocks transmission for band or licence reasons (it may warn).

The app reports progress in `status`/`log` and may send `{"type":"tx_done","channel":2}` when a finite transmission ends.

## 6. Other messages

- `{"type":"set","channel":1,"key":"colour","value":false}`: change a setting (channel 0 = app-wide).
- `{"type":"ping","t":123}` / `{"type":"pong","t":123}`: every 2 s; 10 s without one closes.
- `{"type":"error","channel":1,"code":"...","text":"plain words"}`.
- `{"type":"show","mode":"kavl"}`: ask the app to bring its own window forward (for things OnAir cannot show).

## 7. Versions

`protocol` is `[major, minor]`. Same major = compatible. New minors only add optional fields, types, kinds or caps. Each side ignores what it does not know and checks the other's `caps` before relying on something.

## 8. Security

Localhost only. The token in the manifest (readable only by the user) must match. The app never opens files outside what the user chose in OnAir or in the app.

## 9. Implementation notes (KA Link 1.0, decided while building libkalink)

These close gaps in the text above. A conforming peer follows them.

- **Both sides ping**: each side sends `ping` every 2 s and answers every `ping` with `pong` (same `t`). Any received frame counts as life; 10 s without one closes. The hello must arrive within 5 s of connecting.
- **First message** must be `hello`; anything else gets `error` code `hello` and a close.
- **Error codes**: `token`, `protocol`, `hello` (close the connection); `mode`, `dir`, `format`, `rate`, `channel`, `open` (refuse one open, connection stays).
- **`modes` message**: `{"type":"modes","modes":[...]}`, same objects as in `welcome`; replaces the earlier list.
- **`underrun` message**: OnAir tells the app `{"type":"underrun","channel":2,"samples":N}` (zeros inserted), like `dropped` for receive. Optional for OnAir.
- **`opened`** carries `channel`, `mode`, `rate`, `format`; `open` must give `rate` or the mode's `rate` is used. Channel ids are chosen by OnAir (>= 1), unique per connection.
- **Credit** is additive. Receive: the app grants, OnAir spends; samples beyond credit are dropped, never queued. Transmit: OnAir grants samples (the app caps the sum at 4 s) and the app never sends more IQ than granted. A `credit` that has an `input` field is the app granting live input (`ms` for audio, `frames` for video); one without is IQ credit, sent by the receiver of the IQ.
- **TX frame counter**: the app's counter in tx IQ frames counts the samples the app has sent; OnAir's own stream counter (with inserted zeros) is separate.
- **Unknown message type or channel**: ignored. IQ frames shorter than 16 bytes or for unknown channels are ignored.
- **App-wide `set`** (channel 0) goes to the app, not to a mode. Settings for a mode arrive on its open channel.
- **Fallback port** (7373, no token): only when the app is started for it; the token check is then off.
- **Binary layout** (all little endian): IQ `cs16` = int16 I, int16 Q (scale 1/32768); `cs8` = int8 pairs (1/128); `cf32` = float32 pairs. Audio payload: rate u32, channels u8, float32 PCM. Video: codec u8, width u16, height u16, pts u64, data. Image: format u8, id u32, file. Data: kind u8, name length u16, name, bytes.
