import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import update_playlist as u


class PlaylistTests(unittest.TestCase):
    def setUp(self):
        # These fixtures prepare empty files. Exercise both branches without
        # depending on free space on the machine's temporary drive.
        disk = patch("shutil.disk_usage")
        self.addCleanup(disk.stop)
        self.space = disk.start()
        self.space.return_value.free = 20 * 1024**3

    def test_low_disk_preserves_playlist_and_defers_download(self):
        self.space.return_value.free = 2 * 1024**3
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            tool = root / "tool"
            tool.touch()
            listing = root / "list"
            listing.write_bytes(b"existing")
            with patch.multiple(
                u, ROOT=root, MEDIA=root / "media", LIST=listing, STATE=root / "state",
                SETTINGS=root / "settings", YTDLP=tool, FFMPEG=tool, FFPROBE=tool,
                remote_items=lambda: [("abcdefghijk", "First")]
            ), patch.object(u, "prepare") as prepare, patch.object(sys, "argv", ["updater"]):
                self.assertEqual(u.main(), 0)
                prepare.assert_not_called()
                self.assertEqual(listing.read_bytes(), b"existing")

    def test_newest_first_keeps_extra_clips(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            old, new, extra = [root / name for name in ("old.mp4", "new.mp4", "extra.mp4")]
            for path in (old, new, extra):
                path.touch()
            listing = root / "list"
            listing.write_text("\n".join(map(str, (old, extra, new))), encoding="utf-8")
            with patch.multiple(u, ROOT=root, LIST=listing):
                ordered = u.reorder_playlist(
                    [("new", "New"), ("old", "Old")],
                    {"new": {"file": str(new)}, "old": {"file": str(old)}},
                    [old, extra, new])
            self.assertEqual(ordered, [new, old, extra])
            self.assertEqual(listing.read_text(encoding="utf-8-sig").splitlines(), list(map(str, ordered)))

    def test_one_failed_episode_does_not_block_the_next(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            media = root / "media"
            media.mkdir()
            tool = root / "tool"
            tool.touch()

            def prepare(video_id, title):
                if video_id == "abcdefghijk":
                    raise ValueError("unavailable")
                path = media / (video_id + ".mp4")
                path.touch()
                return {"title": title, "file": str(path)}

            with patch.multiple(
                u, ROOT=root, MEDIA=media, LIST=root / "list", STATE=root / "state",
                SETTINGS=root / "settings", YTDLP=tool, FFMPEG=tool, FFPROBE=tool,
                remote_items=lambda: [("abcdefghijk", "First"), ("12345678901", "Second")],
                prepare=prepare
            ), patch.object(sys, "argv", ["updater"]):
                self.assertEqual(u.main(), 1)
                self.assertEqual(len((root / "list").read_text(encoding="utf-8-sig").splitlines()), 1)

    def test_video_id_survives_title_change(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "Old title (1080p_30fps_H264).mp4"
            path.touch()
            saved = {"abcdefghijk": {"title": "Old title", "file": str(path)}}
            found, missing = u.match_local([("abcdefghijk", "New title")], [path], saved)
            self.assertFalse(missing)
            self.assertEqual(found["abcdefghijk"]["title"], "New title")

    def test_empty_library_and_repeat(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            media = root / "media"
            media.mkdir()
            tools = [root / name for name in ("yt", "rad", "ff", "fp")]
            for tool in tools:
                tool.touch()

            def prepare(video_id, title):
                path = media / (video_id + ".mp4")
                path.touch()
                return {"title": title, "file": str(path)}

            with patch.multiple(
                u, ROOT=root, MEDIA=media, LIST=root / "list", STATE=root / "state",
                SETTINGS=root / "settings", YTDLP=tools[0],
                FFMPEG=tools[2], FFPROBE=tools[3], prepare=prepare,
                remote_items=lambda: [("abcdefghijk", "First"), ("12345678901", "Second")]
            ), patch.object(sys, "argv", ["updater"]):
                u.main()
                u.main()
                self.assertEqual(len((root / "list").read_text(encoding="utf-8-sig").splitlines()), 2)
                self.assertEqual(len(json.loads((root / "state").read_text(encoding="utf-8"))), 2)

    def test_failed_conversion_keeps_existing_list(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            playlist = root / "list"
            playlist.write_text("existing", encoding="utf-8")
            tools = [root / name for name in ("yt", "rad", "ff", "fp")]
            for tool in tools:
                tool.touch()
            with patch.multiple(
                u, ROOT=root, MEDIA=root / "media", LIST=playlist, STATE=root / "state",
                SETTINGS=root / "settings", YTDLP=tools[0],
                FFMPEG=tools[2], FFPROBE=tools[3],
                remote_items=lambda: [("abcdefghijk", "First")],
                prepare=lambda *_: (_ for _ in ()).throw(ValueError("conversion failed"))
            ), patch.object(sys, "argv", ["updater"]):
                # The existing list contains no valid files, as on a fresh machine.
                self.assertEqual(u.main(), 1)
                self.assertEqual(playlist.read_text(encoding="utf-8"), "existing")


if __name__ == "__main__":
    unittest.main()
