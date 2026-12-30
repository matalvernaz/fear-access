# make_sounds.py puts the mod's sound cues into build/game/FEARAccess/Sounds, as the game's own sound engine plays them (audio.c): mono, 44.1 kHz, 16-bit WAV, like the game's own sounds. Four short recordings, all in the public domain, come from the repository's sounds folder (sounds/CREDITS.md says whose they are and what was done to them). The two constant wall sounds are made here as seamless loops, and the aim sound's four cues are made here too. The output is build output, copied into the game by tools/install.py and by the setup.
#
# Usage: python -I tools/make_sounds.py [output folder]

import math
import os
import random
import shutil
import struct
import sys
import wave

RATE = 44100

# The recorded cues, three clearly different timbres for what walking tells: an air whoosh (a side opening up), a soft pop (a side closing in), a low wooden knock (blocked). The click is the sound check's, played left and then right.
RECORDED = ["wall.wav", "opening.wav", "closing.wav", "blocked.wav"]

# The constant wall sounds hold their loudest level (a wall right there) in the file, so the game's 0 to 100 volume covers the whole way from silence to that: twice the levels that were tuned by ear on Nov 14 (builds 0.0.11 and 0.0.12, the hiss at 0.16 and the hum at 0.25 of the sounds below), so the Accessibility page's Wall sounds slider has room both ways and its default, 50, is that level.
HISS_LEVEL = 0.32
HUM_LEVEL = 0.5

# The side hiss: white noise through a one-pole low-pass (about 300 Hz) and a DC blocker, so it's soft, low and centred on zero, at three times the filter's output (as build 0.0.7 made it live). Two seconds of it loop without a seam: the noise repeats, the filters run over it twice, and the second time round is kept, so the filters' state at its end is the state at its start.
HISS_SECONDS = 2
HISS_GAIN = 3.0
HISS_LOW_PASS = 0.04
DC_BLOCKER = 0.995

# The ahead hum: a 150 Hz sine at half scale. At 44.1 kHz one cycle is exactly 294 samples, so a second of it (150 cycles) loops without a seam.
HUM_HZ = 150
HUM_AMPLITUDE = 0.5

# The aim sound (src/plugin/aimcue.h says what each cue means): four short one-off cues, since the game's sound engine can't change a playing sound's pitch. All of it sits well above the wall hum, so the two are never mistaken for each other.
# The tone for "your view is on it": two soft notes together, a fifth apart, swelling in and fading out.
AIM_ON_HZ = (330.0, 495.0)
AIM_ON_SECONDS = 0.2
AIM_ON_AMPLITUDE = 0.11
AIM_ON_FADE_IN = 0.03
AIM_ON_FADE_OUT = 0.07

# The beeps for "your view has left it": each starts on the same note and is over in a tenth of a second. The flat one stays on that note, the rising one glides up a fifth and the falling one down a fifth, so which way to look is in the beep's own shape and no note has to be remembered. A little of the octave above keeps them clear on small speakers.
AIM_BEEP_HZ = 660.0
AIM_BEEP_RISES_TO = 990.0
AIM_BEEP_FALLS_TO = 440.0
AIM_BEEP_SECONDS = 0.1
AIM_BEEP_AMPLITUDE = 0.25
AIM_BEEP_OCTAVE = 0.2
AIM_BEEP_FADE_IN = 0.004
AIM_BEEP_FADE_OUT = 0.035


def write_wave(path, samples):
	peak = max(abs(sample) for sample in samples)
	if peak >= 1.0:
		raise SystemExit(f"{path} would clip (peak {peak:.2f}).")
	frames = struct.pack(f"<{len(samples)}h", *(int(round(sample * 32767.0)) for sample in samples))
	with wave.open(path, "wb") as output:
		output.setnchannels(1)
		output.setsampwidth(2)
		output.setframerate(RATE)
		output.writeframes(frames)
	rms = math.sqrt(sum(sample * sample for sample in samples) / len(samples))
	return peak, rms


def make_hiss():
	count = RATE * HISS_SECONDS
	generator = random.Random(1234)
	white = [generator.uniform(-1.0, 1.0) for _ in range(count)]
	low = 0.0
	blocker_in = 0.0
	blocker_out = 0.0
	samples = []
	for lap in range(2):
		for value in white:
			low += HISS_LOW_PASS * (value - low)
			blocked = low - blocker_in + DC_BLOCKER * blocker_out
			blocker_in = low
			blocker_out = blocked
			if lap == 1:
				samples.append(blocked * HISS_GAIN * HISS_LEVEL)
	return samples


def make_hum():
	count = RATE
	return [HUM_AMPLITUDE * HUM_LEVEL * math.sin(2.0 * math.pi * HUM_HZ * index / RATE) for index in range(count)]


def faded(samples, fade_in, fade_out):
	# A raised-cosine swell at the start and fade at the end, so a one-off cue starts and ends on silence without a click.
	count = len(samples)
	rise = max(1, int(RATE * fade_in))
	fall = max(1, int(RATE * fade_out))
	shaped = []
	for index, sample in enumerate(samples):
		gain = 1.0
		if index < rise:
			gain = 0.5 - 0.5 * math.cos(math.pi * index / rise)
		if count - 1 - index < fall:
			gain *= 0.5 - 0.5 * math.cos(math.pi * (count - 1 - index) / fall)
		shaped.append(sample * gain)
	return shaped


def make_aim_on():
	count = int(RATE * AIM_ON_SECONDS)
	samples = [sum(AIM_ON_AMPLITUDE * math.sin(2.0 * math.pi * hz * index / RATE) for hz in AIM_ON_HZ) for index in range(count)]
	return faded(samples, AIM_ON_FADE_IN, AIM_ON_FADE_OUT)


def make_aim_beep(ends_at):
	# The note glides from the beep's own to ends_at by equal ratios in equal times, which is how a glide sounds even.
	count = int(RATE * AIM_BEEP_SECONDS)
	phase = 0.0
	samples = []
	for index in range(count):
		hz = AIM_BEEP_HZ * (ends_at / AIM_BEEP_HZ) ** (index / (count - 1))
		samples.append(AIM_BEEP_AMPLITUDE * (math.sin(phase) + AIM_BEEP_OCTAVE * math.sin(2.0 * phase)))
		phase += 2.0 * math.pi * hz / RATE
	return faded(samples, AIM_BEEP_FADE_IN, AIM_BEEP_FADE_OUT)


def check_ends(name, samples):
	# A one-off cue has to start and end on silence.
	if abs(samples[0]) > 0.001 or abs(samples[-1]) > 0.001:
		raise SystemExit(f"{name} doesn't start and end on silence ({samples[0]:.4f}, {samples[-1]:.4f}).")


def check_seam(name, samples):
	# Where the loop wraps, the step from the last sample to the first should look like any other step.
	steps = [abs(samples[index + 1] - samples[index]) for index in range(len(samples) - 1)]
	typical = sorted(steps)[len(steps) * 99 // 100]
	seam = abs(samples[0] - samples[-1])
	if seam > typical * 1.05:
		raise SystemExit(f"{name} has a seam where it loops ({seam:.5f} against a typical step of {typical:.5f}).")


def check_recorded(path):
	with wave.open(path, "rb") as source:
		if (source.getnchannels(), source.getsampwidth(), source.getframerate()) != (1, 2, RATE):
			raise SystemExit(f"{path} isn't mono, 16 bits and {RATE} Hz.")
		return source.getnframes() / RATE


def main(arguments):
	checkout = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
	output = arguments[0] if arguments else os.path.join(checkout, "build", "game", "FEARAccess", "Sounds")
	os.makedirs(output, exist_ok=True)

	for name, samples in (("hiss.wav", make_hiss()), ("hum.wav", make_hum())):
		check_seam(name, samples)
		peak, rms = write_wave(os.path.join(output, name), samples)
		print(f"{name}: {len(samples) / RATE:.1f} s loop, peak {peak:.3f}, rms {rms:.4f}")

	for name, samples in (("aim_on.wav", make_aim_on()), ("aim_level.wav", make_aim_beep(AIM_BEEP_HZ)), ("aim_up.wav", make_aim_beep(AIM_BEEP_RISES_TO)), ("aim_down.wav", make_aim_beep(AIM_BEEP_FALLS_TO))):
		check_ends(name, samples)
		peak, rms = write_wave(os.path.join(output, name), samples)
		print(f"{name}: {len(samples) / RATE * 1000.0:.0f} ms, peak {peak:.3f}, rms {rms:.4f}")

	for name in RECORDED:
		source = os.path.join(checkout, "sounds", name)
		seconds = check_recorded(source)
		shutil.copyfile(source, os.path.join(output, name))
		print(f"{name}: {seconds * 1000.0:.0f} ms, from the sounds folder")
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
