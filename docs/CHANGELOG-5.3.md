# OnAir SDR 5.3

Work in progress: what has been added since 5.2.

## New

- **RDS2 on FM**: the station logo, name and text from the three extra RDS2 subcarriers, shown on the FM screen. The FM transmitter sends RDS2 too: switch it on under Advanced and choose a small PNG or JPEG as the logo.
- **AMSS transmit**: AM can now carry the station's name and ID, as OnAir already receives them. In the General receiver's AM, AM broadcast, and AM stereo set to mono.
- **Wide AM, both ways**: AM filters of 20, 30 and 44 kHz with one click, and Auto quality no longer cuts the sound at 10 kHz when the filter is set wide. The transmitter sends AM with sound up to 20 kHz (40 kHz on the air). AM stereo: 15 kHz on receive, 15 and 20 kHz on transmit.
- **HD Radio transmit with real sound**: the microphone, a sound file or a tone now goes out in all forms (MP1, MP3, MA1, MA3 and the new MP11), on the analog signal with stereo and RDS, and on the digital programmes when you add an HDC encoder you build yourself ([how](CODECS.md)). Also new: slogan, call sign and the digital level. MA3 could already be received and sent.
- **Amateur TV transmit**: a new signal in the transmitter's list. FM-ATV for 23 cm and above, with colour (PAL or NTSC), sound on a subcarrier and the usual pre-emphasis; AM-TV for 70 cm; and 32-line narrow band TV. The picture is the test card with your callsign, a video file or a camera.
- **FM television sound**: Analog TV set to FM video now plays the sound. It finds the subcarrier by itself, and the pre-emphasis amateur stations use can be switched on.
- **Transmit-only SoapySDR radios**, such as FL2000 adapters, are offered for transmit and no longer sit in the receive list.
- **PlutoSDR fast streaming**: an optional faster network stream for Plutos whose firmware has it. Off by default, in the radio's settings.
- **PlutoSDR with libiio 1.x**: its compatibility library now works.
- **TETRA voice on Android**: with the voice decoder you install yourself, as on the desktop. There is a "Voice decoder" tile that says whether it was found.
- **ATSC 3.0 on Android**: the service list with a choice of service, and AC-4 sound through an optional decoder.
- **DVB picture subtitles on Android**.
- **LoRa raw**: more transmit options and narrow bandwidths.

## Fixed

- **HD Radio**: no sound and no station name on real stations in 5.2. Short name and slogan now show on real stations, and the "needs at least 1.5 Msps" warning no longer appears when the sample rate is enough.
- **Band buttons**: 80 m, 20 m and the other bands in Shortwave opened the wrong frequency when a wrong one had been remembered.
- **Maps**: the mouse wheel zooms the map and no longer resizes the panes around it.
- **Spectrum**: the button to show or hide the spectrum is back in the Receiver layout, also on F6.
- **OOK/ASK**: the table and the CSV file have the whole frame, not only its start.
- **DRM**: the buttons to choose a service are in the Radio tab.
- **Modes button**: its arrow no longer covers the name of the mode.
- **Recordings**: large recordings (RF64) can be trimmed.
- **Weather fax** from a clean sound input, and **pagers** whose baud rate is a little off.
- **RSPdx HDR mode** below 2 MHz: stations were on the wrong frequency or broken up. The RSP filter also follows a sample rate you choose yourself. Without HDR mode, long and medium wave no longer fill with noise at some gains.
- **PlutoSDR**: the sample format shows before the first rescan.
- **Fast radios**: a larger sample buffer above 32 Msps, so short bursts lose nothing.
- **FM**: the station filter at 500 kHz, and tuning after the spectrum had been moved.
- **DTMB and CMMB**: channel width detected correctly, and less processor use.
- **Windows**: a crash at start on some PCs.
- **Linux**: the packages bring a newer window library, with Wayland.
- **Analog TV transmit**: the microphone or file sound was dull, and a long transmission used more and more memory.
- **SimTX sound gaps**: a larger sound buffer while SimTX is the source, because its data arrives unevenly.
- **AM broadcast transmit**: the microphone and file settings are now those of AM, not of NFM.

## Thanks

- **MUSTARDTIGERFPV**: PlutoSDR fast streaming, the larger sample buffer, the Windows start crash (#875-#879).
- **PWxDev**: ATSC 3.0, AC-4 and DVB subtitles on Android, DTMB and CMMB, DRM sound.
- **viamarit**: RSPdx HDR mode and filter, long wave gain, FM filter and tuning fixes (#932, #935).
- **aeburriel**: transmit-only SoapySDR radios (#910).
- **Sasasu**: PlutoSDR with libiio 1.x (#934).
- **konodoki**: LoRa raw transmit options.
- **Gianluca Boiano**: the newer window library in the Linux packages.
- **mariuszkrzaczkowski**: Polish translations (#914).

Thanks also to everyone who reported the issues above.
