# Groovebolt for Tab5

A four-round music game for one or two M5Stack Tab5s. With **Spotify + Sonos**, the host finds tracks and images online and controls a single shared speaker group. No music files or SD card needed. **Offline solo** and **Offline host** still work without a router or account: use the 28 fictional tracks with synthesized loops and illustrated clues, or your own microSD pack. For either source, the second tablet just taps **Join**.

This is experimental firmware, not an extra screen in the Sonos remote. Installing it replaces the application on that tablet. The controller's normal build, installer and release process are separate. The integration needs checks with a real account, Sonos system and two physical tablets.

**Spotify restrictions:** the [Developer Policy](https://developer.spotify.com/policy) prohibits games including trivia. The [Developer Terms](https://developer.spotify.com/terms) restrict changes to artwork beyond resizing; the pixel reveal alters it. Personal, noncommercial use does not establish an exemption. This is not an approved Spotify experience. Offline play does not access Spotify.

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

If the same tablet already runs this repo's controller with the matching `default_16MB.csv` layout and boots its first app slot, the download also includes an app-only update. After backing up, use `python -m esptool --port COM12 write-flash 0x10000 groovebolt/firmware.bin` (adjust the folder for Tab5X). This leaves the bootloader, partition table and saved Wi-Fi and Spotify credentials in place. If unsure, use the factory image and repeat setup.

Alternatively, build from the repository root with PlatformIO. The second command flashes the original Tab5. Select `-e grooveboltx` instead on the newer chip:

```sh
python -m platformio run -c groovebolt.ini -e groovebolt -e grooveboltx
python -m platformio run -c groovebolt.ini -e groovebolt -t upload --upload-port COM12
```

## Spotify + Sonos setup

1. On the **host only**, use the 2.4 GHz network on the same LAN as Sonos. Allow local discovery (SSDP multicast), Sonos control, internet and time sync. First verify Spotify playback in the Sonos app and set a comfortable volume. Leave the group intact throughout a match. The host will also create a temporary game access point on the same radio channel.
2. If the host already has the controller's Wi-Fi and Spotify sign-in, try **Spotify + Sonos** directly. Otherwise, create a [Spotify developer app](https://developer.spotify.com/dashboard) under the Premium account, enable Web API and add the exact redirect `http://127.0.0.1:8888/callback`. With the host on **Home** and other serial monitors closed, run these on a computer from the extracted folder or repository root:

   ```sh
   python -m pip install pyserial
   python tools/groovebolt_wifi.py --port COM12
   python tools/spotify_auth.py --client-id YOUR_CLIENT_ID --port COM12
   ```

   Wait for **Home Wi-Fi saved** before authorizing in the browser. The Wi-Fi helper prompts for the password; the Spotify helper uses PKCE. Check **Spotify sign-in saved** on the host. Credentials are stored in the controller's `net` and `svc` settings, not sent to Tide. Treat physical access, USB and backups as sensitive. To remove the Spotify login send `X` followed by a newline over USB at 115200 baud on Home.
3. Tap **Spotify + Sonos** and tap the room name to cycle through rooms or group coordinators (`+N` means additional rooms). **Rescan** repeats discovery. **Playback interrupts that room**, appends a song to its queue each round and seeks to it. It does not clear the queue, remove the added songs or restore earlier playback. Disable shuffle and avoid controlling the group elsewhere during play.
4. In **Search**, tap the decade and genre to cycle them. All eras searches 1960–2026. Choose All genres, Rock, Pop, Soul or Electronic; genre is a [Spotify search filter](https://developer.spotify.com/documentation/web-api/reference/search), not a verified tag on each song. Or tap **My playlists** repeatedly to cycle through pages of saved playlists. The decade still applies, not the genre. [Playlist items](https://developer.spotify.com/documentation/web-api/reference/get-playlists-items) may only be available for playlists you own or collaborate on. If denied, select another or tap **Search**. For rate limits, wait before retrying.
5. Tap **Solo** or **Host** to fetch songs, then choose modes. Two teams? Follow the Join steps below. To change source, room or filters, return Home. **Play again** reshuffles the loaded selection.

The host examines up to six pages of ten items and keeps up to 30 distinct track IDs. It skips local files, episodes, flagged restrictions, missing metadata and known durations below 40 seconds. It needs four eligible tracks, and four different artists/albums for those modes. Only the first credited artist is used. Labels fit 28 UTF-8 bytes. The year is the Spotify **album release year**: reissues, remasters and compilations may differ from the song's original release. Pick a curated playlist if this matters.

The host requests an album cover or the primary artist's [portrait](https://developer.spotify.com/documentation/web-api/reference/get-an-artist), choosing a size near 300 px. It decodes one 120×120 image and sends the same pixels to Tide. Missing, oversized or unsupported artwork uses the illustrated monogram instead (baseline JPEG or PNG, under 128 KiB, up to 2048 px per side). No Spotify audio or artwork is saved as a local pack.

**Timing:** Sonos streams the song from its start, not a Web API preview. The host transfers the clue and synchronizes clocks before requesting playback. It waits for Sonos to report `PLAYING` on the expected queue, position and Spotify ID, then schedules a common two-second countdown. Both teams can hear the lead-in; neither can lock early. A failed or unconfirmed start cancels the round without points. Speaker state is not a measurement of audible onset; seat both teams equally close. The host requests pause when both lock, time expires or a match disconnects. It checks the target again to avoid pausing unrelated playback. A power cut, network failure, regrouping or unrecognized URI can leave audio playing: check the Sonos app if interrupted.

## First match

1. Boot in landscape. For a quick demo without a card, **Offline solo → Start** runs all four modes using the local speaker. Try the sleeve-date hint, portrait initials, slowly sharpening album monogram and scrambled word. The demo uses original musical patterns, not recordings of the named songs.
2. For two teams, tap **Offline host** or use **Host** in the Spotify setup on Ember. On Tide tap **Join**, enter the eight digits shown on Ember, then **Join** again. The code is the temporary Wi-Fi password. Run one room at a time; nearby rooms share an SSID. **Update both tablets**: the online-capable build uses a new protocol, even offline.
3. On Ember tap era and genre to cycle offline filters; Spotify filters are locked after fetching. Tap each mode to enable or disable it. The selected modes run in order and repeat to fill four rounds. On Tide tap **Ready** after the settings are final. A settings change clears readiness. Ember taps **Start**.
4. After the countdown, tap one answer or type the missing word and tap **Submit**. Timeline and Artist allow 20 seconds, Cover 24, Keyboard 30. The cover gets sharper every four seconds, even after one team locks. Tide stays silent.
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

## Development checks

After the firmware build has installed ArduinoJson:

```sh
g++ -std=c++17 -Wall -Wextra -Werror tests/groovebolt.cpp groovebolt/game.cpp groovebolt/session.cpp -o /tmp/groovebolt-test
/tmp/groovebolt-test
g++ -std=c++17 -Wall -Wextra -Werror -I.pio/libdeps/groovebolt/ArduinoJson/src tests/spotify_catalog.cpp -o /tmp/catalog-test
/tmp/catalog-test
g++ -std=c++17 -Wall -Wextra -Werror tests/sonos_clip.cpp -o /tmp/clip-test
/tmp/clip-test
python tests/groovebolt_pack.py
```

For hardware checks, try all modes offline first, then a Spotify search and a playlist in Solo and on a pair. Confirm room, song, artist portrait and album art, simultaneous reveal steps, ties, and pause on both locks, timeout and disconnect. Check the pre-existing queue remains. Switch to a different song manually and confirm Groovebolt leaves it alone at timeout. Swap host roles and compare onset and touch timing. The desktop tests use fixtures and simulate the referee and guest, not the display, radio, account, speaker or clock skew of real devices.
