# CZ-2027

A JUCE plugin port of `upd933.cpp` / `upd933.h` from [mamedev/mame](https://github.com/mamedev/mame), generated using Google AI Studio.

### Demo Song
Click the image below to play the Demo Song.

[![thumb](https://github.com/user-attachments/assets/9556b9e0-440d-4a37-8260-34b35116cf8c)](https://player.vimeo.com/video/1252993114)

### New Function
- "DCW1 Depth Offset" and "DCW2 Depth Offset" have been added as parameters for DAW automation and MIDI control.
- Added external wavetable support (Vital/Serum compatible WAV) with Phase Distortion modulation.
- Added a JP-8000-style Unison (Super SAW) engine with up to 7 voices, Detune, Stereo Spread, Wavetable Spread, and Center/Side Mix controls (expanded to 64-voice polyphony).


## License & Credits

This project is licensed under the **GNU General Public License v3.0 (GPLv3)** (required for open-source distribution with the JUCE framework). See the [LICENSE](LICENSE) file for details.

### Third-Party Acknowledgements
The NEC/Casio uPD933 Phase Distortion synthesis engine in this plugin is ported from [MAME](https://github.com) (`upd933.cpp` / `upd933.h`), which is licensed under the **BSD-3-Clause License**:

> Copyright (c) Devin Acker  
> All rights reserved.  
> Licensed under the BSD-3-Clause License.



