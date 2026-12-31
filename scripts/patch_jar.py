#!/usr/bin/env python3
"""Patch the extracted Auvalys app + JNA jars so they run on Linux."""
import glob
import os
import sys
import zipfile


def fail(msg):
    raise SystemExit("patch_jar: " + msg)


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
                zout.writestr(name, additions[name])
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
