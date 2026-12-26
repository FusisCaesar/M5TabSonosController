"""Exercise the actual FFmpeg conversion and pack layout with generated media."""

import subprocess
import sys
import tempfile
import unittest
import wave
from pathlib import Path


class PackTest(unittest.TestCase):
    def test_pack(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            music = root / "Music"
            music.mkdir()
            cli = [sys.executable, str(Path(__file__).resolve().parents[1] / "tools/groovebolt_pack.py"),
                   str(music), str(root), "--offset", "1"]
            pack = root / "groovebolt"
            (music / "broken.mp3").write_bytes(b"bad audio")
            self.assertNotEqual(subprocess.run(cli, capture_output=True).returncode, 0)
            self.assertFalse(pack.exists())

            for i, fmt in enumerate(("mp3", "flac", "m4a", "wav")):
                subprocess.run([
                    "ffmpeg", "-loglevel", "error", "-f", "lavfi", "-i", f"sine=d=2:f={220+i*55}",
                    "-metadata", "genre=Classic Rock", "-metadata", f"date={1970+i}",
                    "-metadata", "title=Test Song", "-metadata", f"artist=Tést {i}",
                    "-metadata", f"album=Album {i}", str(music / f"{i}.{fmt}"),
                ], check=True)
            for image in ("cover.jpg", "0-artist.jpg"):
                subprocess.run(["ffmpeg", "-loglevel", "error", "-f", "lavfi", "-i", "color=red:s=96x64",
                                "-frames:v", "1", str(music / image)], check=True)

            subprocess.run(cli, check=True)
            catalog = (pack / "songs.tsv").read_text(encoding="utf8").splitlines()
            self.assertEqual(len(catalog), 4)
            for i, row in enumerate(catalog):
                self.assertEqual(row.split("\t"), [str(i + 1), str(1970 + i), "Rock", "Test Song",
                                                   f"Tést {i}", f"Album {i}"])
                with wave.open(str(pack / f"{i + 1}.wav")) as clip:
                    self.assertEqual(clip.getparams()[:3], (1, 2, 22050))
                    self.assertAlmostEqual(clip.getnframes(), 22050, delta=600)
                self.assertTrue((pack / f"{i + 1}.jpg").read_bytes().startswith(b"\xff\xd8"))
            self.assertTrue((pack / "1-artist.jpg").is_file())
            self.assertFalse((pack / "2-artist.jpg").exists())
            self.assertNotEqual(subprocess.run(cli, capture_output=True).returncode, 0)


if __name__ == "__main__":
    unittest.main()
