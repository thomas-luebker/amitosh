#!/usr/bin/env python3
"""The document icon is a valid classic DiskObject: header, project type, one image with the
right amount of plane data, a default tool after it, nothing left over."""
import os, struct, sys, unittest
sys.path.insert(0, os.path.dirname(__file__))
import docicon


class DocIcon(unittest.TestCase):
    def test_layout(self):
        d = docicon.icon_bytes("SYS:Utilities/MultiView")
        magic, ver = struct.unpack(">HH", d[:4])
        self.assertEqual((magic, ver), (0xE310, 1))
        w, h = struct.unpack(">hh", d[4 + 8:4 + 12])
        self.assertEqual((w, h), (docicon.W, docicon.H))          # gadget width and height
        do_type, _pad, deftool, tooltypes = struct.unpack(">BBII", d[48:58])
        self.assertEqual(do_type, 4)                  # WBPROJECT
        self.assertNotEqual(deftool, 0)
        self.assertEqual(tooltypes, 0)
        stack, = struct.unpack(">i", d[74:78])
        self.assertEqual(stack, 4096)
        # image header, then plane data, then the default tool
        iw, ih, depth = struct.unpack(">hhh", d[78 + 4:78 + 10])
        self.assertEqual((iw, ih, depth), (docicon.W, docicon.H, docicon.DEPTH))
        plane_bytes = ((iw + 15) // 16) * 2 * ih * depth
        rest = d[78 + 20 + plane_bytes:]
        n, = struct.unpack(">I", rest[:4])
        self.assertEqual(rest[4:], b"SYS:Utilities/MultiView\0")
        self.assertEqual(n, len(rest) - 4)

    def test_no_default_tool(self):
        d = docicon.icon_bytes("")
        self.assertEqual(struct.unpack(">I", d[50:54])[0], 0)
        self.assertEqual(len(d), 78 + 20 + ((docicon.W + 15) // 16) * 2 * docicon.H * docicon.DEPTH)


if __name__ == "__main__":
    unittest.main()
