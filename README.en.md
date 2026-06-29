# FFT + OLED Spectrum (Mac → Heltec ESP)

[🇹🇷 Türkçe](README.md) · 🇬🇧 English

Shows your Mac's **system audio** as a real-time spectrum (FFT) on the Heltec
ESP32's built-in OLED at **~60 fps**.

<!-- Demo: add your own recording as docs/demo.gif and uncomment the line below -->
<!-- ![Demo](docs/demo.gif) -->
*Demo video coming soon — the Reels clip will be added as `docs/demo.gif`.*

> **Two modes:** (1) music spectrum / VU meter, (2) **Claude status screen** —
> shows Claude Code's live state (thinking / needs-you / 5-hour limit timer) on the
> same OLED. See [Claude status mode](#claude-status-mode-bonus). Both share the same
> USB port, so only one runs at a time.

## Architecture

The Mac does the FFT; the ESP only draws (this board's WiFi is faulty, hence USB):

```
Mac system audio → BlackHole (virtual device) → Python (sounddevice + numpy FFT)
   → 16 bands, normalize + smooth → USB Serial 115200
   → ESP32 (U8g2) → 16 bars on the OLED @ ~57 fps
```

**Protocol:** each frame is `0xAA 0x55` + N bytes (each `0..63` = bar height in px).
Data is capped at 0–63 so it never collides with the sync bytes (0xAA/0x55).

## Hardware

- Heltec WiFi Kit 32 (V2 / classic ESP32), built-in SSD1306 128×64 OLED
- OLED: SDA=GPIO4, SCL=GPIO15, RST=GPIO16, I2C @ 800 kHz–1 MHz
- Serial: `/dev/cu.usbserial-0001` @ 115200

## 1) Flash the ESP firmware

```bash
arduino-cli lib install "U8g2"
cd "FFT + OLED spektrum"
arduino-cli compile --fqbn esp32:esp32:heltec_wifi_kit_32 esp_spectrum
arduino-cli upload  -p /dev/cu.usbserial-0001 --fqbn esp32:esp32:heltec_wifi_kit_32 esp_spectrum
```

> The FQBN **must** be `esp32:esp32:heltec_wifi_kit_32`; the wrong board shifts the
> baud rate due to 26 MHz/40 MHz crystal confusion. Building on macOS needs Rosetta.

## 2) Mac setup (BlackHole)

```bash
brew install blackhole-2ch          # or https://existential.audio/blackhole/
pip3 install sounddevice numpy pyserial
```

To both **hear** and **capture** the audio:
1. Open **Audio MIDI Setup**.
2. Bottom-left **+ → Create Multi-Output Device**.
3. Tick both your **speakers** (Built-in Output) and **BlackHole 2ch**.
4. Set the macOS **sound output** to this Multi-Output Device.

Audio still plays normally; a copy goes to BlackHole, which Python reads.

## 3) Run

```bash
cd "FFT + OLED spektrum/mac"
python3 spectrum_sender.py
```

It auto-detects the device/port. To pick manually:

```bash
python3 spectrum_sender.py --list                     # list devices
python3 spectrum_sender.py --device "BlackHole" --port /dev/cu.usbserial-0001
```

Play a song → the bars should move. `Ctrl+C` clears the screen.

## Tuning

| Want | File / variable |
|---|---|
| Bar count | `NUM_BARS` (must match in both files) |
| Frequency range | `spectrum_sender.py` → `F_MIN`, `F_MAX` |
| Response speed | `ATTACK`, `DECAY` |
| Auto gain | `AGC_DECAY` |
| Peak line fall speed | `esp_spectrum.ino` → `decayPeaks()` 30 ms |
| FPS | `BLOCK` (48000/BLOCK = fps); OLED ceiling ~57 |

## Claude status mode (bonus)

Turns the same OLED into a panel that shows **Claude Code's live state** instead of
music. The Mac only says "which state we're in"; animation/blink is generated on the ESP.

```
Claude Code hooks → ~/.claude/claude_oled_state + claude_5h_window
   → claude_status.py (watches the files) → USB Serial 115200
   → esp_status.ino → OLED
```

**States**

| State | Screen | Triggered by |
|---|---|---|
| `thinking` | spinning spinner | `UserPromptSubmit` |
| `question` / needs-you | screen inverts, "?" blinks | `Stop` (done — your turn) |
| `idle` | pause icon | startup / no session |

The bottom line shows **`5h: Xh YYm`** → time left in the rolling 5-hour limit. The
window starts with your first message (`claude_5h.sh`) and resets 5 hours later.
*The usage percentage (%) is not shown:* it's computed server-side and has no
documented local source.

**Protocol:** `0xAA 0x56 + [state, hoursLeft, minutesLeft]` (state 0=idle 1=thinking
2=question; hoursLeft 255 → no active window). Doesn't collide with the spectrum's `0xAA 0x55`.

### 1) Flash the firmware

```bash
arduino-cli compile --fqbn esp32:esp32:heltec_wifi_kit_32 esp_status
arduino-cli upload  -p /dev/cu.usbserial-0001 --fqbn esp32:esp32:heltec_wifi_kit_32 esp_status
```

### 2) Install the hooks

Copy `mac/claude_5h.sh` into `~/.claude/`, then add to `~/.claude/settings.json`:

```json
{
  "hooks": {
    "UserPromptSubmit": [
      { "hooks": [
        { "type": "command", "command": "echo thinking > ~/.claude/claude_oled_state" },
        { "type": "command", "command": "sh ~/.claude/claude_5h.sh" }
      ] }
    ],
    "Notification": [
      { "hooks": [ { "type": "command", "command": "echo question > ~/.claude/claude_oled_state" } ] }
    ],
    "Stop": [
      { "hooks": [ { "type": "command", "command": "echo question > ~/.claude/claude_oled_state" } ] }
    ]
  }
}
```

### 3) Run the daemon

```bash
pip3 install pyserial
python3 mac/claude_status.py --port /dev/cu.usbserial-0001
```

For **auto-start on boot**, edit the paths in the `mac/com.claude-oled.plist` template,
copy it into `~/Library/LaunchAgents/`, and load it:

```bash
launchctl load   ~/Library/LaunchAgents/com.claude-oled.plist   # start
launchctl unload ~/Library/LaunchAgents/com.claude-oled.plist   # stop (for spectrum mode)
tail -f ~/.claude/claude-oled.log                                # live log
```

> launchd `KeepAlive` recovers from crashes / USB unplug. Always `unload` the daemon
> before running spectrum mode (they share the same port).

## Troubleshooting

- **OLED blank / "USB bekleniyor":** Is Python running, is the port right? Check with `--list`.
- **Bars don't move but port is right:** No audio reaching BlackHole → is the Multi-Output Device selected as output?
- **Bars stuck at max / too weak:** Tweak `AGC_DECAY` and `F_MAX`; adjust the tilt.
- **Stutter / lag:** Increase `BLOCK` (e.g. 1024 → ~47 fps, more stable).
