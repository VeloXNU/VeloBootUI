# NT01 Firmware UI

A host-first, freestanding-friendly boot progress renderer. The library writes directly into a caller-provided 32-bit framebuffer. It does not select an operating system, define a boot chain, read files, allocate memory, or depend on UEFI.

## Build and verify

Requirements: a C99 compiler, Make, and Python 3. The gallery uses only the Python standard library.

```sh
make test       # native unit tests
make sanitize   # the same tests with ASan and UBSan
make gallery    # PNG renderings and build/gallery/index.html
```

No phone or firmware build is required for these commands.

## External stage plan

The caller owns both the stage plan and all state transitions. Four stages are only an example; tests also cover two- and six-stage plans.

```c
#include "boot_ui.h"

static const boot_ui_stage stages[] = {
  { "Firmware", "Firmware initialization", "Display is ready.", "BDS entry" },
  { "Payload",  "Payload ready",           "Payload verified.", "FAT ready" },
  { "Kernel",   "Starting kernel",         "Handing off.",       "Kernel entered" },
};

boot_ui_plan plan = {
  .stages = stages,
  .stage_count = 3,
  .product_name = "NT01 / UniXNU",
  .environment = "UEFI / Project Mu",
  .device_name = "QVANISE",
};

boot_ui_state state = {
  .current_stage = 1,
  .status = BOOT_UI_STATUS_ACTIVE,
  .progress_permille = BOOT_UI_PROGRESS_FROM_STAGE,
  .firmware_version = "0.1.0",
  .darwinboot_version = "2",
  .xnu_version = "12377.121.6",
  .payload_version = "24A446",
};

int result = boot_ui_render(&framebuffer, &plan, &state);
```

On a transition, the caller changes `current_stage` or `status` and renders again. `progress_permille` can explicitly supply 0–1000; `BOOT_UI_PROGRESS_FROM_STAGE` derives progress from the external plan. Error titles, details, and codes are caller-provided too.

Recent messages are owned by a `boot_ui_context`. Push text into the component, then pass the complete external state on every render. The context copies log text into a fixed eight-entry ring; the caller never supplies log arrays or counts.

```c
boot_ui_context ui;
boot_ui_init(&ui);
boot_ui_log(&ui, "[0.000] fastboot boot received");
boot_ui_log(&ui, "[0.014] RAM FAT filesystem ready");

state.current_stage = 1;
boot_ui_context_render(&ui, &framebuffer, &plan, &state);

state.current_stage = 2;  /* whole-state update */
boot_ui_context_render(&ui, &framebuffer, &plan, &state);
```

The renderer shows the latest three entries (or the latest one on a compact screen). `boot_ui_clear_logs(&ui)` empties the ring. The pure `boot_ui_render(&framebuffer, &plan, &state)` path renders the same whole state without component-owned logs.

## Framebuffer contract

`boot_ui_framebuffer` supplies:

- width and height in pixels;
- stride in bytes, including any row padding;
- allocation size, which must cover `stride * height`;
- one of `BGRX8888`, `RGBX8888`, `BGRA8888`, or `RGBA8888`.

The renderer clips drawing to the framebuffer and never writes row padding. Layout uses the actual width and height, including compact portrait and landscape screens. Small screens omit the secondary status card rather than drawing outside the canvas.

The core uses integer arithmetic and fixed-size stack buffers. A platform adapter is responsible for cache maintenance and for publishing the physical framebuffer.

## Host gallery

```sh
make gallery
python3 -m http.server 8081 --directory build/gallery
```

The gallery includes NT01 portrait, 1080p and 720p phones, landscape screens, an error state, and a six-stage external plan. 720×1280 is the smallest showcased phone layout; smaller dimensions appear only in defensive bounds tests. PNGs are produced from the same C renderer used by the tests, not from a separate web mockup. A rendered copy is also committed under `gallery/` for direct browsing.

## Current scope

- Boot progress and error presentation only.
- ASCII text using the bundled 17×33 bitmap font.
- Full-frame rendering; dirty-rectangle optimization can be added without changing the public API.
- No boot selection, input driver, log viewer, Android handling, or storage access.

The bundled DejaVu-derived bitmap font retains its original copyright and license in `src/boot_ui_font.h`.
