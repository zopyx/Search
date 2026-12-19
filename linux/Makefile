# Search for Linux — GTK 4 + WebKitGTK, built against the -dev packages
# unpacked into .sysroot by setup-dev.sh (no root needed).
#
#   ./setup-dev.sh && make        build ./search
#   make test                     unit tests (address, history, settings, suggest, ...)
#   make coverage                 C unit-test line coverage (gcov), report in build/coverage/report
#   make run                      build and start it
#   make clean

CC ?= gcc
# Test binaries use TEST_CC so `make coverage` can swap in a gcov wrapper
# without affecting the main build.
TEST_CC ?= $(CC)
COVERAGE_BUILD ?= build/coverage
COVERAGE_DUMP := $(COVERAGE_BUILD)/dump
COVERAGE_REPORT := $(COVERAGE_BUILD)/report
SYSROOT := .sysroot
BUILD := build

# Two ways to find GTK 4, WebKitGTK 6.0 and libsecret:
#  - .sysroot/.complete exists: the -dev packages unpacked by setup-dev.sh,
#    no root needed (the usual case on a desktop without -dev packages);
#  - otherwise: the system's own development packages through pkg-config
#    (CI runners and distributions with the -dev packages installed).
ifneq ($(wildcard $(SYSROOT)/.complete),)
SYS_INC := $(SYSROOT)/usr/include
SYS_LIB := $(SYSROOT)/usr/lib/x86_64-linux-gnu
INCLUDES := \
	-I$(SYS_INC)/gtk-4.0 \
	-I$(SYS_INC)/libsoup-3.0 \
	-I$(SYS_INC)/pango-1.0 \
	-I$(SYS_INC)/cairo \
	-I$(SYS_INC)/gdk-pixbuf-2.0 \
	-I$(SYS_INC)/graphene-1.0 \
	-I$(SYSROOT)/usr/lib/x86_64-linux-gnu/graphene-1.0/include \
	-I$(SYS_INC)/harfbuzz \
	-I$(SYS_INC)/freetype2 \
	-I$(SYS_INC)/fontconfig \
	-I$(SYS_INC)/libsecret-1 \
	-I/usr/include/glib-2.0 \
	-I/usr/lib/x86_64-linux-gnu/glib-2.0/include

# A WebKitGTK built from source (see "WebKit from source" in README.md)
# next to this checkout takes precedence over the unpacked 6.0 -dev subset.
LOCAL_WEBKIT := $(abspath ../../WebKit-deps/install)
ifneq ($(wildcard $(LOCAL_WEBKIT)/lib/pkgconfig/webkitgtk-6.0.pc),)
INCLUDES := -I$(LOCAL_WEBKIT)/include/webkitgtk-6.0 -I$(LOCAL_WEBKIT)/include/webkitgtk-6.0/jsc $(INCLUDES)
WEBKIT_LIB := $(LOCAL_WEBKIT)/lib
WEBKIT_RPATH := -Wl,-rpath,'$$ORIGIN/../../WebKit-deps/install/lib'
else
INCLUDES := -I$(SYS_INC)/webkitgtk-6.0 -I$(SYS_INC)/webkitgtk-6.0/jsc $(INCLUDES)
WEBKIT_LIB := $(SYS_LIB)
WEBKIT_RPATH := -Wl,-rpath,'$$ORIGIN/$(SYS_LIB)'
endif

# GTK 4 runs from the system; WebKitGTK 6.0 ships here either from .sysroot
# or from the local build, and the rpath finds it there.
LIBS := \
	-L$(WEBKIT_LIB) -L$(SYS_LIB) -L/usr/lib/x86_64-linux-gnu -Wl,--disable-new-dtags $(WEBKIT_RPATH) \
	-lwebkitgtk-6.0 -ljavascriptcoregtk-6.0 -lgtk-4 \
	-lpangocairo-1.0 -lpango-1.0 -lcairo -lcairo-gobject \
	-lgdk_pixbuf-2.0 -lgraphene-1.0 -lharfbuzz -lsoup-3.0 \
	-lsecret-1 -lnettle -lhogweed -lgmp -lgio-2.0 -lgmodule-2.0 -lgobject-2.0 -lglib-2.0 -lm -lz
else
PKG_MODULES := gtk4 webkitgtk-6.0 libsecret-1 libsoup-3.0
INCLUDES := $(shell pkg-config --cflags $(PKG_MODULES))
LIBS := $(shell pkg-config --libs $(PKG_MODULES)) -lgmodule-2.0 -lnettle -lhogweed -lgmp -lm -lz
endif

GLIB_CFLAGS := $(shell pkg-config --cflags glib-2.0 gobject-2.0 gio-2.0 2>/dev/null)
GLIB_LIBS := $(shell pkg-config --libs glib-2.0 gobject-2.0 gio-2.0 2>/dev/null)
SUGGEST_TEST_INCLUDES := $(shell pkg-config --cflags libsoup-3.0 2>/dev/null)
SUGGEST_TEST_LIBS := $(GLIB_LIBS) -lsoup-3.0
ifneq ($(wildcard $(SYSROOT)/.complete),)
SUGGEST_TEST_INCLUDES := -I$(SYS_INC)/libsoup-3.0
SUGGEST_TEST_LIBS := $(GLIB_LIBS) -L$(SYS_LIB) -lsoup-3.0
endif
SECRET_TEST_INCLUDES := $(shell pkg-config --cflags libsecret-1 2>/dev/null)
SECRET_TEST_LIBS := $(shell pkg-config --libs libsecret-1 2>/dev/null)
ifneq ($(wildcard $(SYSROOT)/.complete),)
SECRET_TEST_INCLUDES := -I$(SYS_INC)/libsecret-1
SECRET_TEST_LIBS := -L$(SYS_LIB) -lsecret-1
endif
WARN := -Wall -Wextra -Wno-deprecated-declarations
CFLAGS ?= -O2 -g
ALL_CFLAGS := $(CFLAGS) $(WARN) $(INCLUDES) $(GLIB_CFLAGS)

RESOURCES := $(BUILD)/resources.c
CORE := src/address.c src/gotoselection.c src/omnibox.c src/taboffers.c src/history.c src/atrest.c src/secureinput.c src/settings.c src/settings_index.c src/settings_transfer.c src/bookmarks.c src/session.c src/spaceproxy.c src/tabstate.c src/profiles.c src/spaces_export.c src/hides.c src/importer.c src/migration.c src/devmode.c src/sites.c src/reach_local.c src/secrets.c src/autofill.c src/autofill_secrets.c src/password_tools.c src/otp.c src/otp_secrets.c src/internal.c src/zoom.c src/privacy.c src/downloads.c src/screenshots.c src/menu.c src/shortcuts.c src/filters.c src/adblock.c src/suggest.c src/translate.c src/jsonx.c src/ai.c src/ai_engine.c src/scripting.c src/agent.c src/ai_secrets.c src/reading.c src/markdown.c src/archive.c src/textfile.c src/docview.c src/extensions.c src/pip.c src/updater.c src/http_auth.c src/http_auth_secrets.c src/http_cert.c src/http_cert_secrets.c src/neterror.c src/desktop.c src/titles.c src/i18n.c src/main.c
OBJS := $(patsubst src/%.c,$(BUILD)/%.o,$(CORE)) $(BUILD)/resources.o

.PHONY: all test coverage run clean install-desktop

all: search.bin

# The binary; ./search is the small launcher script beside it.
search.bin: $(OBJS)
	$(CC) $(ALL_CFLAGS) -o $@ $(OBJS) $(LIBS)

$(BUILD)/%.o: src/%.c src/address.h src/gotoselection.h src/omnibox.h src/taboffers.h src/history.h src/atrest.h src/secureinput.h src/settings.h src/settings_index.h src/settings_transfer.h src/bookmarks.h src/session.h src/spaceproxy.h src/tabstate.h src/profiles.h src/spaces_export.h src/hides.h src/importer.h src/migration.h src/devmode.h src/secrets.h src/autofill.h src/autofill_secrets.h src/password_tools.h src/otp.h src/otp_secrets.h src/internal.h src/zoom.h src/menu.h src/shortcuts.h src/privacy.h src/downloads.h src/screenshots.h src/sites.h src/reach_local.h src/filters.h src/adblock.h src/suggest.h src/translate.h src/jsonx.h src/ai.h src/ai_engine.h src/scripting.h src/agent.h src/ai_secrets.h src/reading.h src/markdown.h src/archive.h src/textfile.h src/docview.h src/extensions.h src/pip.h src/updater.h src/http_auth.h src/http_cert.h src/neterror.h src/desktop.h src/titles.h src/i18n.h src/i18n_gtk.h | $(BUILD)
	$(CC) $(ALL_CFLAGS) -c -o $@ $<

$(RESOURCES): $(wildcard data/*) | $(BUILD)
	glib-compile-resources --sourcedir=data --generate-source --target=$@ data/resources.gresource.xml

$(BUILD)/resources.o: $(RESOURCES)
	$(CC) $(GLIB_CFLAGS) $(shell pkg-config --cflags gio-2.0) -c -o $@ $<

$(BUILD):
	mkdir -p $(BUILD)

# The logic that decides where text goes, and the history behind the field's
# suggestions. Plain glib, no GTK, so they run headless.
$(BUILD)/test_address: tests/test_address.c src/address.c src/address.h src/omnibox.c src/omnibox.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_address.c src/address.c src/omnibox.c -lglib-2.0

$(BUILD)/test_gotoselection: tests/test_gotoselection.c src/gotoselection.c src/gotoselection.h src/address.c src/address.h src/omnibox.c src/omnibox.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_gotoselection.c src/gotoselection.c src/address.c src/omnibox.c -lglib-2.0

$(BUILD)/test_omnibox: tests/test_omnibox.c src/omnibox.c src/omnibox.h src/address.c src/address.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_omnibox.c src/omnibox.c src/address.c -lglib-2.0

$(BUILD)/test_history: tests/test_history.c src/history.c src/history.h src/atrest.c src/atrest.h src/omnibox.c src/omnibox.h src/address.c src/address.h src/migration.c src/migration.h src/importer.c src/importer.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_history.c src/history.c src/atrest.c src/omnibox.c src/address.c src/migration.c src/importer.c $(GLIB_LIBS) -ldl -lm -lnettle

$(BUILD)/test_atrest: tests/test_atrest.c src/atrest.c src/atrest.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_atrest.c src/atrest.c -lglib-2.0 -lgio-2.0 -lnettle

$(BUILD)/test_secureinput: tests/test_secureinput.c src/secureinput.c src/secureinput.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_secureinput.c src/secureinput.c -lglib-2.0

$(BUILD)/test_settings: tests/test_settings.c src/settings.c src/settings.h src/atrest.c src/atrest.h src/translate.h src/ai.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_settings.c src/settings.c src/atrest.c src/translate.c -lglib-2.0 -lgio-2.0 -lnettle

$(BUILD)/test_settings_index: tests/test_settings_index.c src/settings_index.c src/settings_index.h src/i18n.c src/i18n.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_settings_index.c src/settings_index.c src/i18n.c -lglib-2.0

$(BUILD)/test_settings_transfer: tests/test_settings_transfer.c src/settings_transfer.c src/settings_transfer.h src/settings.c src/settings.h src/atrest.c src/atrest.h src/shortcuts.c src/shortcuts.h src/menu.c src/menu.h src/i18n.c src/i18n.h src/translate.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_settings_transfer.c src/settings_transfer.c src/settings.c src/atrest.c src/translate.c src/shortcuts.c src/menu.c src/i18n.c -lglib-2.0 -lgio-2.0 -lgobject-2.0 -lnettle

$(BUILD)/test_translate: tests/test_translate.c src/translate.c src/translate.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_translate.c src/translate.c -lglib-2.0

$(BUILD)/test_ai: tests/test_ai.c src/ai.c src/ai.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(SUGGEST_TEST_INCLUDES) $(GLIB_CFLAGS) -o $@ tests/test_ai.c src/ai.c $(SUGGEST_TEST_LIBS)

$(BUILD)/test_ai_engine: tests/test_ai_engine.c src/ai_engine.c src/ai_engine.h src/ai.c src/ai.h src/jsonx.c src/jsonx.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(SUGGEST_TEST_INCLUDES) $(GLIB_CFLAGS) -o $@ tests/test_ai_engine.c src/ai_engine.c src/ai.c src/jsonx.c $(SUGGEST_TEST_LIBS) -lm

$(BUILD)/test_scripting: tests/test_scripting.c src/scripting.c src/scripting.h src/jsonx.c src/jsonx.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_scripting.c src/scripting.c src/jsonx.c $(GLIB_LIBS) -lm

$(BUILD)/test_agent: tests/test_agent.c src/agent.c src/agent.h src/jsonx.c src/jsonx.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_agent.c src/agent.c src/jsonx.c $(GLIB_LIBS) -lm

$(BUILD)/test_bookmarks: tests/test_bookmarks.c src/bookmarks.c src/bookmarks.h src/atrest.c src/atrest.h src/omnibox.c src/omnibox.h src/address.c src/address.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_bookmarks.c src/bookmarks.c src/atrest.c src/omnibox.c src/address.c -lglib-2.0 -lgio-2.0 -lnettle

$(BUILD)/test_session: tests/test_session.c src/session.c src/session.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_session.c src/session.c -lglib-2.0 -lm

$(BUILD)/test_spaceproxy: tests/test_spaceproxy.c src/spaceproxy.c src/spaceproxy.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_spaceproxy.c src/spaceproxy.c -lglib-2.0

$(BUILD)/test_tabsleep: tests/test_tabsleep.c src/tabstate.c src/tabstate.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_tabsleep.c src/tabstate.c -lglib-2.0

$(BUILD)/test_taboffers: tests/test_taboffers.c src/taboffers.c src/taboffers.h src/address.c src/address.h src/omnibox.c src/omnibox.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_taboffers.c src/taboffers.c src/address.c src/omnibox.c -lglib-2.0

$(BUILD)/test_profiles: tests/test_profiles.c src/profiles.c src/profiles.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_profiles.c src/profiles.c -lglib-2.0

$(BUILD)/test_spaces_export: tests/test_spaces_export.c src/spaces_export.c src/spaces_export.h src/session.c src/session.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_spaces_export.c src/spaces_export.c src/session.c -lglib-2.0 -lm

$(BUILD)/test_hides: tests/test_hides.c src/hides.c src/hides.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_hides.c src/hides.c -lglib-2.0

$(BUILD)/test_sites: tests/test_sites.c src/sites.c src/sites.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_sites.c src/sites.c -lglib-2.0

$(BUILD)/test_reach_local: tests/test_reach_local.c src/reach_local.c src/reach_local.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) $(SUGGEST_TEST_INCLUDES) -o $@ tests/test_reach_local.c src/reach_local.c $(GLIB_LIBS) -lgio-2.0

$(BUILD)/test_importer: tests/test_importer.c src/importer.c src/importer.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_importer.c src/importer.c -lglib-2.0

$(BUILD)/test_migration: tests/test_migration.c src/migration.c src/migration.h src/importer.c src/importer.h src/password_tools.c src/password_tools.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_migration.c src/migration.c src/importer.c src/password_tools.c $(GLIB_LIBS) -ldl -lm

$(BUILD)/test_otp: tests/test_otp.c src/otp.c src/otp.h src/otp_secrets.c src/otp_secrets.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) $(SECRET_TEST_INCLUDES) -o $@ tests/test_otp.c src/otp.c src/otp_secrets.c $(GLIB_LIBS) $(SECRET_TEST_LIBS)

$(BUILD)/test_password_tools: tests/test_password_tools.c src/password_tools.c src/password_tools.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_password_tools.c src/password_tools.c -lglib-2.0 -lm

$(BUILD)/test_autofill: tests/test_autofill.c src/autofill.c src/autofill.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_autofill.c src/autofill.c -lglib-2.0

$(BUILD)/test_devmode: tests/test_devmode.c src/devmode.c src/devmode.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_devmode.c src/devmode.c -lglib-2.0

$(BUILD)/test_internal: tests/test_internal.c src/internal.c src/internal.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_internal.c src/internal.c -lglib-2.0

$(BUILD)/test_zoom: tests/test_zoom.c src/zoom.c src/zoom.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_zoom.c src/zoom.c -lglib-2.0 -lm

$(BUILD)/test_downloads: tests/test_downloads.c src/downloads.c src/downloads.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_downloads.c src/downloads.c -lglib-2.0

$(BUILD)/test_screenshots: tests/test_screenshots.c src/screenshots.c src/screenshots.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_screenshots.c src/screenshots.c $(GLIB_LIBS)

$(BUILD)/test_menu: tests/test_menu.c src/menu.c src/menu.h src/shortcuts.c src/shortcuts.h src/i18n.c src/i18n.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_menu.c src/menu.c src/shortcuts.c src/i18n.c -lglib-2.0 -lgio-2.0 -lgobject-2.0

$(BUILD)/test_shortcuts: tests/test_shortcuts.c src/shortcuts.c src/shortcuts.h src/menu.c src/menu.h src/i18n.c src/i18n.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_shortcuts.c src/shortcuts.c src/menu.c src/i18n.c -lglib-2.0 -lgio-2.0 -lgobject-2.0

$(BUILD)/test_filters: tests/test_filters.c src/filters.c src/filters.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_filters.c src/filters.c -lglib-2.0

$(BUILD)/test_adblock: tests/test_adblock.c src/adblock.c src/adblock.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_adblock.c src/adblock.c -lglib-2.0

$(BUILD)/test_updater: tests/test_updater.c src/updater.c src/updater.h src/archive.c src/archive.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(SUGGEST_TEST_INCLUDES) $(GLIB_CFLAGS) -o $@ tests/test_updater.c src/updater.c src/archive.c $(SUGGEST_TEST_LIBS) -lnettle -lhogweed -lgmp -lz -lm

$(BUILD)/test_suggest: tests/test_suggest.c src/suggest.c src/suggest.h src/address.c src/address.h src/omnibox.c src/omnibox.h src/settings.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(SUGGEST_TEST_INCLUDES) $(GLIB_CFLAGS) -o $@ tests/test_suggest.c src/suggest.c src/address.c src/omnibox.c $(SUGGEST_TEST_LIBS)

$(BUILD)/test_privacy: tests/test_privacy.c src/privacy.c src/privacy.h src/history.c src/history.h src/atrest.c src/atrest.h src/omnibox.c src/omnibox.h src/address.c src/address.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_privacy.c src/privacy.c src/history.c src/atrest.c src/omnibox.c src/address.c -lglib-2.0 -lgio-2.0 -lnettle

$(BUILD)/test_markdown: tests/test_markdown.c src/markdown.c src/markdown.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_markdown.c src/markdown.c -lglib-2.0

$(BUILD)/test_textfile: tests/test_textfile.c src/textfile.c src/textfile.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_textfile.c src/textfile.c -lglib-2.0

$(BUILD)/test_archive: tests/test_archive.c src/archive.c src/archive.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_archive.c src/archive.c -lglib-2.0 -lz -lnettle

$(BUILD)/test_docview: tests/test_docview.c src/docview.c src/docview.h src/markdown.c src/markdown.h src/textfile.c src/textfile.h src/internal.c src/internal.h src/archive.c src/archive.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_docview.c src/docview.c src/markdown.c src/textfile.c src/internal.c src/archive.c -lglib-2.0 -lz -lnettle

$(BUILD)/test_extensions: tests/test_extensions.c src/extensions.c src/extensions.h $(BUILD)/resources.o | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_extensions.c src/extensions.c $(BUILD)/resources.o -lglib-2.0 -lgio-2.0 -lgobject-2.0 -lnettle -lhogweed -lgmp

$(BUILD)/test_reading: tests/test_reading.c src/reading.c src/reading.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_reading.c src/reading.c -lglib-2.0 -lm

$(BUILD)/test_pip: tests/test_pip.c src/pip.c src/pip.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_pip.c src/pip.c -lglib-2.0 -lm

$(BUILD)/test_http_auth: tests/test_http_auth.c src/http_auth.c src/http_auth.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_http_auth.c src/http_auth.c -lglib-2.0

$(BUILD)/test_http_cert: tests/test_http_cert.c src/http_cert.c src/http_cert.h src/http_cert_secrets.c | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) $(SECRET_TEST_INCLUDES) -o $@ tests/test_http_cert.c src/http_cert.c src/http_cert_secrets.c $(GLIB_LIBS) $(SECRET_TEST_LIBS)

$(BUILD)/test_neterror: tests/test_neterror.c src/neterror.c src/neterror.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) $(SUGGEST_TEST_INCLUDES) -o $@ tests/test_neterror.c src/neterror.c $(SUGGEST_TEST_LIBS)

$(BUILD)/test_desktop: tests/test_desktop.c src/desktop.c src/desktop.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_desktop.c src/desktop.c -lglib-2.0 -lgio-2.0

$(BUILD)/test_titles: tests/test_titles.c src/titles.c src/titles.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_titles.c src/titles.c -lglib-2.0

$(BUILD)/test_i18n: tests/test_i18n.c src/i18n.c src/i18n.h src/menu.c src/menu.h src/settings_index.c src/settings_index.h | $(BUILD)
	$(TEST_CC) $(CFLAGS) $(WARN) -Isrc $(GLIB_CFLAGS) -o $@ tests/test_i18n.c src/i18n.c src/menu.c src/settings_index.c $(GLIB_LIBS)

test: $(BUILD)/test_address $(BUILD)/test_gotoselection $(BUILD)/test_omnibox $(BUILD)/test_history $(BUILD)/test_atrest $(BUILD)/test_secureinput $(BUILD)/test_settings $(BUILD)/test_settings_index $(BUILD)/test_settings_transfer $(BUILD)/test_bookmarks $(BUILD)/test_session $(BUILD)/test_spaceproxy $(BUILD)/test_tabsleep $(BUILD)/test_taboffers $(BUILD)/test_profiles $(BUILD)/test_spaces_export $(BUILD)/test_hides $(BUILD)/test_sites $(BUILD)/test_reach_local $(BUILD)/test_importer $(BUILD)/test_migration $(BUILD)/test_password_tools $(BUILD)/test_otp $(BUILD)/test_autofill $(BUILD)/test_devmode $(BUILD)/test_internal $(BUILD)/test_zoom $(BUILD)/test_downloads $(BUILD)/test_screenshots $(BUILD)/test_menu $(BUILD)/test_shortcuts $(BUILD)/test_filters $(BUILD)/test_adblock $(BUILD)/test_updater $(BUILD)/test_suggest $(BUILD)/test_translate $(BUILD)/test_ai $(BUILD)/test_ai_engine $(BUILD)/test_scripting $(BUILD)/test_agent $(BUILD)/test_privacy $(BUILD)/test_reading $(BUILD)/test_markdown $(BUILD)/test_textfile $(BUILD)/test_archive $(BUILD)/test_docview $(BUILD)/test_extensions $(BUILD)/test_pip $(BUILD)/test_http_auth $(BUILD)/test_http_cert $(BUILD)/test_neterror $(BUILD)/test_desktop $(BUILD)/test_titles $(BUILD)/test_i18n
	$(BUILD)/test_address
	$(BUILD)/test_gotoselection
	$(BUILD)/test_omnibox
	$(BUILD)/test_history
	$(BUILD)/test_atrest
	$(BUILD)/test_secureinput
	$(BUILD)/test_settings
	$(BUILD)/test_settings_index
	$(BUILD)/test_settings_transfer
	$(BUILD)/test_bookmarks
	$(BUILD)/test_session
	$(BUILD)/test_spaceproxy
	$(BUILD)/test_tabsleep
	$(BUILD)/test_taboffers
	$(BUILD)/test_profiles
	$(BUILD)/test_spaces_export
	$(BUILD)/test_hides
	$(BUILD)/test_sites
	$(BUILD)/test_reach_local
	$(BUILD)/test_importer
	$(BUILD)/test_migration
	$(BUILD)/test_password_tools
	$(BUILD)/test_otp
	$(BUILD)/test_autofill
	node tests/test_autofill_js.js
	node tests/test_login_js.js
	node tests/test_selection_js.js
	node tests/test_peek_js.js
	node tests/test_reach_local_js.js
	python3 tests/test_peek_mission_source.py
	$(BUILD)/test_devmode
	$(BUILD)/test_internal
	$(BUILD)/test_zoom
	$(BUILD)/test_downloads
	$(BUILD)/test_screenshots
	$(BUILD)/test_menu
	$(BUILD)/test_shortcuts
	$(BUILD)/test_filters
	$(BUILD)/test_adblock
	$(BUILD)/test_updater
	$(BUILD)/test_suggest
	$(BUILD)/test_translate
	$(BUILD)/test_ai
	python3 tests/test_ai_http.py $(BUILD)/test_ai
	SEARCH_FAKE_ENGINE="$(CURDIR)/tests/fake_ai_engine.py" $(BUILD)/test_ai_engine
	python3 tests/test_ai_engine_http.py $(BUILD)/test_ai_engine
	$(BUILD)/test_scripting
	$(BUILD)/test_agent
	python3 tests/test_search_mcp.py
	$(BUILD)/test_privacy
	$(BUILD)/test_reading
	$(BUILD)/test_markdown
	$(BUILD)/test_textfile
	$(BUILD)/test_archive
	$(BUILD)/test_docview
	$(BUILD)/test_desktop
	$(BUILD)/test_titles
	$(BUILD)/test_i18n
	python3 tests/test_i18n_coverage.py
	node tests/test_pip_js.js
	node tests/test_media_js.js
	node tests/test_extensions_js.js
	node tests/test_stickers_js.js
	$(BUILD)/test_pip
	$(BUILD)/test_extensions
	$(BUILD)/test_http_auth
	$(BUILD)/test_http_cert
	$(BUILD)/test_neterror

test-parity:
	python3 tests/check_test_parity.py

test-parity-strict:
	python3 tests/check_test_parity.py --strict

test-overview:
	python3 tests/test_overview.py

test-overview-write:
	python3 tests/test_overview.py --write

test-all:
	bash tests/run_all_tests.sh

# C unit-test line coverage with gcc's own gcov (no external packages).
# Test binaries are rebuilt with --coverage into build/coverage/tests, run
# through the normal `test` target, and their per-binary .gcno/.gcda files are
# kept under build/coverage/dump.  The report script merges the gcov JSON and
# writes build/coverage/report/{summary.txt,coverage.json} plus the committed
# snapshot tests/COVERAGE.json that test_overview.py reads for the badge.
coverage:
	COVERAGE_DUMP_DIR="$(CURDIR)/$(COVERAGE_DUMP)" COVERAGE_REAL_CC="$(CC)" $(MAKE) \
		BUILD="$(COVERAGE_BUILD)/tests" TEST_CC="bash tests/coverage-cc.sh" \
		CFLAGS="-O0 -g" test
	python3 tests/coverage_report.py --linux-root . --dump "$(COVERAGE_DUMP)" \
		--out "$(COVERAGE_REPORT)" --snapshot tests/COVERAGE.json
	@cat "$(COVERAGE_REPORT)/summary.txt"

install-desktop: search.bin
	./install-desktop.sh

run: search.bin
	./search

clean:
	rm -rf $(BUILD) search.bin
