"""A VPK version 2 writer and reader, single file (everything inside the _dir file).

Layout, little-endian:

  header (28 bytes)  signature 0x55AA1234, version 2, tree size, file data size,
                     archive MD5 size (0), other MD5 size (48), signature size (0)
  tree               extension\\0 { path\\0 { name\\0 entry }* \\0 }* \\0 ... \\0
                     entry (18 bytes): CRC32, preload bytes (0), archive index (0x7FFF: this file),
                     offset into the file data, length, terminator 0xFFFF
  file data
  other MD5 (48)     MD5 of the tree, MD5 of the archive MD5 section (empty), MD5 of everything before this field

CS2 crashes on a version 1 file or on the MD5 block anywhere but the end (cs2-demo-analyst, findings.md).
"""

import hashlib
import struct
import zlib

SIGNATURE = 0x55AA1234
VERSION = 2
HEADER = struct.Struct("<7I")
ENTRY = struct.Struct("<IHHIIH")
IN_DIR = 0x7FFF
TERMINATOR = 0xFFFF
OTHER_MD5_SIZE = 48


class VpkError(ValueError):
    pass


def split_path(path):
    """'panorama/layout/hud/x.xml' -> ('xml', 'panorama/layout/hud', 'x'). A blank part is a single space."""
    if "\\" in path or path.startswith("/") or path != path.lower():
        raise VpkError(f"path must be lower case with forward slashes: {path!r}")
    folder, _, file = path.rpartition("/")
    name, dot, extension = file.rpartition(".")
    if not dot:
        name, extension = file, ""
    if not name:
        raise VpkError(f"no file name: {path!r}")
    return extension or " ", folder or " ", name


def build(files):
    """files: {path: bytes}. Returns the bytes of a pak01_dir.vpk-style file."""
    tree_of = {}
    for path in sorted(files):
        extension, folder, name = split_path(path)
        names = tree_of.setdefault(extension, {}).setdefault(folder, {})
        if name in names:
            raise VpkError(f"twice: {path!r}")
        names[name] = files[path]

    tree = bytearray()
    data = bytearray()
    for extension, folders in tree_of.items():
        tree += extension.encode("utf-8") + b"\0"
        for folder, names in folders.items():
            tree += folder.encode("utf-8") + b"\0"
            for name, content in names.items():
                tree += name.encode("utf-8") + b"\0"
                tree += ENTRY.pack(zlib.crc32(content), 0, IN_DIR, len(data), len(content), TERMINATOR)
                data += content
            tree += b"\0"
        tree += b"\0"
    tree += b"\0"

    header = HEADER.pack(SIGNATURE, VERSION, len(tree), len(data), 0, OTHER_MD5_SIZE, 0)
    body = header + bytes(tree) + bytes(data)
    tree_md5 = hashlib.md5(bytes(tree)).digest()
    archive_md5 = hashlib.md5(b"").digest()
    whole_md5 = hashlib.md5(body + tree_md5 + archive_md5).digest()
    return body + tree_md5 + archive_md5 + whole_md5


def _text(blob, at):
    end = blob.index(b"\0", at)
    return blob[at:end].decode("utf-8"), end + 1


def read(blob):
    """Checks every size, CRC and MD5, and returns {path: bytes}."""
    if len(blob) < HEADER.size:
        raise VpkError("shorter than a header")
    signature, version, tree_size, data_size, archive_md5_size, other_md5_size, signature_size = HEADER.unpack_from(blob)
    if signature != SIGNATURE:
        raise VpkError("not a VPK")
    if version != VERSION:
        raise VpkError(f"version {version}: CS2 needs 2")
    if other_md5_size != OTHER_MD5_SIZE:
        raise VpkError(f"other MD5 section is {other_md5_size} bytes, not 48")
    tree_at = HEADER.size
    data_at = tree_at + tree_size
    md5_at = data_at + data_size + archive_md5_size
    if md5_at + other_md5_size + signature_size != len(blob):
        raise VpkError("section sizes don't add up to the file size")

    tree = blob[tree_at:data_at]
    tree_md5, archive_md5, whole_md5 = (blob[md5_at + 16 * i:md5_at + 16 * i + 16] for i in range(3))
    if hashlib.md5(tree).digest() != tree_md5:
        raise VpkError("tree MD5")
    if hashlib.md5(blob[data_at + data_size:md5_at]).digest() != archive_md5:
        raise VpkError("archive MD5 section's MD5")
    if hashlib.md5(blob[:md5_at + 32]).digest() != whole_md5:
        raise VpkError("whole-file MD5")

    files = {}
    at = 0
    while True:
        extension, at = _text(tree, at)
        if not extension:
            break
        while True:
            folder, at = _text(tree, at)
            if not folder:
                break
            while True:
                name, at = _text(tree, at)
                if not name:
                    break
                crc, preload, archive, offset, length, terminator = ENTRY.unpack_from(tree, at)
                at += ENTRY.size
                if terminator != TERMINATOR:
                    raise VpkError(f"{name}: terminator {terminator:#x}")
                if archive != IN_DIR or preload != 0:
                    raise VpkError(f"{name}: not stored in this file")
                if offset + length > data_size:
                    raise VpkError(f"{name}: data past the section")
                content = blob[data_at + offset:data_at + offset + length]
                if zlib.crc32(content) != crc:
                    raise VpkError(f"{name}: CRC")
                path = name if extension == " " else f"{name}.{extension}"
                files[path if folder == " " else f"{folder}/{path}"] = content
    if at != len(tree):
        raise VpkError("bytes after the tree's end")
    return files


def read_from_game(dir_path, inner):
    """One file out of a game's multi-part VPK (pak01_dir.vpk with pak01_000.vpk, ...), checked by CRC.
    dir_path: pathlib.Path of the _dir file. Used to take the game's own compiled script as the base."""
    blob = dir_path.read_bytes()
    signature, version, tree_size = struct.unpack_from("<3I", blob)
    if signature != SIGNATURE or version != VERSION:
        raise VpkError(f"{dir_path.name}: not a version 2 VPK")
    want = split_path(inner)
    tree = blob[HEADER.size:HEADER.size + tree_size]
    at = 0
    while True:
        extension, at = _text(tree, at)
        if not extension:
            break
        while True:
            folder, at = _text(tree, at)
            if not folder:
                break
            while True:
                name, at = _text(tree, at)
                if not name:
                    break
                crc, preload, archive, offset, length, _ = ENTRY.unpack_from(tree, at)
                at += ENTRY.size
                head = tree[at:at + preload]
                at += preload
                if (extension, folder, name) != want:
                    continue
                if archive == IN_DIR:
                    start = HEADER.size + tree_size + offset
                    body = blob[start:start + length]
                else:
                    part = dir_path.with_name(dir_path.name.replace("_dir.vpk", f"_{archive:03d}.vpk"))
                    with part.open("rb") as f:
                        f.seek(offset)
                        body = f.read(length)
                content = head + body
                if zlib.crc32(content) != crc:
                    raise VpkError(f"{inner}: CRC")
                return content
    raise VpkError(f"{inner}: not in {dir_path.name}")
