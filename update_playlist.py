"""Update the fixed TV channel. Original clips and game files are never modified."""
import argparse
import contextlib
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import unicodedata
import urllib.request

ROOT = Path(os.environ.get("MEGAMUNDO_TV_HOME", str(
    Path(os.environ.get("LOCALAPPDATA", str(Path.home()))) / "MegamundoTV")))
PLAYLIST = "https://www.youtube.com/playlist?list=PLbS_hEVlntvw"
FFMPEG = Path(os.environ.get("MEGAMUNDO_FFMPEG") or __import__("shutil").which("ffmpeg") or "ffmpeg.exe")
FFPROBE = Path(os.environ.get("MEGAMUNDO_FFPROBE") or __import__("shutil").which("ffprobe") or "ffprobe.exe")
YTDLP = Path(os.environ.get("MEGAMUNDO_YTDLP") or __import__("shutil").which("yt-dlp") or str(ROOT / "updater-tools" / "yt-dlp.exe"))
LIST = ROOT / "fixed-channel.lst"
STATE = ROOT / "channel-update-state.json"
SETTINGS = ROOT / "channel-update-settings.json"
MEDIA = ROOT / "updated-channel"


def norm(title):
    return "".join(c for c in unicodedata.normalize("NFKD", title).casefold() if c.isalnum())


def local_title(path):
    return re.split(r" \(\d{3,4}p(?:_|\))", Path(path).stem, maxsplit=1, flags=re.I)[0]


def atomic_bytes(path, data):
    temp = path.with_name(path.name + ".new")
    temp.write_bytes(data)
    os.replace(temp, path)


def public_page():
    # Read public metadata only. Refuse an incomplete page and use the downloader
    # for pagination when the playlist grows beyond the first page.
    req = urllib.request.Request(PLAYLIST, headers={"User-Agent": "Mozilla/5.0"})
    with urllib.request.urlopen(req, timeout=30) as response:
        page = response.read().decode("utf-8")
    match = re.search(r"var ytInitialData = (\{.*?\});</script>", page)
    if not match:
        raise ValueError("Public playlist metadata was unavailable")
    data = json.loads(match.group(1))
    items = {}
    continuation = False

    def walk(node):
        nonlocal continuation
        if isinstance(node, dict):
            if "continuationItemRenderer" in node:
                continuation = True
            v = node.get("lockupViewModel")
            if v and v.get("contentType") == "LOCKUP_CONTENT_TYPE_VIDEO":
                title = v["metadata"]["lockupMetadataViewModel"]["title"]["content"]
                items[v["contentId"]] = title
            v = node.get("playlistVideoRenderer")
            if v:
                items[v["videoId"]] = "".join(r["text"] for r in v["title"]["runs"])
            for value in node.values():
                walk(value)
        elif isinstance(node, list):
            for value in node:
                walk(value)

    walk(data)
    if continuation or not items:
        raise ValueError("Playlist needs pagination. Configure yt-dlp to read the complete list")
    return list(items.items())


def remote_items():
    if not YTDLP.is_file():
        # This series' public playlist is normally ordered oldest first.
        return list(reversed(public_page()))
    result = subprocess.run(
        [str(YTDLP), "--ignore-config", "--js-runtimes", "node", "--flat-playlist", "--dump-single-json",
         "--no-warnings", "--socket-timeout", "20", "--retries", "2", PLAYLIST],
        capture_output=True, text=True, encoding="utf-8", check=True, timeout=180)
    data = json.loads(result.stdout)
    entries = [v for v in data["entries"] if v and v.get("id") and v.get("title")]
    def published(v):
        stamp = v.get("timestamp") or v.get("release_timestamp")
        if stamp:
            return float(stamp)
        date = v.get("upload_date")
        return datetime.strptime(date, "%Y%m%d").replace(tzinfo=timezone.utc).timestamp() if date else None
    if entries and all(published(v) for v in entries):
        entries.sort(key=published, reverse=True)
    else:
        entries.reverse()
    items = [(v["id"], v["title"]) for v in entries]
    if not items:
        raise ValueError("Empty playlist response")
    return items


def reorder_playlist(items, matched, paths):
    """Put the newest available episode first, retaining any extra local clips."""
    ordered = []
    for video_id, _ in items:
        if video_id in matched:
            path = Path(matched[video_id]["file"])
            if path in paths and path not in ordered:
                ordered.append(path)
    ordered.extend(path for path in paths if path not in ordered)
    if ordered and ordered != paths:
        if LIST.is_file():
            backup = ROOT / "fixed-channel.before-update.lst"
            if not backup.exists():
                backup.write_bytes(LIST.read_bytes())
        atomic_bytes(LIST, ("\ufeff" + "\r\n".join(map(str, ordered)) + "\r\n").encode("utf-8"))
    return ordered


def match_local(items, paths, saved):
    """Only exact normalized titles or previously recorded IDs count as matches."""
    titles = {}
    for path in paths:
        titles.setdefault(norm(local_title(path)), []).append(path)
    matched, missing = {}, []
    for video_id, title in items:
        if not re.fullmatch(r"[A-Za-z0-9_-]{11}", video_id):
            raise ValueError("Invalid video ID in playlist")
        previous = saved.get(video_id)
        if previous and Path(previous["file"]) in paths and Path(previous["file"]).is_file():
            matched[video_id] = {k: v for k, v in {**previous, "title": title}.items() if k != "bink"}
            continue
        candidates = titles.get(norm(title), [])
        if len(candidates) == 1:
            matched[video_id] = {"title": title, "file": str(candidates[0])}
        else:
            missing.append((video_id, title))
    return matched, missing


def probe(path):
    raw = subprocess.check_output(
        [str(FFPROBE), "-v", "error", "-show_streams", "-of", "json", str(path)],
        text=True, encoding="utf-8", timeout=60)
    streams = json.loads(raw)["streams"]
    video = next(s for s in streams if s["codec_type"] == "video")
    audio = next(s for s in streams if s["codec_type"] == "audio")
    if (video["width"], video["height"], video["r_frame_rate"]) != (1920, 1080, "30/1"):
        raise ValueError("Video does not match the fixed channel format")
    if int(video.get("nb_frames", 0)) <= 0 or int(audio.get("channels", 0)) < 1:
        raise ValueError("Missing video frames or audio")


def prepare(video_id, title):
    folder = MEDIA / video_id
    folder.mkdir(parents=True, exist_ok=True)
    mp4 = folder / "playback.mp4"
    if mp4.is_file():
        probe(mp4)
        return {"title": title, "file": str(mp4)}
    print(f"Downloading {title}...", flush=True)
    work = folder / "work"
    work.mkdir(exist_ok=True)
    source = work / "source.mp4"
    subprocess.run(
        [str(YTDLP), "--ignore-config", "--js-runtimes", "node", "--no-playlist", "--no-overwrites", "--no-progress",
         "--max-filesize", "750M", "--socket-timeout", "20", "--retries", "2",
         "--ffmpeg-location", str(FFMPEG.parent), "-f",
         "bv*[vcodec^=avc1][height<=1080]+ba[acodec^=mp4a]/b[ext=mp4][height<=1080]/bv*[height<=1080]+ba/b[height<=1080]", "--merge-output-format", "mp4",
         "-o", str(source), "https://www.youtube.com/watch?v=" + video_id],
        check=True, timeout=1800)
    if not source.is_file():
        raise ValueError("Download was skipped or did not finish")
    normalized = work / "normalized.mp4"
    source_info = json.loads(subprocess.check_output(
        [str(FFPROBE), "-v", "error", "-show_streams", "-of", "json", str(source)],
        text=True, encoding="utf-8", timeout=60))["streams"]
    video = next(s for s in source_info if s["codec_type"] == "video")
    audio = next(s for s in source_info if s["codec_type"] == "audio")
    copy_video = (video.get("codec_name"), video.get("pix_fmt"), video.get("width"),
                  video.get("height"), video.get("r_frame_rate")) == ("h264", "yuv420p", 1920, 1080, "30/1")
    video_args = (["-c:v", "copy"] if copy_video else
                  ["-vf", "scale=1920:1080:force_original_aspect_ratio=decrease,pad=1920:1080:(ow-iw)/2:(oh-ih)/2,setsar=1,fps=30",
                   "-c:v", "libx264", "-preset", "medium", "-crf", "16", "-pix_fmt", "yuv420p"])
    copy_audio = (audio.get("codec_name"), audio.get("sample_rate"), audio.get("channels")) == ("aac", "48000", 2)
    audio_args = ["-c:a", "copy"] if copy_audio else ["-c:a", "aac", "-b:a", "192k", "-ar", "48000", "-ac", "2"]
    print("Preparing MP4 playback...", flush=True)
    subprocess.run(
        [str(FFMPEG), "-nostdin", "-v", "error", "-y", "-i", str(source),
         "-map", "0:v:0", "-map", "0:a:0", *video_args,
         *audio_args,
         "-fs", "1500000000", str(normalized)],
        check=True, timeout=7200)
    probe(normalized)
    def duration(path):
        return float(subprocess.check_output(
            [str(FFPROBE), "-v", "error", "-show_entries", "format=duration",
             "-of", "default=nw=1:nk=1", str(path)], text=True, timeout=60).strip())
    if abs(duration(source) - duration(normalized)) > 1:
        raise ValueError("Normalized video is incomplete")
    os.replace(normalized, mp4)
    source.unlink(missing_ok=True)
    try:
        work.rmdir()
    except OSError:
        pass
    return {"title": title, "file": str(mp4)}


@contextlib.contextmanager
def update_lock():
    lock = ROOT / "channel-update.lock"
    fd = os.open(lock, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
    try:
        os.close(fd)
        yield
    finally:
        lock.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true", help="Inspect only, without modifying files")
    parser.add_argument("--storage-budget-gib", type=float,
                        help="Maximum managed storage in GiB. Obtain approval before exceeding 10 GiB.")
    args = parser.parse_args()
    settings = json.loads(SETTINGS.read_text(encoding="utf-8")) if SETTINGS.is_file() else {}
    budget = args.storage_budget_gib or settings.get("approved_storage_budget_gib", 8)
    if not 3 < budget <= 512:
        parser.error("Storage budget must be greater than 3 and at most 512 GiB")
    paths = ([Path(p) for p in LIST.read_text(encoding="utf-8-sig").splitlines()
              if p and Path(p).is_file()] if LIST.is_file() else [])
    saved = json.loads(STATE.read_text(encoding="utf-8")) if STATE.is_file() else {}
    if not saved and paths:
        # Playlist-page titles match the original downloaded filenames. The
        # downloader may return a newer title for the same video.
        saved, _ = match_local(public_page(), paths, {})
    items = remote_items()
    matched, missing = match_local(items, paths, saved)
    print(f"TV playlist: {len(items)} published, {len(matched)} matched, {len(missing)} missing", flush=True)
    for video_id, title in missing:
        print(f"  Missing {video_id}: {title}", flush=True)
    if args.check:
        return
    ROOT.mkdir(parents=True, exist_ok=True)
    if not STATE.is_file() or matched != saved:
        with update_lock():
            atomic_bytes(STATE, json.dumps(matched, ensure_ascii=False, indent=2).encode("utf-8"))
    if not missing:
        with update_lock():
            reorder_playlist(items, matched, paths)
        return
    for tool in (YTDLP, FFMPEG, FFPROBE):
        if not tool.is_file():
            raise FileNotFoundError(f"Required tool missing: {tool}")
    failures = 0
    with update_lock():
        # Bound the managed library even across repeated launches. A fresh
        # library may need substantially more space than the existing clips.
        disk_usage = __import__("shutil").disk_usage
        for video_id, title in missing:
            free = disk_usage(ROOT).free
            used = sum(p.stat().st_size for p in MEDIA.rglob("*") if p.is_file()) if MEDIA.exists() else 0
            if free < 5 * 1024**3:
                print("Less than 5 GiB free. Remaining episodes wait for space.", flush=True)
                break
            if used + 3 * 1024**3 > budget * 1024**3:
                if budget <= 10 and sys.stdin.isatty():
                    print(f"TV library uses {used / 1024**3:.1f} GiB. A fresh library can exceed 10 GiB.")
                    try:
                        consent = input("Allow up to 64 GiB for this TV library? Type APPROVE 64 to continue: ")
                    except EOFError:
                        consent = ""
                    if consent.strip() == "APPROVE 64":
                        budget = 64
                        atomic_bytes(SETTINGS, json.dumps({"approved_storage_budget_gib": budget}).encode("utf-8"))
                if used + 3 * 1024**3 > budget * 1024**3:
                    print("TV storage budget reached. Remaining episodes wait for approval of a larger budget.", flush=True)
                    break
            try:
                entry = prepare(video_id, title)
            except Exception as exc:
                failures += 1
                print(f"Could not prepare {video_id}: {exc}", file=sys.stderr, flush=True)
                continue
            new_paths = paths + [Path(entry["file"])]
            if len(set(map(str, new_paths))) != len(new_paths):
                raise ValueError("Duplicate playback path")
            backup = ROOT / "fixed-channel.before-update.lst"
            if LIST.is_file() and not backup.exists():
                backup.write_bytes(LIST.read_bytes())
            matched[video_id] = entry
            # State first makes an interrupted list update safe to retry.
            atomic_bytes(STATE, json.dumps(matched, ensure_ascii=False, indent=2).encode("utf-8"))
            atomic_bytes(LIST, ("\ufeff" + "\r\n".join(map(str, new_paths)) + "\r\n").encode("utf-8"))
            paths = new_paths
            print(f"Added {title}.", flush=True)
        reorder_playlist(items, matched, paths)
    return 1 if failures else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as exc:
        print(f"TV update skipped: {exc}", file=sys.stderr, flush=True)
        sys.exit(1)
