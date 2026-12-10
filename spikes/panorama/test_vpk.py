import hashlib
import struct
import unittest
import zlib

import vpk

FILES = {
    "panorama/layout/hud/huddemocontroller.xml": b"<root/>",
    "panorama/scripts/cs_demo_ui/panel.js": b"var a = 1;",
    "panorama/scripts/cs_demo_ui/data.js": bytes(range(256)) * 5,
    "panorama/styles/cs_demo_ui.css": b"",
    "readme": b"no extension, no folder",
}


class Writer(unittest.TestCase):
    def setUp(self):
        self.blob = vpk.build(FILES)
        self.header = struct.unpack_from("<7I", self.blob)

    def test_header_is_version_2_with_a_48_byte_md5_section(self):
        signature, version, tree, data, archive_md5, other_md5, signature_size = self.header
        self.assertEqual(self.blob[:4], bytes([0x34, 0x12, 0xAA, 0x55]))
        self.assertEqual((signature, version), (0x55AA1234, 2))
        self.assertEqual((archive_md5, other_md5, signature_size), (0, 48, 0))
        self.assertEqual(data, sum(len(v) for v in FILES.values()))
        self.assertEqual(28 + tree + data + 48, len(self.blob))

    def test_md5_block_is_the_last_48_bytes(self):
        tree_size, data_size = self.header[2], self.header[3]
        tree = self.blob[28:28 + tree_size]
        end = 28 + tree_size + data_size
        self.assertEqual(self.blob[end:end + 16], hashlib.md5(tree).digest())
        self.assertEqual(self.blob[end + 16:end + 32], hashlib.md5(b"").digest())
        self.assertEqual(self.blob[end + 32:], hashlib.md5(self.blob[:end + 32]).digest())

    def test_tree_bytes(self):
        blob = vpk.build({"a/b.txt": b"hello"})
        tree = blob[28:28 + struct.unpack_from("<I", blob, 8)[0]]
        entry = struct.pack("<IHHIIH", zlib.crc32(b"hello"), 0, 0x7FFF, 0, 5, 0xFFFF)
        self.assertEqual(tree, b"txt\0a\0b\0" + entry + b"\0\0\0")
        self.assertEqual(blob[28 + len(tree):28 + len(tree) + 5], b"hello")

    def test_blank_folder_and_extension_are_a_space(self):
        tree = vpk.build({"readme": b"x"})[28:]
        self.assertTrue(tree.startswith(b" \0 \0readme\0"))

    def test_offsets_count_from_the_data_section(self):
        files = vpk.read(self.blob)
        self.assertEqual(files, FILES)
        tree_size = self.header[2]
        at = self.blob.index(b"data\0", 28) + 5
        _, _, archive, offset, length, _ = struct.unpack_from("<IHHIIH", self.blob, at)
        self.assertEqual(archive, 0x7FFF)
        start = 28 + tree_size + offset
        self.assertEqual(self.blob[start:start + length], FILES["panorama/scripts/cs_demo_ui/data.js"])

    def test_same_files_same_bytes(self):
        self.assertEqual(self.blob, vpk.build(dict(reversed(FILES.items()))))

    def test_refuses_bad_paths(self):
        for path in ("Panorama/x.js", "panorama\\x.js", "/x.js", "panorama/.js"):
            with self.assertRaises(vpk.VpkError, msg=path):
                vpk.build({path: b""})


class Reader(unittest.TestCase):
    def test_refuses_version_1(self):
        blob = bytearray(vpk.build(FILES))
        struct.pack_into("<I", blob, 4, 1)
        with self.assertRaisesRegex(vpk.VpkError, "version 1"):
            vpk.read(bytes(blob))

    def test_refuses_a_changed_byte(self):
        blob = vpk.build(FILES)
        for at in (30, len(blob) - 60, len(blob) - 1):
            broken = bytearray(blob)
            broken[at] ^= 1
            with self.assertRaises((vpk.VpkError, ValueError), msg=at):
                vpk.read(bytes(broken))

    def test_refuses_a_cut_file(self):
        with self.assertRaises(vpk.VpkError):
            vpk.read(vpk.build(FILES)[:-1])


if __name__ == "__main__":
    unittest.main()
