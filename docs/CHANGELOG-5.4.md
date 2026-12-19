# OnAir SDR 5.4

5.4 brings much more control to analog TV, a number of requested features, and fixes.

## Analog TV

- Any raster: set the lines, the frame rate and the aspect yourself, or pick a preset.
- Manual sync: set the line and frame sync by hand when the automatic lock cannot find it, and set the picture polarity yourself. A polarity set by hand now stays as you set it.
- USB, LSB and VSB reception, each with a BFO and its own filters.
- Analog TV transmit, including narrow band TV on USB, LSB and VSB.

## OnAir server as the radio

- The desktop app can use an OnAir server as its radio, with no IQ over the link: Radio > Add network radio > OnAir server, then paste the link the server prints. The app tunes the server and shows its spectrum, waterfall and sound, at about 0.5 Mbit/s, so mobile data is enough.
- Each mode's own screens (tables, maps, decoded text, pictures) fill from the server's results.
- Scheduled jobs on the server: in Schedule, choose Jobs run on: The OnAir server. The jobs run there with the app shut and record IQ, sound and the decoded results. A past run's results can be shown again on the mode's screens.

## Transmit

- DAB / DAB+ carries your own sound: the microphone or any sound file, coded live as DAB+ (AAC) or DAB (MPEG Layer II).
- Up to four DAB services, each with its own sound (your audio, two tones, a melody or silence), coding, bit rate, sample rate, stereo or mono, protection level, service ID, programme type and slide show. The ensemble ID, UTF-8 labels and the transmitter's TII code can be set too.
- ATSC 3.0 sends your own picture or video file with its sound, encoded into the programme (up to 64 s of it go round).
- HD Radio AM: the analog AM level and the reduced digital bandwidth can be set.
- DVB-SH and ISDB-S send your transport stream or video file, or the multiplex with your programme names, like the other TV modes.

## Radiosonde prediction

- SondeHub has limited its public flight predictor to approved apps, so OnAir SDR no longer uses it. OnAir SDR's own predictor now does the whole job: while a sonde climbs it shows the path, the burst with its time and height, and the landing with its uncertainty circles.
- The wind forecast and terrain download for the prediction is now on by default (Offline mode still turns it off).
- "Predict now" in "me / prediction" works the prediction out again at once with a fresh wind forecast.

## New

- Waterfall: finer colour steps (16-bit levels with a dithered colour table, no colour bands) and a row per screen pixel of its height (no stretched, blocky rows); the soft look keeps its 512 rows.
- Waterfall: smooth scrolling. The picture slides by a part of a row on every screen refresh (60 or 120 Hz, the display's own rate) and the spectrum line eases between frames, instead of jumping a row about 30 times a second.
- Spectrum: the line is anti-aliased at full screen resolution at any point count, with a soft band behind it from the lowest to the highest level inside each pixel (View > Spectrum > Noise spread band).
- Spectrum: "Sharper detail (reassignment)" puts the power of strong carriers at the frequency they really sit at, so tones and lines come out thinner in the spectrum and waterfall. It costs a few times the spectrum CPU, so it is off by default.
- Waterfall: an even background. The radio's roll-off at the edges of the span is taken off the picture so the noise is evenly dark across the band; signals keep their level above it (Waterfall settings > Even background, on by default; display only).
- Android: HD Radio has its own **Sound** tab: the station and logo, emergency alerts, the programs HD1, HD2 ... with song title, artist, album and album art, a **Listen** button per program, and the HDC codec imported in Settings > Codecs (build steps in docs/CODECS.md).
- Whole span: a skip list. The Skip button of a carrier, or Settings > Skip (MHz), keeps frequencies and ranges from taking one of the decoders (#971).
- Background brightness: choose how light or dark the background is. Graphite is the new default.
- The large "Choose a mode" window is back as an option, next to the compact mode picker.
- The show-spectrum button sits in the title bar of the mode window.
- Memories:
  - A "Save changes" button puts the current settings into the selected memory and keeps its name, group and notes.
  - A memory also keeps the spectrum and waterfall view: the frequency span and both dB ranges.
  - Shift+click on a group, or its right-click menu, folds or opens every group.
  - Memory names are shown next to calls in the DMR, TETRA and wide tables.
- Mouse wheel over the spectrum zooms the frequency only. Ctrl zooms both, Alt zooms the level.
- DMR: IDs and talkgroups can be shown as Tier III fleet numbers (328-20-223).
- DVB-T and DVB-T2: channel widths down to 125 kHz (1 MHz, 500, 333, 250 and 125 kHz).
- Airband: an Airport column, and channel lists you can save, load and bring back.
- Channelised voice: right-click a channel to ignore it.
- ADS-B map: a helicopter icon.
- Map: the info box of a station has a Track choice: normal, highlighted with each report and its length, or hidden.
- FM: listening to the SCA audio subcarriers (67 and 92 kHz) is offered on every station, each marked when it is heard.
- Quansheng UV-K1 / UV-K5 V3 with the KScope app on the F4HWN firmware: Advanced > Quansheng scope shows the levels the radio sweeps over its USB cable, and a click makes the radio listen there (Mac and Linux).
- USRP: a field for UHD device arguments, and `--args` on the command line.
- Airspy: 12-bit sample packing can be switched on.
- Sample rates of 12, 13, 14 and 15 Msps.
- Keys for volume, the listening filter and transmit.
- Android: the HackRF RF amplifier, LNA and VGA can each be set in the radio settings, and the gain slider covers the full range again.
- ELAD FDM-S2 over USB, at 192 kHz to 6.144 MHz, with its attenuator. The radio needs ELAD's own FPGA image loaded first. Untested on a real FDM-S2: reports are welcome.

## Fixed

- TETRA: text messages over the transport layer (protocol 0x82 / 0x89) and plain ASCII under any other protocol or coding scheme show as text, not hex (#973).

- DMR: calls encrypted with ARC4 (enhanced privacy) are decrypted with a key you imported; the receiver never used your DMR keys (#972).
- The Favourites row of the mode list is always there, so mode favourites are found; the star at the top bar bookmarks a frequency (#977).
- AMBE voice (DMR, NXDN, dPMR, D-STAR, P25 phase 2): a clean frame skips the slow error correction, as was always meant (it never did).

- ISDB-S transmit: the main stream sent empty packets instead of the programme.

- DRM+: in the VHF bands DRM now gets its 100 kHz width, so the radio's DC spike no longer lands inside the DRM+ channel.
- Building from source on older Linux systems (glibc before 2.25) failed on a missing header.
- The analog TV raster window kept its place in every language.

## Thanks

venglin for the spectrum analyser and USRP fixes, and everyone who reported bugs and asked for features on GitHub and Discord.
