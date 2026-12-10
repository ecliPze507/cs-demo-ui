"""Compiled Panorama scripts (.vjs_c, .vts_c): a Source 2 resource whose DATA block is the script's text.

  0   u32 file size
  4   u16 header version (12), u16 type version
  8   u32 offset of the block table, from this field (8)
  12  u32 block count
  16  per block: char[4] name, u32 offset from this field, u32 size

CS2 loads Panorama files only in this compiled form. Scripts are the one kind with plain content: a layout
(.vxml_c) keeps its tree in a binary block nobody has written an encoder for. So the spike ships no layout: it
takes the game's own huddemocontroller.vts_c, appends its script to the text and fixes the sizes, as
CS2-insight-agent does (backend/app/panorama_resource.py).
"""

import struct

HEAD = struct.Struct("<IHHII")
BLOCK = struct.Struct("<4sII")


class ResourceError(ValueError):
    pass


def blocks_of(resource):
    """-> [(descriptor offset, name, start, size)]"""
    if len(resource) < HEAD.size:
        raise ResourceError("shorter than a resource header")
    size, header_version, _, table, count = HEAD.unpack_from(resource)
    if size != len(resource) or header_version != 12 or table != 8 or not 0 < count <= 64:
        raise ResourceError("not a compiled resource this reads")
    table_end = HEAD.size + count * BLOCK.size
    out = []
    for i in range(count):
        at = HEAD.size + i * BLOCK.size
        name, offset, length = BLOCK.unpack_from(resource, at)
        start = at + 4 + offset
        if start < table_end or start + length > len(resource):
            raise ResourceError(f"block {name!r} lies outside the file")
        out.append((at, name, start, length))
    return out


def _data(resource):
    found = [b for b in blocks_of(resource) if b[1] == b"DATA"]
    if len(found) != 1:
        raise ResourceError("need exactly one DATA block")
    return found[0]


def script_of(resource):
    _, _, start, size = _data(resource)
    return resource[start:start + size]


def with_script(resource, script):
    """The same resource with another script: later blocks move, their offsets and the file size follow."""
    blocks = blocks_of(resource)
    at, _, start, size = _data(resource)
    end = start + size
    for other, name, position, length in blocks:
        if other != at and length and position < end and position + length > start:
            raise ResourceError(f"DATA overlaps {name!r}")
    out = bytearray(resource[:start] + script + resource[end:])
    struct.pack_into("<I", out, 0, len(out))
    struct.pack_into("<I", out, at + 8, len(script))
    for other, _, position, _ in blocks:
        if other != at and position >= end:
            offset = struct.unpack_from("<I", resource, other + 4)[0]
            struct.pack_into("<I", out, other + 4, offset + len(script) - size)
    return bytes(out)


def new_script(script, type_version=4):
    """A resource from nothing: an empty RED2 block and the script, the 48-byte form SwiftDemoUIPro and
    cs2-demo-analyst write for their .vjs_c files. For tests and for scripts a layout includes."""
    out = bytearray(48) + script
    HEAD.pack_into(out, 0, len(out), 12, type_version, 8, 2)
    BLOCK.pack_into(out, 16, b"RED2", 28, 0)
    BLOCK.pack_into(out, 28, b"DATA", 16, len(script))
    return bytes(out)
