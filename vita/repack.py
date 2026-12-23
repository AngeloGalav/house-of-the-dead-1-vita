#!/usr/bin/env python3
"""The PS Vita's data folder from the player's own game files (docs/vita.md). Run through vita/repack.sh (Docker).

    repack.py --arcade hotd.zip --pc <the PC game: .cue / .bin / an installed folder> --out <folder>

Writes <out>/hotd-rewrithe/ (copy it to ux0:data/ on the console):
    hotd.zip            the arcade ROM set (MAME hotd, Revision A), copied as it is
    pc/                 only the files the game reads (src/game/pc_manifest.inc), each checked by size + SHA-1
    pc/Music/TrackNN.ogg  the CD's audio tracks (a CD image), cut and numbered as the game's own setup does
                          (util/disc_image.cpp ripAudio): from INDEX 01, the silence at the end cut to 1.9 s after
                          the last sound, the US disc's tracks 2 and 6 swapped back
Read only on the sources. No game data is in this repository; this only lays out the player's own copy.
"""
import argparse, hashlib, math, os, re, shutil, struct, subprocess, sys, tempfile, zipfile, array

HERE = os.path.dirname(os.path.abspath(__file__))
MANIFEST = os.path.join(HERE, "..", "src", "game", "pc_manifest.inc")


def manifest():
    out = []
    for m in re.finditer(r'\{"([^"]+)",\s*(\d+),\s*"([0-9a-f]{40})"\}', open(MANIFEST, encoding="utf-8-sig").read()):
        out.append((m.group(1), int(m.group(2)), m.group(3)))
    return out


# ---- the CD image: a .cue and its .bin files ------------------------------------------------------------------------

def skip(rel):
    """the PC game's files the game never reads: the installer, DirectX, the Windows programs' DLLs"""
    r = rel.upper()
    name = r.rsplit("/", 1)[-1]
    return (r.startswith(("REDIST/", "INSTALL/")) or name.endswith((".DLL", ".EX_", ".INF")) or
            name in ("SETUP.EXE", "SETUP.INI", "_ISDEL.EXE", "WGAMECFG.EXE", "THOTDREG.EXE", "THOTDRUN.EXE"))


def parse_cue(cue):
    tracks, cur_file = [], None
    base = os.path.dirname(cue)
    for line in open(cue, encoding="latin-1"):
        t = line.strip()
        if t.upper().startswith("FILE"):
            m = re.match(r'FILE\s+"(.*)"', t, re.I) or re.match(r"FILE\s+(\S+)", t, re.I)
            cur_file = os.path.join(base, m.group(1))
        elif t.upper().startswith("TRACK"):
            p = t.split()
            tracks.append({"file": cur_file, "number": int(p[1]), "mode": p[2].upper(), "i0": -1, "i1": -1})
        elif t.upper().startswith("INDEX") and tracks:
            p = t.split()
            mm, ss, ff = (int(x) for x in p[2].split(":"))
            tracks[-1]["i0" if p[1] == "00" else "i1"] = (mm * 60 + ss) * 75 + ff
    return tracks


class Iso:
    """ISO 9660 in a raw 2352-byte (Mode 1) or 2048-byte image."""
    def __init__(self, path):
        self.f = open(path, "rb")
        self.raw = os.path.getsize(path) % 2352 == 0 and self._probe(2352, 16)
        if not self.raw and not self._probe(2048, 0):
            sys.exit(f"{path}: not an ISO 9660 data track")

    def _probe(self, size, off):
        self.f.seek(16 * size + off)
        return self.f.read(6)[1:6] == b"CD001"

    def sector(self, n):
        self.f.seek(n * 2352 + 16 if self.raw else n * 2048)
        return self.f.read(2048)

    def read(self, lba, size):
        data = bytearray()
        for i in range((size + 2047) // 2048):
            data += self.sector(lba + i)
        return bytes(data[:size])

    def files(self):
        pvd = self.sector(16)
        root = pvd[156:190]
        out = {}
        def walk(lba, size, path):
            d = self.read(lba, size)
            i = 0
            while i < len(d):
                ln = d[i]
                if ln == 0:
                    i = (i // 2048 + 1) * 2048
                    continue
                r = d[i:i + ln]
                i += ln
                el, sz, fl, nl = struct.unpack("<I", r[2:6])[0], struct.unpack("<I", r[10:14])[0], r[25], r[32]
                name = r[33:33 + nl]
                if name in (b"\0", b"\1"):
                    continue
                n = name.decode("latin-1").split(";")[0].rstrip(".")
                if fl & 2:
                    walk(el, sz, path + n + "/")
                else:
                    out[(path + n).upper()] = (el, sz)
        walk(struct.unpack("<I", root[2:6])[0], struct.unpack("<I", root[10:14])[0], "")
        return out


def rip_track(t, nxt, tmpdir):
    """One audio track as 16-bit stereo 44.1 kHz PCM, trimmed as disc_image.cpp ripAudio does; None when empty."""
    size = os.path.getsize(t["file"])
    end = size
    if nxt and nxt["file"] == t["file"]:
        end = min(size, (nxt["i0"] if nxt["i0"] >= 0 else nxt["i1"]) * 2352)
    start = t["i1"] * 2352
    if end <= start:
        return None
    with open(t["file"], "rb") as f:
        f.seek(start)
        raw = f.read(end - start)
    pcm = array.array("h")
    pcm.frombytes(raw[: len(raw) // 4 * 4])
    if sys.byteorder != "little":
        pcm.byteswap()
    block = 22050
    frames_total = len(pcm) // 2
    # RMS of each 0.5 s block (the block ending at frame k * block)
    rms = [0.0]
    for b in range(frames_total // block):
        seg = pcm[b * block * 2:(b + 1) * block * 2]
        rms.append(math.sqrt(sum(float(v) * v for v in seg) / (block * 2)))
    loud = lambda end_frame: rms[end_frame // block] >= 104.0
    last = frames_total // block * block
    while last >= block:
        if not loud(last):
            last -= block
            continue
        a = last
        while a >= block and loud(a):
            a -= block
        q = a
        while q >= block and not loud(q) and a - q < 4 * block:
            q -= block
        if last - a < 2 * block and a - q >= 4 * block:
            last = a
            continue
        break
    frames = min(frames_total, last + int(1.9 * 44100))
    if frames == 0:
        return None
    wav = os.path.join(tmpdir, "Track%02d.wav" % t["number"])
    data = pcm[: frames * 2].tobytes()
    with open(wav, "wb") as o:
        o.write(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " +
                struct.pack("<IHHIIHH", 16, 1, 2, 44100, 44100 * 4, 4, 16) + b"data" + struct.pack("<I", len(data)) + data)
    return wav


def arcade_sound(arcade, dest, quality):
    """The arcade board's sounds as recordings (vita/bake_arcade.cpp: made once here, the console only plays them)."""
    repo = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    deps = os.environ.get("HOTD_DEPS", "")
    if not (shutil.which("g++") and shutil.which("oggenc") and os.path.isdir(os.path.join(deps, "musashi"))):
        print("arcade sound: skipped (run this through vita/repack.sh: the build container has what it needs)")
        return
    out = os.path.join(dest, "arcade_snd")
    os.makedirs(out, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(arcade) as z:
        by = {os.path.basename(n).lower(): n for n in z.namelist()}
        with open(os.path.join(tmp, "prog.bin"), "wb") as o:
            o.write(z.read(by["epr-19720.31"]))
        with open(os.path.join(tmp, "samples.bin"), "wb") as o:
            o.write(z.read(by["mpr-19721.32"]) + z.read(by["mpr-19722.34"]))
        inc = [f"-I{d}" for d in (deps + "/musashi", deps + "/m68kgen", repo + "/src/third_party/musashi_shims",
                                  deps + "/mame_scsp", repo + "/src/audio/mame_shim", repo + "/src")]
        flags = ["-O2", "-w", "-DHOTD_HAVE_ARCADE_SOUND", "-DM68K_EMULATE_INT_ACK=M68K_OPT_ON"] + inc
        objs, jobs = [], []
        for src in (deps + "/musashi/m68kcpu.c", deps + "/m68kgen/m68kops.c", deps + "/mame_scsp/scsp.cpp",
                    deps + "/mame_scsp/scspdsp.cpp", repo + "/src/audio/sound_board.cpp", repo + "/src/audio/baked_board.cpp",
                    repo + "/src/game/jukebox_measure.cpp", repo + "/vita/bake_arcade.cpp"):
            o = os.path.join(tmp, os.path.basename(src) + ".o")
            objs.append(o)
            cc = ["gcc"] if src.endswith(".c") else ["g++", "-std=c++20"]
            jobs.append(subprocess.Popen(cc + flags + ["-c", src, "-o", o]))
        if any([j.wait() for j in jobs]):
            sys.exit("arcade sound: the recorder did not compile")
        tool = os.path.join(tmp, "bake")
        subprocess.run(["g++", "-o", tool] + objs, check=True)
        raw = os.path.join(tmp, "out")
        os.makedirs(raw)
        print("arcade sound: recording the sound board (some minutes) ...", flush=True)
        subprocess.run([tool, os.path.join(tmp, "prog.bin"), os.path.join(tmp, "samples.bin"), raw,
                        str(max(1, (os.cpu_count() or 4) // 2))], check=True)
        jobs = [subprocess.Popen(["oggenc", "-Q", "-q", quality, "-o", os.path.join(out, f[:-4] + ".ogg"), os.path.join(raw, f)])
                for f in sorted(os.listdir(raw)) if f.endswith(".wav")]
        if any([j.wait() for j in jobs]):
            sys.exit("arcade sound: oggenc failed")
        for f in ("fx.bin", "songs.txt"):
            shutil.copyfile(os.path.join(raw, f), os.path.join(out, f))
    print(f"arcade sound: {out} ({sum(os.path.getsize(os.path.join(out, f)) for f in os.listdir(out)) // (1024 * 1024)} MB)")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--arcade", required=True, help="the arcade ROM zip (MAME hotd, Revision A)")
    ap.add_argument("--pc", help="the 1998 PC game: a .cue (or one of its .bin), or an installed folder")
    ap.add_argument("--out", required=True, help="where hotd-rewrithe/ is written")
    ap.add_argument("--no-music", action="store_true", help="leave the CD audio out")
    ap.add_argument("--quality", default="4", help="oggenc quality (default 4, about 128 kbit/s)")
    ap.add_argument("--no-arcade-sound", action="store_true", help="leave the arcade board's sound out")
    ap.add_argument("--only-arcade-sound", action="store_true", help="make only arcade_snd (for a console that has the rest)")
    a = ap.parse_args()

    dest = os.path.join(a.out, "hotd-rewrithe")
    if a.only_arcade_sound:
        arcade_sound(a.arcade, dest, a.quality)
        return 0
    if not a.pc:
        ap.error("--pc is needed")
    pc_out = os.path.join(dest, "pc")
    os.makedirs(pc_out, exist_ok=True)

    # the arcade ROMs: the zip as it is (the game checks every ROM's CRC-32 / SHA-1 and builds its regions on the
    # console, once); the 29 files must be there
    with zipfile.ZipFile(a.arcade) as z:
        names = [n for n in z.namelist() if not n.endswith("/")]
    print(f"arcade: {a.arcade}: {len(names)} files")
    shutil.copyfile(a.arcade, os.path.join(dest, "hotd.zip"))

    # the PC files
    want = manifest()
    pc = a.pc
    cue = None
    if pc.lower().endswith(".bin"):
        c = [os.path.join(os.path.dirname(pc), f) for f in os.listdir(os.path.dirname(pc) or ".") if f.lower().endswith(".cue")]
        cue = c[0] if c else None
    elif pc.lower().endswith(".cue"):
        cue = pc
    bad = 0
    if cue or pc.lower().endswith((".bin", ".iso", ".img")):
        tracks = parse_cue(cue) if cue else []
        data_file = next((t["file"] for t in tracks if t["mode"] != "AUDIO"), None) or pc
        iso = Iso(data_file)
        files = iso.files()
        for rel, size, sha in want:
            hit = files.get(rel.upper())
            if not hit:
                print(f"  MISSING on the CD: {rel}")
                bad += 1
                continue
            d = iso.read(*hit)
            ok = len(d) == size and hashlib.sha1(d).hexdigest() == sha
            if not ok:
                print(f"  another version: {rel} ({len(d)} bytes, sha1 {hashlib.sha1(d).hexdigest()})")
            p = os.path.join(pc_out, *rel.split("/"))
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, "wb") as o:
                o.write(d)
        # the rest of the game's files: the game reads more than the checked ones (the other stages' worlds, the menu's
        # pictures SPRITE/SPR.RBH, the cameras, the events, the palettes, the blood colours' VMC files): everything but
        # the installer and DirectX
        known = {rel.upper() for rel, _, _ in want}
        extra = 0
        for rel, (lba, size) in sorted(files.items()):
            if rel in known or skip(rel):
                continue
            p = os.path.join(pc_out, *rel.split("/"))
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, "wb") as o:
                o.write(iso.read(lba, size))
            extra += 1
        print(f"PC: {len(want) - bad} of {len(want)} checked files, {extra} more, from {data_file}")
        # the CD music
        audio = [t for t in tracks if t["mode"] == "AUDIO" and t["i1"] >= 0]
        if audio and not a.no_music:
            if not shutil.which("oggenc"):
                sys.exit("oggenc (vorbis-tools) is needed for the music, or --no-music")
            music = os.path.join(pc_out, "Music")
            os.makedirs(music, exist_ok=True)
            with tempfile.TemporaryDirectory() as tmp:
                wavs = {}
                for i, t in enumerate(tracks):
                    if t["mode"] != "AUDIO" or t["i1"] < 0:
                        continue
                    w = rip_track(t, tracks[i + 1] if i + 1 < len(tracks) else None, tmp)
                    if w:
                        wavs[t["number"]] = w
                # the US disc has tracks 2 and 6 the other way round (the setup's rule: a 02 longer than twice 06)
                if 2 in wavs and 6 in wavs and os.path.getsize(wavs[2]) > 2 * os.path.getsize(wavs[6]):
                    wavs[2], wavs[6] = wavs[6], wavs[2]
                    print("music: tracks 2 and 6 swapped (this disc has them the other way round)")
                for n, w in sorted(wavs.items()):
                    o = os.path.join(music, "Track%02d.ogg" % n)
                    subprocess.run(["oggenc", "-Q", "-q", a.quality, "-o", o, w], check=True)
                    print(f"music: Track{n:02d}.ogg ({os.path.getsize(o) // 1024} KB)")
    else:   # an installed folder (any case)
        idx = {}
        for root, _, fs_ in os.walk(pc):
            for f in fs_:
                full = os.path.join(root, f)
                idx[os.path.relpath(full, pc).replace(os.sep, "/").upper()] = full
        for rel, size, sha in want:
            src = idx.get(rel.upper())
            if not src:
                print(f"  MISSING: {rel}")
                bad += 1
                continue
            p = os.path.join(pc_out, *rel.split("/"))
            os.makedirs(os.path.dirname(p), exist_ok=True)
            shutil.copyfile(src, p)
        known = {rel.upper() for rel, _, _ in want}
        for k, v in idx.items():   # the rest (as from a CD above)
            if k in known or skip(k) or k.startswith("MUSIC/"):
                continue
            p = os.path.join(pc_out, *k.split("/"))
            os.makedirs(os.path.dirname(p), exist_ok=True)
            shutil.copyfile(v, p)
        for k, v in idx.items():   # the music, if the folder has it
            if k.startswith("MUSIC/") and k.endswith((".OGG", ".MP3")):
                os.makedirs(os.path.join(pc_out, "Music"), exist_ok=True)
                shutil.copyfile(v, os.path.join(pc_out, "Music", os.path.basename(v)))
        print(f"PC: {len(want) - bad} of {len(want)} files from {pc}")
    if not a.no_arcade_sound:
        arcade_sound(a.arcade, dest, a.quality)
    total = sum(os.path.getsize(os.path.join(r, f)) for r, _, fs_ in os.walk(dest) for f in fs_)
    print(f"done: {dest} ({total // (1024 * 1024)} MB). Copy the hotd-rewrithe folder to ux0:data/ on the Vita.")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
