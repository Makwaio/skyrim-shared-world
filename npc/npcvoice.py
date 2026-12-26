"""Gives NPCs a voice, on the processor: Pocket TTS with its own built-in voices. Started by npchelper.py, needs the
Python it is installed in. POST /speak?voice=vera&pitch=0.9 with the text, the answer is speech the way the game
servers send it (VoiceCodec.h: 16000 samples a second, IMA ADPCM)."""
import argparse, ctypes, math, os, sys, threading, urllib.parse
from fractions import Fraction
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import numpy as np
import torch
from pocket_tts import TTSModel
from scipy.signal import resample_poly

RATE = 16000
STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157,
         173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707,
         1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635,
         13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]
INDEX = [-1, -1, -1, -1, 2, 4, 6, 8]


def adpcm(samples):
    """The same as VoiceCodec::Encode."""
    if len(samples) % 2:
        samples = np.append(samples, samples[-1])
    values = samples.tolist()
    if not values:
        return b""
    out = bytearray(int(values[0]).to_bytes(2, "little", signed=True) + b"\0\0")
    now, at, low = values[0], 0, 0
    for i, value in enumerate(values):
        step = STEPS[at]
        diff, code, delta = value - now, 0, step >> 3
        if diff < 0:
            code, diff = 8, -diff
        if diff >= step:
            code |= 4
            diff -= step
            delta += step
        if diff >= step >> 1:
            code |= 2
            diff -= step >> 1
            delta += step >> 1
        if diff >= step >> 2:
            code |= 1
            delta += step >> 2
        now = max(-32768, min(32767, now - delta if code & 8 else now + delta))
        at = max(0, min(88, at + INDEX[code & 7]))
        if i & 1:
            out.append(low | code << 4)
        else:
            low = code
    return bytes(out)


class Mouth:
    def __init__(self):
        self.model = TTSModel.load_model()
        self.voices = {}
        self.lock = threading.Lock()

    def speak(self, text, voice, pitch):
        with self.lock:
            if voice not in self.voices:
                self.voices[voice] = self.model.get_state_for_audio_prompt(voice)
            audio = self.model.generate_audio(self.voices[voice], text).numpy().reshape(-1)
        ratio = Fraction(RATE / (self.model.sample_rate * pitch)).limit_denominator(60)
        audio = resample_poly(audio, ratio.numerator, ratio.denominator)
        loud = np.flatnonzero(np.abs(audio) > 0.01)  # no silence before and after
        if not len(loud):
            return b""
        audio = audio[max(0, loud[0] - 400):loud[-1] + 1600]
        level = math.sqrt(float(np.mean(audio ** 2)))  # every voice as loud as the others
        audio = np.clip(audio * min(6.0, 0.1 / max(level, 1e-4)), -0.98, 0.98)
        return adpcm((audio * 32767).astype(np.int16))


class Handler(BaseHTTPRequestHandler):
    mouth = None

    def log_message(self, *_):
        pass

    def reply(self, code, body=b""):
        self.send_response(code)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        self.reply(200, b"ok")

    def do_POST(self):
        size = int(self.headers.get("Content-Length") or 0)
        path, _, query = self.path.partition("?")
        if path != "/speak" or size > 2000 or self.headers.get("Origin"):
            return self.reply(404)
        q = urllib.parse.parse_qs(query)
        try:
            pitch = max(0.6, min(1.6, float(q.get("pitch", ["1"])[0])))
            self.reply(200, self.mouth.speak(self.rfile.read(size).decode("utf-8", "replace"), q.get("voice", ["javert"])[0], pitch))
        except ConnectionError:
            pass
        except Exception as e:
            print(repr(e), file=sys.stderr, flush=True)
            self.reply(500, repr(e).encode())


def leave_with(parent):
    """A helper that was stopped the hard way can't stop this one."""
    kernel = ctypes.windll.kernel32
    kernel.OpenProcess.restype = ctypes.c_void_p
    handle = kernel.OpenProcess(0x100000, False, parent)
    if handle:
        kernel.WaitForSingleObject(ctypes.c_void_p(handle), 0xFFFFFFFF)
    os._exit(0)


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("--port", type=int, default=8353)
    p.add_argument("--threads", type=int, default=4)
    p.add_argument("--parent", type=int, default=0)
    a = p.parse_args()
    if a.parent:
        threading.Thread(target=leave_with, args=(a.parent,), daemon=True).start()
    torch.set_num_threads(a.threads)
    Handler.mouth = Mouth()
    ThreadingHTTPServer(("127.0.0.1", a.port), Handler).serve_forever()