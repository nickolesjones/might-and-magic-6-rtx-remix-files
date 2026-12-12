#!/usr/bin/env python3
# MM6 DX9 - its own sounds, made from nothing but maths (no recordings): rain, storm, rain heard indoors, thunder,
# surf, river, ducks, birds and wing flutters. Run: python3 sounds.py <out dir>. Fixed seeds - the same files every time.
import sys, os, wave
import numpy as np
from scipy import signal

SR = 44100
OUT = sys.argv[1] if len(sys.argv) > 1 else "Sounds"
os.makedirs(OUT, exist_ok=True)


def rng(seed):
    return np.random.default_rng(seed)


def bp(x, lo, hi, order=2):
    s = signal.butter(order, [lo / (SR / 2), hi / (SR / 2)], "band", output="sos")
    return signal.sosfilt(s, x, axis=0)


def lp(x, f, order=2):
    s = signal.butter(order, f / (SR / 2), "low", output="sos")
    return signal.sosfilt(s, x, axis=0)


def hp(x, f, order=2):
    s = signal.butter(order, f / (SR / 2), "high", output="sos")
    return signal.sosfilt(s, x, axis=0)


def pink(n, r):
    w = r.standard_normal(n)
    f = np.fft.rfftfreq(n)
    f[0] = f[1]
    return np.fft.irfft(np.fft.rfft(w) / np.sqrt(f), n)


def brown(n, r):
    w = r.standard_normal(n)
    f = np.fft.rfftfreq(n)
    f[0] = f[1]
    return np.fft.irfft(np.fft.rfft(w) / f, n)


def norm(x, peak=0.89):
    return x * (peak / (np.max(np.abs(x)) + 1e-9))


def save(name, x):
    if x.ndim == 1:
        x = np.stack([x, x], 1)
    x = np.clip(x, -1, 1)
    d = (x * 32767).astype("<i2")
    with wave.open(os.path.join(OUT, name), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(d.tobytes())
    print(f"{name}: {len(x) / SR:.1f} s")


def loopify(x, fade_s=1.5):
    # made longer than needed: the end is faded into the start, so it repeats without a seam
    f = int(fade_s * SR)
    body, tail = x[:-f].copy(), x[-f:]
    t = np.linspace(0, 1, f)[:, None] if x.ndim > 1 else np.linspace(0, 1, f)
    body[:f] = body[:f] * np.sqrt(t) + tail * np.sqrt(1 - t)
    return body


def pan(mono, p):  # p -1 left .. 1 right, equal power
    a = (p + 1) * np.pi / 4
    return np.stack([mono * np.cos(a), mono * np.sin(a)], 1)


def drops(n, r, per_s, f_lo, f_hi, dur_lo, dur_hi, amp, spread=1.0, chirp=True):
    # single raindrops on water / leaves: a small bubble's ring (rising pitch) and a soft tick
    out = np.zeros((n, 2))
    k = int(per_s * n / SR)
    for _ in range(k):
        at = r.integers(0, n - 1)
        d = int(r.uniform(dur_lo, dur_hi) * SR)
        if at + d >= n:
            d = n - at - 1
        if d < 8:
            continue
        t = np.arange(d) / SR
        f0 = r.uniform(f_lo, f_hi)
        f = f0 * (1 + (r.uniform(0.2, 0.9) * t / (t[-1] + 1e-9) if chirp else 0))
        ph = 2 * np.pi * np.cumsum(f) / SR
        env = np.exp(-t * r.uniform(40, 120))
        tick = r.standard_normal(d) * np.exp(-t * 900) * 0.6
        s = (np.sin(ph) * env * r.uniform(0.3, 1.0) + tick) * amp * r.uniform(0.3, 1.0)
        out[at:at + d] += pan(s, r.uniform(-spread, spread))
    return out


def rain(seed, secs, dens, hiss_amp, low_amp, roof=False):
    r = rng(seed)
    n = int((secs + 1.5) * SR)
    hiss = np.stack([pink(n, r), pink(n, r)], 1)
    hiss = bp(hiss, 500, 9000) * hiss_amp
    # slow gusts: the rain thickens and thins
    g = lp(r.standard_normal(n), 0.25, 1)
    g = 0.75 + 0.25 * g / (np.max(np.abs(g)) + 1e-9)
    body = hiss * g[:, None]
    body += lp(np.stack([brown(n, r), brown(n, r)], 1), 300) * low_amp
    body += drops(n, r, dens, 1800, 5200, 0.01, 0.05, 0.6)
    body += drops(n, r, dens * 0.5, 600, 1500, 0.02, 0.08, 0.25)
    if roof:
        body = lp(body, 900, 4) * 1.8
        body += drops(n, r, 1.3, 900, 1800, 0.05, 0.12, 0.7, 0.8, chirp=False) * 0.6  # drips off the eaves
    return norm(loopify(body), 0.7)


def thunder(seed):
    r = rng(seed)
    secs = r.uniform(6.5, 10.0)
    n = int(secs * SR)
    t = np.arange(n) / SR
    near = r.uniform(0, 1)
    out = np.zeros(n)
    # the crack (only when near)
    if near > 0.35:
        c = int(0.7 * SR)
        crack = r.standard_normal(c) * np.exp(-np.arange(c) / SR * 18)
        crack = hp(crack, 1200) * 0.9 * near + lp(crack, 1200) * 0.6
        out[:c] += crack
    # the rolls: bursts of deep noise, each echoing off the sky, fading away
    rum = lp(brown(n, r), 180 + 220 * near, 2)
    rum /= np.max(np.abs(rum)) + 1e-9
    env = np.zeros(n)
    at = 0.05 if near > 0.35 else r.uniform(0.05, 0.4)
    k = r.integers(4, 9)
    for i in range(k):
        a = int(at * SR)
        w = r.uniform(0.4, 1.6)
        seg = np.arange(n - a) / SR
        env[a:] += np.exp(-seg / w) * (1 - np.exp(-seg / 0.06)) * r.uniform(0.4, 1.0) * (0.85 ** i)
        at += r.uniform(0.3, 1.4)
    env *= np.exp(-t / (secs * 0.45))
    out += rum * env * 1.4
    out += lp(r.standard_normal(n), 60) * env * 4  # the deepest boom
    st = np.stack([out, np.roll(lp(out, 400) * 0.9 + out * 0.1, int(0.012 * SR))], 1)
    fade = np.minimum(1, (n - np.arange(n)) / (0.8 * SR))
    return norm(st * fade[:, None], 0.92)


def surf(seed):
    # one wave: the swell rising, the break, the wash running up the sand and fizzing away
    r = rng(seed)
    secs = 9.0
    n = int(secs * SR)
    t = np.arange(n) / SR
    noise = np.stack([pink(n, r), pink(n, r)], 1)
    swell = lp(noise, 350) * (np.clip(t / 2.4, 0, 1) ** 2 * np.exp(-np.maximum(0, t - 2.6) / 1.2))[:, None] * 1.6
    brk = bp(noise, 250, 5000) * (np.exp(-np.maximum(0, t - 2.5) / 0.7) * (t > 2.4) * np.clip((t - 2.4) / 0.15, 0, 1))[:, None] * 1.4
    wash_env = np.clip((t - 2.7) / 0.6, 0, 1) * np.exp(-np.maximum(0, t - 3.2) / 2.2)
    wash = bp(noise, 1500, 11000) * wash_env[:, None] * 0.9
    fizz = drops(n, r, 260, 3500, 9000, 0.003, 0.012, 0.18, chirp=False) * (np.exp(-np.maximum(0, t - 3.5) / 2.5) * (t > 3.0))[:, None]
    out = swell + brk + wash + fizz
    fade = np.clip(t / 0.4, 0, 1) * np.clip((secs - t) / 1.2, 0, 1)
    return norm(out * fade[:, None], 0.85)


def river(seed):
    r = rng(seed)
    secs = 14
    n = int((secs + 1.5) * SR)
    noise = np.stack([pink(n, r), pink(n, r)], 1)
    rush = lp(bp(noise, 200, 3000), 1800, 4) * 0.6
    gur = np.zeros((n, 2))
    for _ in range(int(9 * n / SR)):
        at = r.integers(0, n - 1)
        d = int(r.uniform(0.04, 0.16) * SR)
        if at + d >= n:
            continue
        tt = np.arange(d) / SR
        f0 = r.uniform(280, 950)
        f = f0 * (1 + r.uniform(0.3, 1.2) * tt / tt[-1])
        s = np.sin(2 * np.pi * np.cumsum(f) / SR) * np.sin(np.pi * tt / tt[-1]) ** 2 * r.uniform(0.15, 0.5)
        gur[at:at + d] += pan(s, r.uniform(-0.8, 0.8))
    out = rush + gur + drops(n, r, 25, 1500, 4000, 0.008, 0.03, 0.15)
    return norm(loopify(out), 0.6)


def formant(x, freqs, qs, gains):
    y = np.zeros_like(x)
    for f, q, g in zip(freqs, qs, gains):
        b, a = signal.iirpeak(f / (SR / 2), q)
        y += signal.lfilter(b, a, x) * g
    return y


def quacks(seed):
    r = rng(seed)
    out = np.zeros(int(2.4 * SR))
    at = 0.05
    for i in range(r.integers(3, 5)):
        d = r.uniform(0.13, 0.22)
        n = int(d * SR)
        tt = np.arange(n) / SR
        f0 = r.uniform(230, 300) * (1.15 - 0.3 * tt / d)
        ph = np.cumsum(f0) / SR
        saw = 2 * (ph % 1) - 1
        buzz = saw + 0.25 * r.standard_normal(n)
        v = formant(buzz, [900, 1500, 2600], [5, 6, 8], [1.0, 0.8, 0.4])
        env = np.clip(tt / 0.012, 0, 1) * np.clip((d - tt) / 0.04, 0, 1) * (1 - 0.3 * tt / d)
        a = int(at * SR)
        out[a:a + n] += v * env * r.uniform(0.7, 1.0)
        at += d + r.uniform(0.08, 0.25)
    out = out[:int((at + 0.1) * SR)]
    return norm(pan(out, 0.0), 0.8)


def song(seed, kind):
    r = rng(seed)
    out = np.zeros(int(2.0 * SR))
    at = 0.03
    notes = r.integers(4, 8) if kind == 0 else r.integers(2, 4)
    for i in range(notes):
        if kind == 0:  # quick chirps, each a little sweep up then down
            d = r.uniform(0.05, 0.11)
            n = int(d * SR)
            tt = np.arange(n) / SR
            c = r.uniform(3200, 5200)
            f = c + r.uniform(600, 1500) * np.sin(np.pi * tt / d) * (1 if r.uniform() < 0.6 else -1)
            gap = r.uniform(0.03, 0.09)
        else:  # a whistled note with a trill on it
            d = r.uniform(0.25, 0.45)
            n = int(d * SR)
            tt = np.arange(n) / SR
            c = r.uniform(2400, 3600)
            f = c * (1 + 0.12 * tt / d) + 260 * np.sin(2 * np.pi * r.uniform(28, 40) * tt)
            gap = r.uniform(0.08, 0.2)
        s = np.sin(2 * np.pi * np.cumsum(f) / SR)
        s += 0.18 * np.sin(4 * np.pi * np.cumsum(f) / SR)
        env = np.sin(np.pi * tt / d) ** 1.5
        a = int(at * SR)
        if a + n > len(out):
            break
        out[a:a + n] += s * env
        at += d + gap
    out = out[:int((at + 0.05) * SR)]
    return norm(pan(out, 0), 0.6)


def flutter(seed):
    r = rng(seed)
    secs = 0.9
    n = int(secs * SR)
    t = np.arange(n) / SR
    rate = r.uniform(13, 17) * (1 - 0.35 * t / secs)
    ph = np.cumsum(rate) / SR
    beat = np.clip(np.sin(2 * np.pi * ph), 0, 1) ** 3
    noise = bp(r.standard_normal(n), 250, 2600)
    out = noise * beat * np.clip(t / 0.05, 0, 1) * np.clip((secs - t) / 0.25, 0, 1)
    return norm(pan(out, 0), 0.7)


if __name__ == "__main__":
    save("rain.wav", rain(11, 22, 70, 0.5, 0.25))
    save("heavyrain.wav", rain(12, 22, 220, 1.0, 0.7))
    save("rain_indoor.wav", rain(13, 22, 90, 0.7, 0.5, roof=True))
    save("heavyrain_indoor.wav", rain(14, 22, 240, 1.0, 0.8, roof=True))
    for i in range(6):
        save(f"thunder{i + 1}.wav", thunder(100 + i))
    save("beach.wav", surf(21))
    save("river.wav", river(22))
    save("ducks.wav", quacks(31))
    save("birdchirp.wav", song(41, 0))
    save("birdchirp2.wav", song(42, 1))
    save("birdflutter.wav", flutter(43))
