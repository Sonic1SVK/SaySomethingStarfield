"""
tools/extract_wem_by_id.py

Helper script demonstrating the WwiseSounds BA2 mounting approach used by
SaySomethingStarfield's plugin (LoadWemBytes in plugin/src/main.cpp).

StarfieldWwizard (yak3d/starfield-wwizard) resolves .wem files by numeric Id
({soundId}.wem) from soundbanksinfo.json inside WwiseSounds*.ba2 archives.
This script replicates that approach: it scans WwiseSounds BA2 archives for
a given {soundId}.wem and extracts it.

Usage:
    python tools/extract_wem_by_id.py <soundId> [output.wav]

Example:
    python tools/extract_wem_by_id.py 77660774 VOC_Player_F_LowOxygen_05.wav
"""

import os
import struct
import zlib
import sys


def normalize(s):
    return s.replace("\\", "/").lower()


def read_ba2_entries(ba2_path):
    """Read a BTDX v2 GNRL BA2 archive and return {name: (offset, packed, unpacked)}."""
    with open(ba2_path, "rb") as fh:
        header = fh.read(32)
        if header[:4] != b"BTDX" or header[8:12] != b"GNRL":
            return {}
        version = struct.unpack("<I", header[4:8])[0]
        if version != 2:
            return {}
        count = struct.unpack("<I", header[12:16])[0]
        name_table = struct.unpack("<Q", header[16:24])[0]
        records = fh.read(count * 36)
        fh.seek(name_table)
        entries = {}
        for i in range(count):
            rec = records[i * 36:(i + 1) * 36]
            ln = struct.unpack("<H", fh.read(2))[0]
            name = fh.read(ln).decode("utf-8", errors="replace")
            offset = struct.unpack("<Q", rec[16:24])[0]
            packed = struct.unpack("<I", rec[24:28])[0]
            unpacked = struct.unpack("<I", rec[28:32])[0]
            entries[normalize(name)] = (offset, packed, unpacked)
        return entries


def read_ba2_file(ba2_path, offset, packed, unpacked):
    """Read and decompress a file entry from a BA2 archive."""
    with open(ba2_path, "rb") as fh:
        fh.seek(offset)
        raw = fh.read(packed if packed else unpacked)
    if packed == 0:
        return raw
    return zlib.decompress(raw)


def find_wem_in_archives(data_dir, sound_id):
    """Search WwiseSounds BA2 archives for {soundId}.wem and return its bytes."""
    wem_name = f"{sound_id}.wem"
    wem_name_norm = normalize(wem_name)

    archives = []
    for f in os.listdir(data_dir):
        if not f.endswith(".ba2"):
            continue
        lower = f.lower()
        if ("wwisesound" in lower) and (
            lower.startswith("starfield - ") or lower.startswith("shatteredspace - ")
        ):
            archives.append(f)

    # Patch archives override others
    archives.sort(key=lambda a: ("patch" in a.lower(), a))

    for archive_name in archives:
        archive_path = os.path.join(data_dir, archive_name)
        entries = read_ba2_entries(archive_path)
        if wem_name_norm in entries:
            offset, packed, unpacked = entries[wem_name_norm]
            return read_ba2_file(archive_path, offset, packed, unpacked)
    return None


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(1)

    sound_id = int(sys.argv[1])
    data_dir = sys.argv[2] if len(sys.argv) > 2 else r"C:\Program Files (x86)\Steam\steamapps\common\Starfield\Data"
    output = sys.argv[3] if len(sys.argv) > 3 else f"{sound_id}.wem"

    wem_bytes = find_wem_in_archives(data_dir, sound_id)
    if wem_bytes is None:
        print(f"Sound ID {sound_id} not found in WwiseSounds archives.")
        sys.exit(1)

    with open(output, "wb") as fh:
        fh.write(wem_bytes)
    print(f"Extracted sound ID {sound_id} -> {output} ({len(wem_bytes)} bytes)")


if __name__ == "__main__":
    main()
