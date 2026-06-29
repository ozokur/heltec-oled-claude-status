#!/usr/bin/env python3
"""
Mac sistem sesi -> FFT -> 32 bant -> USB Serial -> Heltec ESP OLED

Sistem sesini BlackHole sanal cihazindan yakalar, log-spaced 32 banda
ayirir, normalize/smooth eder ve ESP'ye 60 fps frame gonderir.

Protokol:  0xAA 0x55 + 32 byte (her biri 0..63 = bar yuksekligi px)

Kurulum:
  brew install blackhole-2ch          # veya https://existential.audio/blackhole/
  pip3 install sounddevice numpy pyserial

  Audio MIDI Setup -> Multi-Output Device olustur (Hoparlor + BlackHole 2ch).
  Sistem ses cikisini bu Multi-Output Device'a al -> hem duyarsin hem yakalanir.

Calistirma:
  python3 spectrum_sender.py                 # cihaz/portu otomatik bulmaya calisir
  python3 spectrum_sender.py --list          # ses cihazlarini listele
  python3 spectrum_sender.py --device "BlackHole" --port /dev/cu.usbserial-0001
"""

import argparse
import sys
import time

import numpy as np
import serial
import sounddevice as sd
from scipy.signal import butter, sosfilt

# --- Sabitler ---
NUM_BARS   = 16          # ESP ile esit olmali
MAX_H      = 63          # ESP OLED bar maksimum yuksekligi (px)
SAMPLERATE = 48000
FFT_SIZE   = 4096        # 20 Hz'i ayirmak icin (bin 11.7 Hz, ~85ms). Temiz ayrim: 8192
BLOCK      = 256         # 48000/256 = 5.3ms -> cok taze. ESP 50fps'e frenli, yirtilma yok
FPS        = SAMPLERATE / BLOCK

F_MIN      = 20.0        # bar modu: en dusuk bant alt sinir (Hz)
F_MAX      = 1000.0      # bar modu: en yuksek bant ust sinir (Hz)

BASS_LO    = 20.0        # daire modu: RMS bandi alt sinir (Hz)
BASS_HI    = 80.0        # daire modu: RMS bandi ust sinir (Hz)
MAX_W      = 128         # vu modu: bar maksimum genisligi (ESP ile esit, tum ekran)
BASS_GAMMA = 1.5         # vu modu: >1 -> bar dipte durur, sadece guclu bass'ta firlar
ATTACK_REL = 0.55        # vu modu: bar inerken yumusatma (dusuk=yavas inis)

ATTACK     = 1.00        # yukselirken aninda (DMX gibi sert)
DECAY      = 0.85        # duserken de cok hizli (DMX strobe hissi)
AGC_DECAY  = 0.9995      # otomatik kazanc: tepe degeri yavas dusurulur


def find_serial_port():
    import serial.tools.list_ports
    ports = list(serial.tools.list_ports.comports())
    for p in ports:
        if "usbserial" in p.device or "SLAB" in (p.description or "") or "CP210" in (p.description or ""):
            return p.device
    return ports[0].device if ports else None


def find_input_device(name_hint):
    devices = sd.query_devices()
    # once isim ipucu
    if name_hint:
        for i, d in enumerate(devices):
            if d["max_input_channels"] > 0 and name_hint.lower() in d["name"].lower():
                return i
    # sonra BlackHole / Loopback otomatik
    for i, d in enumerate(devices):
        if d["max_input_channels"] > 0 and any(
            k in d["name"].lower() for k in ("blackhole", "loopback", "soundflower")
        ):
            return i
    return None


def build_band_edges():
    """Log-spaced 32 bant icin FFT bin indeks sinirlari."""
    freqs = np.fft.rfftfreq(FFT_SIZE, 1.0 / SAMPLERATE)
    edges = np.logspace(np.log10(F_MIN), np.log10(F_MAX), NUM_BARS + 1)
    idx = np.searchsorted(freqs, edges)
    idx = np.clip(idx, 1, len(freqs) - 1)
    return idx


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", choices=["bars", "vu"], default="bars",
                    help="bars: 16 bant spektrum | vu: 20-80Hz yatay VU metre")
    ap.add_argument("--list", action="store_true", help="ses cihazlarini listele ve cik")
    ap.add_argument("--device", default=None, help="giris cihazi adi (orn: BlackHole)")
    ap.add_argument("--port", default=None, help="seri port (orn: /dev/cu.usbserial-0001)")
    args = ap.parse_args()

    if args.list:
        print(sd.query_devices())
        return

    dev = find_input_device(args.device)
    if dev is None:
        print("HATA: Giris cihazi bulunamadi. BlackHole kurulu mu?")
        print("  --list ile cihazlari gor, --device ile elle sec.")
        sys.exit(1)
    print(f"Giris cihazi: [{dev}] {sd.query_devices(dev)['name']}")

    port = args.port or find_serial_port()
    if not port:
        print("HATA: Seri port bulunamadi. --port ile belirt.")
        sys.exit(1)
    print(f"Seri port:    {port} @ 115200")

    ser = serial.Serial(port, 115200, timeout=0.1)
    # ESP'yi temiz reset'le (DTR/RTS)
    ser.setDTR(False); ser.setRTS(True); time.sleep(0.15)
    ser.setRTS(False); time.sleep(0.5)
    ser.reset_input_buffer()

    mode = args.mode
    band_idx = build_band_edges()
    TILT = np.linspace(1.0, 2.2, NUM_BARS).astype(np.float32)
    window = np.hanning(FFT_SIZE).astype(np.float32)
    ring = np.zeros(FFT_SIZE, dtype=np.float32)
    smoothed = np.zeros(NUM_BARS, dtype=np.float32)
    bass_smooth = 0.0
    agc_peak = 1e-6
    agc_floor = 0.0          # daire modu: sessizlik tabani (min takibi)
    header = bytes([0xAA, 0x55])

    # vu modu: 20-80 Hz zaman-domeni bandpass (dusuk gecikme, FFT yok)
    sos = butter(2, [BASS_LO, BASS_HI], btype="band", fs=SAMPLERATE, output="sos")
    zi = np.zeros((sos.shape[0], 2), dtype=np.float64)

    def callback(indata, frames, time_info, status):
        nonlocal ring, smoothed, bass_smooth, agc_peak, agc_floor, zi
        mono = indata.mean(axis=1) if indata.ndim > 1 else indata

        if mode == "vu":
            # 20-80 Hz bandpass + RMS -> dusuk gecikmeli bass enerjisi
            filt, zi = sosfilt(sos, mono, zi=zi)
            val = float(np.max(np.abs(filt)))           # blok tepe genligi: aninda, faza bagimsiz
            # tepe: hizli yukari, yavas asagi (kalibrasyon)
            agc_peak = max(agc_peak * AGC_DECAY, val, 1e-9)
            # taban: aninda asagi, cok yavas yukari (sessizlik seviyesi)
            if val < agc_floor:
                agc_floor = val
            else:
                agc_floor += (val - agc_floor) * 0.001
            span = agc_peak - agc_floor
            norm = (val - agc_floor) / span if span > 1e-9 else 0.0
            norm = min(max(norm, 0.0), 1.0)
            if norm < 0.05:                 # gurultu kapisi
                norm = 0.0
            norm = norm ** BASS_GAMMA       # >1: dipte dursun, vurusta firlasin
            # yukari ANINDA, asagi yumusak (snappy attack, kontrollu release)
            if norm >= bass_smooth:
                bass_smooth = norm
            else:
                bass_smooth += (norm - bass_smooth) * ATTACK_REL
            width = int(np.clip(bass_smooth * MAX_W, 0, MAX_W))
            try:
                ser.write(header + bytes([width]))
            except serial.SerialException:
                pass
        else:
            # bars modu: ring buffer + FFT
            n = len(mono)
            if n >= FFT_SIZE:
                ring = mono[-FFT_SIZE:].astype(np.float32)
            else:
                ring = np.roll(ring, -n)
                ring[-n:] = mono
            spec = np.abs(np.fft.rfft(ring * window))
            # 32 bant spektrum (log buyukluk) - vektorlu
            bands = np.maximum.reduceat(spec, band_idx[:NUM_BARS]).astype(np.float32)
            bands = np.log1p(bands) * TILT
            agc_peak = max(agc_peak * AGC_DECAY, float(bands.max()), 1e-6)
            norm = np.clip(bands / agc_peak, 0.0, 1.0)
            coef = np.where(norm > smoothed, ATTACK, DECAY)
            smoothed += (norm - smoothed) * coef
            heights = np.clip(smoothed * MAX_H, 0, MAX_H).astype(np.uint8)
            try:
                ser.write(header + heights.tobytes())
            except serial.SerialException:
                pass

    print(f"Yayinda. Hedef ~{FPS:.0f} fps. Cikis: Ctrl+C\n")
    try:
        with sd.InputStream(device=dev, channels=2, samplerate=SAMPLERATE,
                            blocksize=BLOCK, callback=callback, dtype="float32",
                            latency="low"):
            while True:
                time.sleep(0.5)
    except KeyboardInterrupt:
        print("\nDurduruldu.")
    finally:
        # ekrani sifirla
        try:
            ser.write(header + bytes(1 if mode == "vu" else NUM_BARS))
            ser.close()
        except Exception:
            pass


if __name__ == "__main__":
    main()
