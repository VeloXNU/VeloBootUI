#include "boot_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GUARD 32
#define GUARD_BYTE 0xa5

static const boot_ui_stage four_stages[] = {
  { "Firmware", "Firmware initialization", "Display and boot services are available.", "BDS entry" },
  { "Payload", "Payload ready", "Payload and arguments have been validated.", "RAM FAT ready" },
  { "Loader", "Loading kernel", "The loader is placing the kernel collection.", "DarwinBoot active" },
  { "XNU", "Starting XNU", "The kernel owns the framebuffer.", "Handoff complete" }
};

static const boot_ui_stage two_stages[] = {
  { "Prepare", "Preparing", "Preparing the boot image.", "Preparing" },
  { "Start", "Starting", "Starting the selected kernel.", "Starting" }
};

static const boot_ui_stage six_stages[] = {
  { "One", "Stage one", "First external stage.", "One" },
  { "Two", "Stage two", "Second external stage.", "Two" },
  { "Three", "Stage three", "Third external stage.", "Three" },
  { "Four", "Stage four", "Fourth external stage.", "Four" },
  { "Five", "Stage five", "Fifth external stage.", "Five" },
  { "Six", "Stage six", "Sixth external stage.", "Six" }
};

typedef struct {
  uint8_t *allocation;
  size_t allocation_size;
  size_t raw_size;
  boot_ui_framebuffer fb;
} fixture;

static boot_ui_plan plan_for(const boot_ui_stage *stages, size_t count) {
  boot_ui_plan plan;
  memset(&plan, 0, sizeof(plan));
  plan.stages = stages;
  plan.stage_count = count;
  plan.product_name = "NT01 / UniXNU";
  plan.environment = "UEFI · BDS";
  plan.device_name = "QVANISE · TEST FRAMEBUFFER";
  return plan;
}

static boot_ui_state default_state(void) {
  boot_ui_state state;
  memset(&state, 0, sizeof(state));
  state.current_stage = 1;
  state.status = BOOT_UI_STATUS_ACTIVE;
  state.progress_permille = BOOT_UI_PROGRESS_FROM_STAGE;
  state.firmware_version = "0.1.0+test";
  state.darwinboot_version = "2";
  state.xnu_version = "12377.121.6";
  state.payload_version = "24A446";
  return state;
}

static fixture make_fixture(uint32_t width, uint32_t height,
                            boot_ui_pixel_format format, uint32_t padding) {
  fixture f;
  size_t row;
  memset(&f, 0, sizeof(f));
  f.fb.width = width;
  f.fb.height = height;
  f.fb.stride = width * 4 + padding;
  f.fb.format = format;
  f.raw_size = (size_t)f.fb.stride * height;
  f.allocation_size = f.raw_size + 2 * GUARD;
  f.allocation = (uint8_t *)malloc(f.allocation_size);
  if (f.allocation == NULL) {
    fprintf(stderr, "allocation failed\n");
    exit(2);
  }
  memset(f.allocation, GUARD_BYTE, f.allocation_size);
  f.fb.pixels = f.allocation + GUARD;
  f.fb.size = f.raw_size;
  for (row = 0; row < height; ++row) {
    uint8_t *unused = f.fb.pixels + row * f.fb.stride + width * 4;
    (void)unused;
  }
  return f;
}

static void check_guards(const fixture *f) {
  size_t index;
  for (index = 0; index < GUARD; ++index) {
    if (f->allocation[index] != GUARD_BYTE ||
        f->allocation[GUARD + f->raw_size + index] != GUARD_BYTE) {
      fprintf(stderr, "guard byte overwritten\n");
      exit(1);
    }
  }
  if (f->fb.stride > f->fb.width * 4) {
    uint32_t row;
    for (row = 0; row < f->fb.height; ++row) {
      const uint8_t *padding = f->fb.pixels + (size_t)row * f->fb.stride + f->fb.width * 4;
      for (index = 0; index < f->fb.stride - f->fb.width * 4; ++index) {
        if (padding[index] != GUARD_BYTE) {
          fprintf(stderr, "stride padding overwritten at row %u\n", row);
          exit(1);
        }
      }
    }
  }
}

static void free_fixture(fixture *f) {
  check_guards(f);
  free(f->allocation);
  f->allocation = NULL;
}

static uint64_t hash_bytes(const uint8_t *data, size_t size) {
  uint64_t hash = 1469598103934665603ULL;
  size_t index;
  for (index = 0; index < size; ++index) {
    hash ^= data[index];
    hash *= 1099511628211ULL;
  }
  return hash;
}

static void expect(int condition, const char *message) {
  if (!condition) {
    fprintf(stderr, "FAIL: %s\n", message);
    exit(1);
  }
}

static void test_errors(void) {
  fixture f = make_fixture(64, 64, BOOT_UI_PIXEL_BGRX8888, 0);
  boot_ui_plan plan = plan_for(four_stages, 4);
  boot_ui_state state = default_state();
  boot_ui_framebuffer saved;
  expect(boot_ui_render(NULL, &plan, &state) == BOOT_UI_ERROR_INVALID_ARGUMENT, "null framebuffer");
  expect(boot_ui_render(&f.fb, NULL, &state) == BOOT_UI_ERROR_INVALID_ARGUMENT, "null plan");
  expect(boot_ui_render(&f.fb, &plan, NULL) == BOOT_UI_ERROR_INVALID_ARGUMENT, "null state");
  plan.stages = NULL;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_ERROR_NO_STAGES, "null stages");
  plan.stages = four_stages;
  plan.stage_count = 0;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_ERROR_NO_STAGES, "empty stages");
  plan.stage_count = 4;
  state.current_stage = 4;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_ERROR_STAGE_OUT_OF_RANGE, "stage range");
  state.current_stage = 1;
  state.status = (boot_ui_status)9;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_ERROR_INVALID_ARGUMENT, "status range");
  state = default_state();
  saved = f.fb;
  f.fb.width = 0;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_ERROR_INVALID_ARGUMENT, "zero width");
  f.fb = saved;
  f.fb.stride = 4;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_ERROR_INVALID_ARGUMENT, "short stride");
  f.fb = saved;
  f.fb.size--;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_ERROR_BUFFER_TOO_SMALL, "short buffer");
  f.fb = saved;
  f.fb.format = (boot_ui_pixel_format)99;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_ERROR_UNSUPPORTED_FORMAT, "pixel format");
  f.fb = saved;
  expect(boot_ui_result_string(BOOT_UI_OK) != NULL, "result strings");
  expect(boot_ui_result_string(-999) != NULL, "unknown result string");
  free_fixture(&f);
}

static void test_pixel_formats(void) {
  static const uint8_t expected[4][4] = {
    { 0x12, 0x0e, 0x0b, 0x00 },
    { 0x0b, 0x0e, 0x12, 0x00 },
    { 0x12, 0x0e, 0x0b, 0xff },
    { 0x0b, 0x0e, 0x12, 0xff }
  };
  int format;
  for (format = BOOT_UI_PIXEL_BGRX8888; format <= BOOT_UI_PIXEL_RGBA8888; ++format) {
    fixture f = make_fixture(96, 96, (boot_ui_pixel_format)format, 12);
    boot_ui_plan plan = plan_for(two_stages, 2);
    boot_ui_state state = default_state();
    state.current_stage = 0;
    expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_OK, "format render");
    expect(memcmp(f.fb.pixels, expected[format], 4) == 0, "background channel order");
    free_fixture(&f);
  }
}

static void test_sizes_and_plans(void) {
  static const uint32_t sizes[][2] = {
    { 1, 1 }, { 17, 23 }, { 100, 2000 }, { 2000, 100 },
    { 320, 480 }, { 480, 320 }, { 720, 1280 }, { 1080, 1920 },
    { 1440, 2560 }, { 1800, 2880 }, { 1920, 1080 }, { 2560, 1440 }
  };
  size_t index;
  for (index = 0; index < sizeof(sizes) / sizeof(sizes[0]); ++index) {
    fixture f = make_fixture(sizes[index][0], sizes[index][1], BOOT_UI_PIXEL_BGRX8888, 8);
    boot_ui_plan plan = plan_for(index % 2 ? six_stages : four_stages, index % 2 ? 6 : 4);
    boot_ui_state state = default_state();
    state.current_stage = index % plan.stage_count;
    state.progress_permille = index % 3 == 0 ? 500 : BOOT_UI_PROGRESS_FROM_STAGE;
    expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_OK, "adaptive render");
    if (index % 3 == 0) {
      state.status = BOOT_UI_STATUS_ERROR;
      state.error_title = "Boot stopped with a deliberately long diagnostic title";
      state.error_detail = "External error detail is clipped without leaving the framebuffer bounds.";
      state.error_code = "EFI_OUT_OF_RESOURCES";
      expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_OK, "adaptive error render");
    }
    free_fixture(&f);
  }
}

static void test_determinism_and_updates(void) {
  fixture f = make_fixture(480, 800, BOOT_UI_PIXEL_RGBA8888, 4);
  boot_ui_plan plan = plan_for(four_stages, 4);
  boot_ui_state state = default_state();
  uint64_t first;
  uint64_t second;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_OK, "initial render");
  first = hash_bytes(f.fb.pixels, f.raw_size);
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_OK, "repeat render");
  second = hash_bytes(f.fb.pixels, f.raw_size);
  expect(first == second, "deterministic output");
  state.current_stage = 2;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_OK, "stage update");
  expect(hash_bytes(f.fb.pixels, f.raw_size) != second, "external stage update changes output");
  state.progress_permille = 900;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_OK, "explicit progress");
  state.progress_permille = 5000;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_OK, "clamped progress");
  state.status = BOOT_UI_STATUS_COMPLETE;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_OK, "complete progress");
  free_fixture(&f);
}

static void test_long_text(void) {
  fixture f = make_fixture(320, 480, BOOT_UI_PIXEL_RGBX8888, 16);
  boot_ui_stage stages[2];
  char long_text[900];
  boot_ui_plan plan;
  boot_ui_state state = default_state();
  boot_ui_context context;
  memset(long_text, 'X', sizeof(long_text) - 1);
  long_text[sizeof(long_text) - 1] = '\0';
  memcpy(stages, two_stages, sizeof(stages));
  stages[0].title = long_text;
  stages[0].detail = long_text;
  stages[0].status = long_text;
  plan = plan_for(stages, 2);
  state.current_stage = 0;
  state.firmware_version = long_text;
  state.darwinboot_version = long_text;
  state.xnu_version = long_text;
  state.payload_version = long_text;
  expect(boot_ui_init(&context) == BOOT_UI_OK, "context init for long log");
  expect(boot_ui_log(&context, long_text) == BOOT_UI_OK, "push long log");
  expect(boot_ui_context_render(&context, &f.fb, &plan, &state) == BOOT_UI_OK, "long external strings");
  free_fixture(&f);
}

static void test_logs(void) {
  fixture f = make_fixture(720, 1280, BOOT_UI_PIXEL_BGRX8888, 8);
  boot_ui_plan plan = plan_for(four_stages, 4);
  boot_ui_state state = default_state();
  boot_ui_context context;
  static const char *logs[] = {
    "fastboot boot received",
    "display ready",
    "RAM FAT ready",
    "DarwinBoot protocol ready",
    "inputs validated",
    "handing off to XNU"
  };
  uint64_t without_logs;
  uint64_t with_logs;
  size_t index;
  expect(boot_ui_render(&f.fb, &plan, &state) == BOOT_UI_OK, "render without logs");
  without_logs = hash_bytes(f.fb.pixels, f.raw_size);
  expect(boot_ui_init(&context) == BOOT_UI_OK, "context init");
  expect(boot_ui_log(&context, "") == BOOT_UI_ERROR_INVALID_ARGUMENT, "empty log rejected");
  for (index = 0; index < 6; ++index) {
    expect(boot_ui_log(&context, logs[index]) == BOOT_UI_OK, "push log");
  }
  expect(boot_ui_context_render(&context, &f.fb, &plan, &state) == BOOT_UI_OK, "context render");
  with_logs = hash_bytes(f.fb.pixels, f.raw_size);
  expect(without_logs != with_logs, "internal logs change output");
  state.current_stage = 2;
  expect(boot_ui_context_render(&context, &f.fb, &plan, &state) == BOOT_UI_OK, "whole state update");
  expect(hash_bytes(f.fb.pixels, f.raw_size) != with_logs, "whole state changes rendering");
  for (index = 0; index < 6; ++index) {
    expect(boot_ui_log(&context, "ring overflow test") == BOOT_UI_OK, "ring capacity push");
  }
  expect(context.log_count == BOOT_UI_LOG_CAPACITY, "fixed ring capacity");
  expect(boot_ui_clear_logs(&context) == BOOT_UI_OK, "clear logs");
  expect(context.log_count == 0, "clear log count");
  expect(boot_ui_context_render(&context, &f.fb, &plan, &state) == BOOT_UI_OK, "cleared log render");
  free_fixture(&f);
}

int main(void) {
  test_errors();
  test_pixel_formats();
  test_sizes_and_plans();
  test_determinism_and_updates();
  test_long_text();
  test_logs();
  puts("PASS: errors, pixel formats, stride guards, adaptive sizes, external plans, updates, long text, logs");
  return 0;
}
