CC ?= cc
CFLAGS ?= -O2 -g
CPPFLAGS += -Iinclude -Isrc
WARNINGS := -std=c99 -Wall -Wextra -Werror -pedantic
BUILD := build
LIB_SOURCES := src/boot_ui.c src/boot_ui_context.c

.PHONY: all test sanitize gallery clean

all: test gallery

$(BUILD)/test_boot_ui: tests/test_boot_ui.c $(LIB_SOURCES) include/boot_ui.h src/boot_ui_font.h
	@mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) tests/test_boot_ui.c $(LIB_SOURCES) -o $@

$(BUILD)/libboot_ui.so: $(LIB_SOURCES) include/boot_ui.h src/boot_ui_font.h
	@mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -fPIC -shared $(LIB_SOURCES) -o $@

$(BUILD)/test_boot_ui_sanitize: tests/test_boot_ui.c $(LIB_SOURCES) include/boot_ui.h src/boot_ui_font.h
	@mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) -O1 -g $(WARNINGS) -fno-omit-frame-pointer -fsanitize=address,undefined tests/test_boot_ui.c $(LIB_SOURCES) -o $@

test: $(BUILD)/test_boot_ui
	./$(BUILD)/test_boot_ui

sanitize: $(BUILD)/test_boot_ui_sanitize
	./$(BUILD)/test_boot_ui_sanitize

gallery: $(BUILD)/libboot_ui.so
	python3 tools/render_gallery.py --library $(BUILD)/libboot_ui.so --output $(BUILD)/gallery

clean:
	rm -rf $(BUILD)
