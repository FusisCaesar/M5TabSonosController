"""Convert tagged local music and pictures to a Groovebolt microSD pack."""

import argparse
import json
import re
import shutil
import subprocess
import tempfile
import wave
from pathlib import Path


def metadata(path):
    result = subprocess.run(
        ["ffprobe", "-v", "error", "-show_entries", "format_tags:stream_disposition=attached_pic",
         "-of", "json", str(path)], check=True, capture_output=True, text=True, encoding="utf8"
    )
    info = json.loads(result.stdout)
    tags = {k.lower(): v for k, v in info.get("format", {}).get("tags", {}).items()}
    date = tags.get("originaldate") or tags.get("originalyear") or tags.get("date", "")
    year = re.match(r"[1-9][0-9]{3}", date)
    if not year:
        raise ValueError("missing date/originalyear")
    fields = []
    for key in ("title", "artist", "album"):
        value = " ".join(tags.get(key, "").split())
        if not value:
            raise ValueError(f"missing {key}")
        if len(value.encode()) > 28:
            value = value.encode()[:28].decode(errors="ignore").rstrip()
            print(f"{path.name}: shortening {key} to {value!r}")
        fields.append(value)
    genre = next((g for g in ("Rock", "Pop", "Soul", "Electronic")
                  if g.lower() in tags.get("genre", "").lower()), "Other")
    picture = any(s.get("disposition", {}).get("attached_pic") for s in info.get("streams", []))
    return [year.group(), genre, *fields], picture


def convert(source, dest, *options):
    subprocess.run(["ffmpeg", "-nostdin", "-loglevel", "error", "-i", str(source),
                    *options, str(dest)], check=True)


def image(source, dest):
    try:
        convert(source, dest, "-map", "0:v:0", "-frames:v", "1", "-vf",
                "scale=480:480:force_original_aspect_ratio=decrease,pad=480:480:(ow-iw)/2:(oh-ih)/2",
                "-q:v", "3")
    except subprocess.CalledProcessError:
        dest.unlink(missing_ok=True)
        print(f"{source.name}: cannot read picture; using built-in drawing")


def pack(source, directory, offset):
    if not source.is_dir():
        raise ValueError("choose a folder containing tagged music")
    if directory.exists():
        raise ValueError(f"{directory} already exists; choose a new output directory")
    files = sorted(p for p in source.rglob("*") if p.is_file() and
                   p.suffix.lower() in {".mp3", ".flac", ".m4a", ".wav", ".ogg", ".opus"})
    directory.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=directory.parent) as temp:
        out = Path(temp) / "groovebolt"
        out.mkdir()
        lines = []
        for path in files:
            if len(lines) == 256:
                print("Reached the 256-track card limit.")
                break
            number = len(lines) + 1
            clip = out / f"{number}.wav"
            try:
                fields, embedded = metadata(path)
                convert(path, clip, "-ss", str(offset), "-t", "30", "-map", "0:a:0",
                        "-map_metadata", "-1", "-ac", "1", "-ar", "22050", "-c:a", "pcm_s16le")
                with wave.open(str(clip), "rb") as audio:
                    if not 0 < audio.getnframes() <= 30 * 22050:
                        raise ValueError("empty clip or bad duration; check --offset")
            except (ValueError, subprocess.CalledProcessError, wave.Error, EOFError) as exc:
                clip.unlink(missing_ok=True)
                print(f"Skipping {path.name}: {exc}")
                continue
            lines.append("\t".join([str(number), *fields]))
            cover = path.with_suffix(".jpg")
            if not cover.is_file():
                cover = path.parent / "cover.jpg"
            if cover.is_file() or embedded:
                image(cover if cover.is_file() else path, out / f"{number}.jpg")
            artist = path.with_name(f"{path.stem}-artist.jpg")
            if not artist.is_file():
                artist = path.parent / "artist.jpg"
            if artist.is_file():
                image(artist, out / f"{number}-artist.jpg")
        if len(lines) < 4:
            raise ValueError("need at least four valid tracks; no pack written")
        (out / "songs.tsv").write_text("\n".join(lines) + "\n", encoding="utf8")
        out.rename(directory)
        print(f"Prepared {len(lines)} tracks in {directory}. Check release years in songs.tsv.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("music", type=Path)
    parser.add_argument("output", type=Path, help="parent for a new groovebolt directory")
    parser.add_argument("--offset", type=int, default=0, help="start each excerpt this many seconds in")
    args = parser.parse_args()
    if not all(shutil.which(tool) for tool in ("ffmpeg", "ffprobe")):
        parser.error("install FFmpeg including ffprobe first")
    if args.offset < 0:
        parser.error("--offset must be nonnegative")
    try:
        pack(args.music.resolve(), args.output.resolve() / "groovebolt", args.offset)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
