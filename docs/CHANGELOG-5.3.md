# OnAir SDR 5.3

Work in progress: what has been added since 5.2.

## New

- **RDS2 on FM**: the station logo, name and text from the three extra RDS2 subcarriers, shown on the FM screen. The FM transmitter sends RDS2 too: switch it on under Advanced and choose a small PNG or JPEG as the logo.
- **AMSS transmit**: AM can now carry the station's name and ID, as OnAir already receives them. In the General receiver's AM, AM broadcast, and AM stereo set to mono.
- **Wide AM, both ways**: AM filters of 20, 30 and 44 kHz with one click, and Auto quality no longer cuts the sound at 10 kHz when the filter is set wide. The transmitter sends AM with sound up to 20 kHz (40 kHz on the air). AM stereo: 15 kHz on receive, 15 and 20 kHz on transmit.
- **HD Radio transmit with real sound**: the microphone, a sound file or a tone now goes out in all forms (MP1, MP3, MA1, MA3 and the new MP11), on the analog signal with stereo and RDS, and on the digital programmes when you add an HDC encoder you build yourself ([how](CODECS.md)). Also new: slogan, call sign and the digital level. MA3 could already be received and sent.

## Fixed

- **SimTX sound gaps**: a larger sound buffer while SimTX is the source, because its data arrives unevenly.
- **AM broadcast transmit**: the microphone and file settings are now those of AM, not of NFM.
