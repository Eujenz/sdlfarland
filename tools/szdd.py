"""Decompress Microsoft COMPRESS.EXE (SZDD) files, as used by Farland Saga (LZ32.DLL).

Usage:
    python szdd.py <src_dir> <dst_dir>   # mirrors tree, decompresses SZDD files, copies others
"""
import os
import shutil
import struct
import sys

MAGIC = b"SZDD\x88\xf0\x27\x33"


def decompress(data: bytes) -> bytes:
    if data[:8] != MAGIC:
        raise ValueError("not SZDD")
    out_len = struct.unpack_from("<I", data, 10)[0]
    window = bytearray(b" " * 4096)
    wpos = 4096 - 16
    out = bytearray()
    i = 14
    n = len(data)
    while i < n and len(out) < out_len:
        flags = data[i]
        i += 1
        for bit in range(8):
            if i >= n or len(out) >= out_len:
                break
            if flags & (1 << bit):
                c = data[i]
                i += 1
                out.append(c)
                window[wpos] = c
                wpos = (wpos + 1) & 0xFFF
            else:
                if i + 1 >= n:
                    i = n
                    break
                b0, b1 = data[i], data[i + 1]
                i += 2
                pos = b0 | ((b1 & 0xF0) << 4)
                length = (b1 & 0x0F) + 3
                for k in range(length):
                    c = window[(pos + k) & 0xFFF]
                    out.append(c)
                    window[wpos] = c
                    wpos = (wpos + 1) & 0xFFF
    return bytes(out[:out_len])


def main(src: str, dst: str) -> None:
    n_dec = n_copy = 0
    for root, _dirs, files in os.walk(src):
        rel = os.path.relpath(root, src)
        os.makedirs(os.path.join(dst, rel), exist_ok=True)
        for f in files:
            s = os.path.join(root, f)
            d = os.path.join(dst, rel, f)
            with open(s, "rb") as fh:
                head = fh.read(8)
            if head == MAGIC:
                with open(s, "rb") as fh:
                    data = fh.read()
                with open(d, "wb") as fh:
                    fh.write(decompress(data))
                n_dec += 1
            else:
                shutil.copyfile(s, d)
                n_copy += 1
    print(f"decompressed {n_dec}, copied {n_copy}")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
