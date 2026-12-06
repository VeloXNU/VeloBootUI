#!/usr/bin/env python3
import argparse
import ctypes
from pathlib import Path
import struct
import zlib

class Framebuffer(ctypes.Structure):
    _fields_ = [
        ("pixels", ctypes.POINTER(ctypes.c_uint8)),
        ("size", ctypes.c_size_t),
        ("width", ctypes.c_uint32),
        ("height", ctypes.c_uint32),
        ("stride", ctypes.c_uint32),
        ("format", ctypes.c_int),
    ]

class Stage(ctypes.Structure):
    _fields_ = [(name, ctypes.c_char_p) for name in ("name", "title", "detail", "status")]

class Plan(ctypes.Structure):
    _fields_ = [
        ("stages", ctypes.POINTER(Stage)),
        ("stage_count", ctypes.c_size_t),
        ("product_name", ctypes.c_char_p),
        ("environment", ctypes.c_char_p),
        ("device_name", ctypes.c_char_p),
    ]

class State(ctypes.Structure):
    _fields_ = [
        ("current_stage", ctypes.c_size_t),
        ("status", ctypes.c_int),
        ("progress_permille", ctypes.c_uint32),
        ("firmware_version", ctypes.c_char_p),
        ("darwinboot_version", ctypes.c_char_p),
        ("xnu_version", ctypes.c_char_p),
        ("payload_version", ctypes.c_char_p),
        ("error_title", ctypes.c_char_p),
        ("error_detail", ctypes.c_char_p),
        ("error_code", ctypes.c_char_p),
    ]

class Context(ctypes.Structure):
    _fields_ = [
        ("log_storage", (ctypes.c_char * 192) * 8),
        ("log_order", ctypes.c_char_p * 8),
        ("log_head", ctypes.c_size_t),
        ("log_count", ctypes.c_size_t),
    ]

STAGES = [
    ("Firmware", "Firmware initialization", "Display and boot services are available.", "BDS entry"),
    ("Payload", "Payload ready", "RAM FAT, boot arguments and initrd have been validated.", "RAM FAT ready"),
    ("Loader", "Loading kernel", "DarwinBoot is validating and placing the kernel collection.", "DarwinBoot active"),
    ("XNU", "Starting XNU", "Boot services exited. XNU now owns the framebuffer.", "Handoff complete"),
]

SIX_STAGES = [
    ("Probe", "Hardware probe", "External stage one of six.", "Probe complete"),
    ("Memory", "Memory map", "External stage two of six.", "Memory map ready"),
    ("Payload", "Payload validation", "External stage three of six.", "Payload verified"),
    ("Loader", "Loader execution", "External stage four of six.", "Loader active"),
    ("Services", "Exit boot services", "External stage five of six.", "Services exited"),
    ("Kernel", "Kernel entry", "External stage six of six.", "Kernel entered"),
]

def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff)

def write_png(path, width, height, stride, raw):
    rows = []
    for y in range(height):
        source = bytes(raw[y * stride:y * stride + width * 4])
        row = bytearray(width * 4 + 1)
        for x in range(width):
            b, g, r, _ = source[x * 4:x * 4 + 4]
            at = 1 + x * 4
            row[at:at + 4] = bytes((r, g, b, 255))
        rows.append(bytes(row))
    data = b"\x89PNG\r\n\x1a\n"
    data += chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
    data += chunk(b"IDAT", zlib.compress(b"".join(rows), 9))
    data += chunk(b"IEND", b"")
    path.write_bytes(data)

def render(library, output, name, width, height, stages, current, status=0):
    encoded = [tuple(value.encode() for value in stage) for stage in stages]
    array = (Stage * len(encoded))(*[Stage(*stage) for stage in encoded])
    plan = Plan(array, len(encoded), b"NT01 / UniXNU", b"UEFI / Project Mu", b"QVANISE")
    messages = [b"[0.000] fastboot boot received"]
    messages.extend(stage[3] for stage in encoded[:current + 1])
    if status == 2:
        messages.append(b"Boot refused: input validation failed")
    state = State(
        current_stage=current,
        status=status,
        progress_permille=0xffffffff,
        firmware_version=b"0.1.0+gallery",
        darwinboot_version=b"2",
        xnu_version=b"12377.121.6",
        payload_version=b"24A446",
        error_title=b"Kernel loader returned" if status == 2 else None,
        error_detail=b"The external boot chain supplied this error state." if status == 2 else None,
        error_code=b"EFI_OUT_OF_RESOURCES" if status == 2 else None,
    )
    stride = width * 4
    size = stride * height
    pixels = (ctypes.c_uint8 * size)()
    fb = Framebuffer(pixels, size, width, height, stride, 0)
    context = Context()
    library.boot_ui_init(ctypes.byref(context))
    for message in messages:
        library.boot_ui_log(ctypes.byref(context), message)
    result = library.boot_ui_context_render(
        ctypes.byref(context), ctypes.byref(fb), ctypes.byref(plan), ctypes.byref(state)
    )
    if result != 0:
        raise RuntimeError(f"render {name}: {result}")
    filename = f"{name}.png"
    write_png(output / filename, width, height, stride, pixels)
    return {
        "image": filename,
        "title": f"{width} × {height}",
        "subtitle": f"{len(stages)} external stages · state {current + 1}" + (" · error" if status == 2 else ""),
    }

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--library", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    for old_image in args.output.glob("*.png"):
        old_image.unlink()
    library = ctypes.CDLL(str(args.library.resolve()))
    library.boot_ui_init.argtypes = [ctypes.POINTER(Context)]
    library.boot_ui_init.restype = ctypes.c_int
    library.boot_ui_log.argtypes = [ctypes.POINTER(Context), ctypes.c_char_p]
    library.boot_ui_log.restype = ctypes.c_int
    library.boot_ui_context_render.argtypes = [
        ctypes.POINTER(Context), ctypes.POINTER(Framebuffer), ctypes.POINTER(Plan), ctypes.POINTER(State)
    ]
    library.boot_ui_context_render.restype = ctypes.c_int
    cards = [
        render(library, args.output, "nt01-payload", 1800, 2880, STAGES, 1),
        render(library, args.output, "nt01-handoff", 1800, 2880, STAGES, 3, 1),
        render(library, args.output, "phone-1080", 1080, 1920, STAGES, 2),
        render(library, args.output, "phone-720", 720, 1280, STAGES, 1),
        render(library, args.output, "landscape-1920", 1920, 1080, STAGES, 2),
        render(library, args.output, "landscape-error", 2560, 1440, STAGES, 2, 2),
        render(library, args.output, "six-stage-plan", 1280, 720, SIX_STAGES, 3),
    ]
    body = "".join(
        f'<article><img src="{card["image"]}" alt="{card["title"]}"><div><h2>{card["title"]}</h2><p>{card["subtitle"]}</p></div></article>'
        for card in cards
    )
    html = f"""<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Boot UI render gallery</title><style>
:root {{ color-scheme: dark; background:#0b0e12; color:#f1f0e9; font-family:system-ui,sans-serif }}
body {{ margin:0; padding:40px }} header {{ max-width:900px; margin-bottom:32px }}
h1 {{ font-weight:500; letter-spacing:-.03em }} header p {{ color:#8b9798; line-height:1.6 }}
main {{ display:grid; grid-template-columns:repeat(auto-fit,minmax(280px,1fr)); gap:24px; align-items:start }}
article {{ overflow:hidden; border:1px solid #263033; border-radius:16px; background:#13181d }}
img {{ display:block; width:100%; max-height:720px; object-fit:contain; background:#0b0e12 }}
article div {{ padding:16px }} h2 {{ margin:0 0 6px; font-size:15px; font-weight:550 }}
p {{ margin:0; color:#7f8b8d; font-size:12px }} code {{ color:#9be7c4 }}
</style></head><body><header><h1>Boot UI render gallery</h1>
<p>Pure C framebuffer output. No UEFI, browser or hardware dependency. Every plan and current state is supplied by the caller. See <code>include/boot_ui.h</code>.</p></header><main>{body}</main></body></html>"""
    (args.output / "index.html").write_text(html)
    for card in cards:
        print(card["image"], card["title"], card["subtitle"])

if __name__ == "__main__":
    main()
