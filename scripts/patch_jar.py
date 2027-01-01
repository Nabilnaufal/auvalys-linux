#!/usr/bin/env python3
"""Patch the extracted Auvalys app + JNA jars so they run on Linux."""
import glob
import os
import struct
import sys
import zipfile


def fail(msg):
    raise SystemExit("patch_jar: " + msg)


def parse_cp(data):
    count = struct.unpack_from(">H", data, 8)[0]
    cp = [None] * count
    i = 10
    idx = 1
    while idx < count:
        tag = data[i]
        i += 1
        if tag == 1:
            length = struct.unpack_from(">H", data, i)[0]
            i += 2
            cp[idx] = data[i:i + length]
            i += length
        elif tag in (3, 4):
            i += 4
        elif tag in (5, 6):
            i += 8
            idx += 1
        elif tag in (7, 8, 16, 19, 20):
            i += 2
        elif tag in (9, 10, 11, 12, 17, 18):
            i += 4
        elif tag == 15:
            i += 3
        else:
            fail("unexpected constant pool tag %d" % tag)
        idx += 1
    return cp, i


def set_method_code(data, method, desc, code, max_stack, max_locals):
    """Replace one method's Code attribute (single straight-line return)."""
    cp, i = parse_cp(data)
    i += 6
    nif = struct.unpack_from(">H", data, i)[0]
    i += 2 + 2 * nif
    nf = struct.unpack_from(">H", data, i)[0]
    i += 2
    for _ in range(nf):
        i += 6
        na = struct.unpack_from(">H", data, i)[0]
        i += 2
        for _ in range(na):
            al = struct.unpack_from(">I", data, i + 2)[0]
            i += 6 + al
    nm = struct.unpack_from(">H", data, i)[0]
    i += 2
    for _ in range(nm):
        _, name, mdesc, na = struct.unpack_from(">HHHH", data, i)
        i += 8
        if cp[name] == method.encode() and cp[mdesc] == desc.encode():
            for _ in range(na):
                attr_start = i
                an, al = struct.unpack_from(">HI", data, i)
                i += 6
                if cp[an] == b"Code":
                    new_content = (
                        struct.pack(">HHI", max_stack, max_locals, len(code))
                        + code
                        + struct.pack(">HH", 0, 0)
                    )
                    attr = struct.pack(">HI", an, len(new_content)) + new_content
                    return data[:attr_start] + attr + data[attr_start + 6 + al:]
                i += al
            fail("no Code attribute for %s%s" % (method, desc))
        for _ in range(na):
            al = struct.unpack_from(">I", data, i + 2)[0]
            i += 6 + al
    fail("method not found: %s%s" % (method, desc))


def rewrite_zip(path, replacements, additions):
    tmp = path + ".new"
    seen = set()
    with zipfile.ZipFile(path) as zin, zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as zout:
        for item in zin.infolist():
            data = zin.read(item.filename)
            if item.filename in replacements:
                data = replacements[item.filename](data)
                seen.add(item.filename)
            elif item.filename in additions:
                data = additions[item.filename]
                seen.add(item.filename)
            zout.writestr(item, data)
    missing = set(additions) - seen
    if missing:
        with zipfile.ZipFile(tmp, "a", zipfile.ZIP_DEFLATED) as zout:
            for name in sorted(missing):
                info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
                info.compress_type = zipfile.ZIP_DEFLATED
                info.external_attr = 0o644 << 16
                zout.writestr(info, additions[name])
    os.replace(tmp, path)


def replace_once(data, old, new, label):
    count = data.count(old)
    if count != 1:
        fail("%s: expected 1 occurrence, found %d" % (label, count))
    return data.replace(old, new)


def replace_exact(data, old, new, count, label):
    found = data.count(old)
    if found != count:
        fail("%s: expected %d occurrences, found %d" % (label, count, found))
    return data.replace(old, new)


def main():
    if len(sys.argv) != 3:
        fail("usage: patch_jar.py APP_DIR CLASSES_DIR")
    app_dir, classes_dir = sys.argv[1], sys.argv[2]

    app_jar = os.path.join(app_dir, "auvalys.jar")
    if not os.path.isfile(app_jar):
        fail("missing " + app_jar)

    replacements = {}
    for name in ("a/g10.class", "a/b.class", "a/e7.class", "a/j10.class", "a/q9.class"):
        replacements[name] = lambda d, n=name: replace_once(
            d, b"\x10\x3f", b"\x10\x00", n + " ALT_CONVENTION"
        )
    replacements["a/h10.class"] = lambda d: replace_once(
        d,
        bytes([0x04, 0x60, 0x85, 0x04, 0x79]),
        bytes([0x04, 0x60, 0x85, 0x05, 0x79]),
        "a/h10.class wchar size",
    )
    # Let the window manager own the frame: start windowed/resizable, use
    # native decorations, and drop the app's custom titlebar controls/drag.
    replacements["com/auvalys/win/MainKt.class"] = lambda d: replace_once(
        d,
        bytes([0x04, 0x36, 0x11, 0x03, 0x36, 0x12]),
        bytes([0x03, 0x36, 0x11, 0x03, 0x36, 0x12]),
        "MainKt undecorated",
    )
    replacements["a/as.class"] = lambda d: set_method_code(
        d, "R", "()Z", bytes([0x03, 0xac]), 1, 1
    )
    replacements["a/l4.class"] = lambda d: set_method_code(
        d,
        "a",
        "(La/s9;Landroidx/compose/runtime/Composer;I)V",
        bytes([0xb1]),
        0,
        3,
    )
    replacements["a/fb.class"] = lambda d: replace_once(
        d,
        bytes([0xb8, 0x00, 0x5a]),
        bytes([0x57, 0x57, 0x00]),
        "fb pointerInput",
    )

    additions = {}
    for rel in ("a/a.class", "a/dec.class", "a/rt.class", "a/fz.class"):
        with open(os.path.join(classes_dir, rel), "rb") as f:
            additions[rel] = f.read()
    rewrite_zip(app_jar, replacements, additions)

    jna_jars = glob.glob(os.path.join(app_dir, "jna-*.jar"))
    if len(jna_jars) != 1:
        fail("expected one JNA jar, found %d" % len(jna_jars))
    jna_jar = jna_jars[0]
    jna_replacements = {
        "com/sun/jna/CallbackReference.class": lambda d: replace_exact(
            d, b"\x10\x3f", b"\x03\x00", 2, "CallbackReference ALT_CONVENTION"
        )
    }
    rewrite_zip(jna_jar, jna_replacements, {})
    print("Patched", os.path.basename(app_jar), "and", os.path.basename(jna_jar))


if __name__ == "__main__":
    main()
