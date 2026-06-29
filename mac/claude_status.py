#!/usr/bin/env python3
"""
Claude Code durumu + 5 saatlik limit -> USB Serial -> Heltec ESP OLED

Claude Code hook'lari:
  - ~/.claude/claude_oled_state         : idle / thinking / question
  - ~/.claude/claude_5h_window          : aktif 5h penceresinin baslangic epoch'u
Bu daemon ikisini de okur, kalan sureyi hesaplar ve ESP'ye gonderir.
Animasyon/blink ESP'de uretildigi icin burada surekli yayina gerek yok;
durum degisince + 1 sn heartbeat (geri sayim minutece guncellensin).

Protokol:  0xAA 0x56 + [state, kalanSaat, kalanDakika]
           state 0=idle 1=thinking 2=question ; kalanSaat 255 -> pencere yok

Kurulum:
  pip3 install pyserial

Calistirma:
  python3 claude_status.py                      # port otomatik bulunur
  python3 claude_status.py --port /dev/cu.usbserial-0001
"""

import argparse
import os
import sys
import time

import serial

HEADER = bytes([0xAA, 0x56])
STATES = {"idle": 0, "thinking": 1, "question": 2}
STATE_FILE  = os.path.expanduser("~/.claude/claude_oled_state")
WINDOW_FILE = os.path.expanduser("~/.claude/claude_5h_window")
WINDOW_SECONDS = 5 * 60 * 60          # 5 saat = 18000 sn


def find_serial_port():
    import serial.tools.list_ports
    ports = list(serial.tools.list_ports.comports())
    for p in ports:
        if "usbserial" in p.device or "SLAB" in (p.description or "") or "CP210" in (p.description or ""):
            return p.device
    return ports[0].device if ports else None


def read_state():
    try:
        with open(STATE_FILE) as f:
            return STATES.get(f.read().strip().lower(), 0)
    except OSError:
        return 0


def read_remaining():
    """5h penceresinde kalan (saat, dakika). Aktif pencere yoksa (255, 0)."""
    try:
        with open(WINDOW_FILE) as f:
            start = int(f.read().strip())
    except (OSError, ValueError):
        return 255, 0
    rem = WINDOW_SECONDS - (int(time.time()) - start)
    if rem <= 0:
        return 255, 0                 # pencere doldu/sifirlandi
    return rem // 3600, (rem % 3600) // 60


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default=None, help="seri port (orn: /dev/cu.usbserial-0001)")
    args = ap.parse_args()

    port = args.port or find_serial_port()
    if not port:
        print("HATA: Seri port bulunamadi. --port ile belirt.")
        sys.exit(1)
    print(f"Seri port:  {port} @ 115200")

    ser = serial.Serial(port, 115200, timeout=0.1)
    ser.setDTR(False); ser.setRTS(True); time.sleep(0.15)
    ser.setRTS(False); time.sleep(0.5)
    ser.reset_input_buffer()

    last_frame = None
    last_send = 0.0
    print("Yayinda. Cikis: Ctrl+C\n")
    try:
        while True:
            state = read_state()
            hours, mins = read_remaining()
            frame = (state, hours, mins)
            now = time.time()
            if frame != last_frame or now - last_send >= 1.0:
                try:
                    ser.write(HEADER + bytes([state, hours, mins]))
                    if frame != last_frame:
                        name = next(k for k, v in STATES.items() if v == state)
                        rem = "--" if hours == 255 else f"{hours}h {mins:02d}m"
                        print(f"-> {name:9s} 5h: {rem}")
                    last_frame = frame
                    last_send = now
                except (serial.SerialException, OSError):
                    # USB koptu -> cik; launchd (KeepAlive) portu yeniden acarak diriltir
                    print("Seri port koptu, cikiliyor (launchd yeniden baslatacak).")
                    sys.exit(1)
            time.sleep(0.15)
    except KeyboardInterrupt:
        print("\nDurduruldu.")
    finally:
        try:
            ser.write(HEADER + bytes([0, 255, 0]))   # idle, pencere yok
            ser.close()
        except Exception:
            pass


if __name__ == "__main__":
    main()
