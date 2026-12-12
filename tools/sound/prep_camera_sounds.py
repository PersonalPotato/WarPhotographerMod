"""War Photographer: cuts the camera sounds for the game from the "SLR SFX" recordings.

    python tools/sound/prep_camera_sounds.py <folder with shot.wav and wind.wav>

Source: "SLR SFX" by LoveYourDemons, https://loveyourdemons.itch.io/slr-sfx, licensed CC0 1.0. Attribution isn't
required; we credit it anyway (Sounds/WarPhotographer/Camera/CREDITS.md). The shutter is a Yashica FX-3 Super 2000 at
1/125 s, the advance a Yashica FX-D Quartz with no film in it. Only the cut files are in the repo; download the pack
from the page above to rebuild them.

Writes Sounds/WarPhotographer/Camera/Samples/:
  WP_Camera_Shutter.wav  the mirror and shutter, with the silence and a stray click before it trimmed off.
  WP_Camera_Wind.wav     the advance lever's ratchet, then its spring return. The recording waits about 0.4 s with
                         the lever thrown out; that pause is cut so the stroke is closer to the game's (0.35 s,
                         WP_Settings.m_fFilmAdvanceTime).
Both are downmixed to mono, so the engine plays them positioned at the camera, faded in and out over 3 ms at every
cut so no cut clicks, and peak-normalised to -1 dBFS. Standard library only.
"""

import math
import os
import struct
import sys
import wave

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Sounds", "WarPhotographer", "Camera", "Samples")
FADE_S = 0.003
PEAK_DBFS = -1.0

# Pieces of each source file to keep, in seconds, joined in order.
CUTS = {
    "WP_Camera_Shutter.wav": ("shot.wav", [(0.225, 0.56)]),
    "WP_Camera_Wind.wav": ("wind.wav", [(0.285, 0.69), (1.045, 1.30)]),
}


def read_mono(path):
    with wave.open(path, "rb") as w:
        if w.getsampwidth() != 2:
            raise SystemExit(path + ": expected 16-bit PCM")
        channels, rate, frames = w.getnchannels(), w.getframerate(), w.getnframes()
        data = struct.unpack("<%dh" % (frames * channels), w.readframes(frames))
    mono = [sum(data[i * channels:(i + 1) * channels]) / channels for i in range(frames)]
    return mono, rate


def cut(samples, rate, start, end):
    piece = samples[int(start * rate):int(end * rate)]
    fade = int(FADE_S * rate)
    for i in range(min(fade, len(piece))):
        g = i / fade
        piece[i] *= g
        piece[-1 - i] *= g
    return piece


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    src = sys.argv[1]
    os.makedirs(OUT, exist_ok=True)
    for name, (source, pieces) in CUTS.items():
        samples, rate = read_mono(os.path.join(src, source))
        out = []
        for start, end in pieces:
            out += cut(samples, rate, start, end)
        scale = math.pow(10, PEAK_DBFS / 20) * 32767 / max(abs(v) for v in out)
        with wave.open(os.path.join(OUT, name), "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(rate)
            w.writeframes(struct.pack("<%dh" % len(out), *(round(v * scale) for v in out)))
        print("%s: %.3f s from %s" % (name, len(out) / rate, source))


if __name__ == "__main__":
    main()
