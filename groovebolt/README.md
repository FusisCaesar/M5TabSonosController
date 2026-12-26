# Groovebolt for Tab5

A four-round music game for one or two M5Stack Tab5s. **Try Solo without a card first.** It has 28 fictional tracks, locally synthesized loops and illustrated clues. Two tablets can play directly over Wi-Fi; the host plays the music for everyone. No router, account, phone or computer is needed during play.

This is experimental firmware, not an extra screen in the Sonos remote. Installing it replaces the application on that tablet. The controller's normal build, installer and release process are separate. Physical touch response, pairing, speaker output and microSD operation still need a check on real hardware.

## Install

Use a USB-C **data** cable and one tablet at a time. Identify the ESP32-P4 **chip** revision rather than the screen model. With Python and esptool 5 installed, `python -m esptool --port COM12 chip-id` reports the revision. Replace `COM12` with your port, e.g. `/dev/ttyACM0` on Linux. If needed, hold the boot button while resetting.

| Chip | PlatformIO environment | Factory image in the download |
|---|---|---|
| Below revision 3.0 (e.g. 1.3) | `groovebolt` | `groovebolt/firmware.factory.bin` |
| Revision 3.0 or higher (Tab5X) | `grooveboltx` | `grooveboltx/firmware.factory.bin` |

**Back up first.** The combined image starts at flash offset zero and can overwrite saved controller settings and sign-in data. Keep any backup private. To back up the full 16 MB, then install the original Tab5 version from the extracted download:

```sh
python -m pip install --upgrade esptool
python -m esptool --port COM12 read-flash 0 0x1000000 my-tab5-backup.bin
python -m esptool --port COM12 write-flash 0x0 groovebolt/firmware.factory.bin
```

For Tab5X replace `groovebolt/` with `grooveboltx/`. Give each tablet its own backup filename. To restore a backup, use `write-flash 0x0 my-tab5-backup.bin` **on the same device**. Do not use a standalone application `firmware.bin` at offset zero.

Alternatively, build from the repository root with PlatformIO. The second command flashes the original Tab5. Select `-e grooveboltx` instead on the newer chip:

```sh
python -m platformio run -c groovebolt.ini -e groovebolt -e grooveboltx
python -m platformio run -c groovebolt.ini -e groovebolt -t upload --upload-port COM12
```

## First match

1. Boot in landscape. **Solo → Start** runs all four modes using the local speaker. Try the sleeve-date hint, portrait initials, slowly sharpening album monogram and scrambled word. The demo uses original musical patterns, not recordings of the named songs.
2. For two teams, tap **Host** on Ember. On Tide tap **Join**, enter the eight digits shown on Ember, then **Join** again. The code is the temporary Wi-Fi password. Run one room at a time; nearby rooms share an SSID. Use the same build version on both tablets.
3. On Ember tap era and genre to cycle filters; tap each mode to enable or disable it. The selected modes run in order and repeat to fill four rounds. On Tide tap **Ready** after the settings are final. A settings change clears readiness. Ember taps **Start**.
4. After the countdown, tap one answer or type the missing word and tap **Submit**. Timeline and Artist allow 20 seconds, Cover 24, Keyboard 30. The cover gets sharper every four seconds, even after one team locks. Only the host plays audio. Place it where both teams can hear it.
5. Both correct teams earn 100 each. First correct gets 25 more; both get the bonus within 100 ms. Solo has no speed bonus. Wrong and timed-out answers earn zero. Results show answer times and totals. Ember advances to the next round, then **Final scores → Play again**. Equal scores share the win.

The guest receives the prompt and image before the countdown. Ten clock probes estimate the offset using the fastest round trip. The host schedules a common start, waits for confirmation and scores the first valid, locally timestamped answer per team. A 500 ms transport allowance does not extend the answer deadline. A bad connection stops the match rather than settling it by packet arrival. Return home on both devices and create a new room; this build has no saved-match recovery.

## Play your own music

Only the **host or solo** tablet needs a card. Prepare it once on a computer with Python 3.9+ and FFmpeg (`ffmpeg` and `ffprobe` on PATH). From the extracted download or repository root:

```sh
python tools/groovebolt_pack.py "/path/to/music" "/path/to/output" --offset 10
```

The converter creates a new `groovebolt` folder **inside the output directory**, which must not already contain that folder. Choose a fresh output directory, not the extracted firmware folder. It never edits originals. Copy the generated folder to the root of a FAT32 microSD, insert before power-on and check that setup says **SD card** rather than **Demo**.

- Use at least four tagged tracks. The converter takes up to 30 seconds beginning at `--offset` (default 0). It reads the file-level title, artist, album, date and optional genre tags. Missing required tags and unreadable files are skipped. Verify original release years in `songs.tsv`, especially for reissues. If a format stores tags only at stream level, retag or convert it first.
- For artwork use `<song filename without extension>.jpg`, album-folder `cover.jpg` or embedded art, in that order. For a portrait use `<song filename without extension>-artist.jpg` or `artist.jpg` beside the song. Missing images get a generated illustration with initials.
- The chosen filters must match four songs. Artist and Cover need four distinct artists/albums respectively across the library for distractors. Keyboard requires a last title word of 2–12 ASCII letters; turn it off if necessary. Title, artist and album each fit 28 UTF-8 bytes. Shorten long titles before conversion to avoid losing the ending.
- To prepare manually: `/groovebolt/songs.tsv` is UTF-8, no header, one row per track, six **tab-separated** fields: positive numeric ID, four-digit year, genre, title, artist, album. Supported filters: Rock, Pop, Soul, Electronic, Other. The host reads up to 256 valid rows. For ID 1, use `/groovebolt/1.wav` (22,050 Hz, mono, signed 16-bit PCM, ≤30 s), `1.jpg` and `1-artist.jpg` (baseline JPEG ≤512 KiB, ≤2048 px per side). Missing or invalid sound stops the game. Restart after replacing a card.

This build plays local audio only. It does not use Spotify or control Sonos.

## Development checks

```sh
g++ -std=c++17 -Wall -Wextra -Werror tests/groovebolt.cpp groovebolt/game.cpp groovebolt/session.cpp -o /tmp/groovebolt-test
/tmp/groovebolt-test
python tests/groovebolt_pack.py
```

For the hardware check, first try all four rounds in Solo and then on a pair with the same firmware version. Confirm only Ember plays, the reveal steps stay together, simultaneous correct taps share the bonus, and dropping a connection stops the match. Swap host roles and compare onset and touch timing. Repeat with a personal pack to check actual art, audio and years. The desktop tests simulate the referee and guest, not the display, radio or clock skew of real devices.
