"""PlatformIO post script: writes the Mantis version into the app description of the firmware.

Every ESP-IDF app carries an esp_app_desc_t right after the first segment header: offset 0x20 of the .bin,
its `version` field (32 bytes) at offset 0x30. That field is what tools read as the app's version - the
SmartiLab console reads it from an uploaded firmware.bin and checks it against the version written on
upload. The Arduino core's precompiled libraries fill it with their own build's git hash, the same for
every Mantis version, so after the link this script writes the text of the VERSION file there ("0.1.1"),
in the ELF, before the .bin is made from it (the image's checksum and hash then cover it).

The build stops if the description is not found exactly once or the version does not fit (31 characters).
"""
import os

Import("env")  # noqa: F821  (provided by PlatformIO)

MAGIC = b"\x32\x54\xcd\xab"  # ESP_APP_DESC_MAGIC_WORD 0xABCD5432, little endian
VERSION_AT = 0x10            # within esp_app_desc_t: magic(4) secure_version(4) reserv1(8) version[32]
IDF_VER_AT = 0x70            # idf_ver[32], after project_name[32], time[16], date[16]


def _is_text(field):
    text = field.split(b"\0")[0]
    return len(text) > 0 and all(32 <= c < 127 for c in text)


def write_app_version(target, source, env):
    root = env.subst("$PROJECT_DIR")
    with open(os.path.join(root, "VERSION"), encoding="utf-8") as fp:
        version = fp.read().strip().encode("ascii")
    if not version or len(version) > 31:
        raise SystemExit("app_desc.py: the VERSION text must be 1-31 characters")

    elf = target[0].get_abspath()
    with open(elf, "rb") as fp:
        data = bytearray(fp.read())
    found = []
    i = data.find(MAGIC)
    while i != -1:
        # The real description: a text version field, and the IDF version ("v5.5...") where it belongs.
        if (i + 0x90 <= len(data) and _is_text(data[i + VERSION_AT:i + VERSION_AT + 32])
                and data[i + IDF_VER_AT:i + IDF_VER_AT + 1] == b"v"):
            found.append(i)
        i = data.find(MAGIC, i + 1)
    if len(found) != 1:
        raise SystemExit("app_desc.py: the app description was found %d times in %s" % (len(found), elf))

    at = found[0] + VERSION_AT
    data[at:at + 32] = version + b"\0" * (32 - len(version))
    with open(elf, "wb") as fp:
        fp.write(data)
    print("app_desc.py: app version %s written into %s" % (version.decode(), os.path.basename(elf)))


env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", write_app_version)  # noqa: F821
