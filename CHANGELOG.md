# Changelog

Bu projedeki dikkate değer değişiklikler burada tutulur.
Biçim [Keep a Changelog](https://keepachangelog.com/tr/1.0.0/) temellidir.

## [1.1.0] - 2026-06-29

### Eklendi
- **Claude durum modu** (`esp_status/esp_status.ino` + `mac/claude_status.py`):
  Heltec OLED, Claude Code'un anlık durumunu gösterir.
  - `thinking` — dönen spinner (Claude çalışıyor)
  - `question` / needs-you — ekran ters döner, "?" yanıp söner (senin sıran)
  - `idle` — duraklatma ikonu (açılış / oturum yok)
- **5 saatlik limit sayacı**: OLED altında `5h: Xh YYm` kalan süre. Pencere
  `mac/claude_5h.sh` ile `UserPromptSubmit`'te yerel olarak takip edilir
  (ilk mesaj + 5 saat). Scraping yok.
- **Durum protokolü**: `0xAA 0x56 + [state, kalanSaat, kalanDakika]`. Spektrumun
  `0xAA 0x55`'i ile çakışmaz; aynı kartta iki firmware'den biri seçilebilir.
- **launchd otomatik başlatma** (`mac/com.claude-oled.plist` şablonu):
  Mac açılışında başlar, çökme/USB kopmasında kendini toparlar.
- Claude Code hook entegrasyonu (`UserPromptSubmit`/`Notification`/`Stop`).

### Değişti
- Durum daemon'ı seri port koptuğunda sessizce takılmak yerine çıkar; launchd
  `KeepAlive` portu yeniden açarak diriltir (USB çek-tak dayanıklılığı).

## [1.0.0] - 2026-06-13

### Eklendi
- **FFT spektrum modu** (`esp_spectrum/esp_spectrum.ino` + `mac/spectrum_sender.py`):
  Mac sistem sesi → BlackHole → FFT → 16 bant → USB Serial → OLED barları.
- **VU metre modu** (`esp_vu/esp_vu.ino`): 20–80 Hz yatay RMS bar.
- Protokol `0xAA 0x55 + N byte`, tepe tutma çizgileri, AGC, smooth.
- README: donanım, BlackHole kurulumu, ayar ve sorun giderme.
