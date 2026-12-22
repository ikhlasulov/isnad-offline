CC = i686-w64-mingw32-gcc
CXX = i686-w64-mingw32-g++
RC = i686-w64-mingw32-windres

CXXFLAGS ?= -std=c++17 -O2 -msse2 -mfpmath=sse -Wall -Wextra -Wpedantic \
	-DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0501 -DWINVER=0x0501 -DNTDDI_VERSION=0x05010300 -Isrc -I$(COMMON_DIR)/src -I$(COMMON_DIR)/src/third_party/miniz -Ibuild/gen
CFLAGS ?= -O2 -Wall -Wextra -Wno-type-limits -D_WIN32_WINNT=0x0501 -DWINVER=0x0501 -DNTDDI_VERSION=0x05010300 -I$(COMMON_DIR)/src/third_party/miniz
LDFLAGS ?= -municode -mwindows -static -static-libgcc -static-libstdc++
LDLIBS ?= -lcomctl32 -lshell32 -luser32 -lgdi32 -ladvapi32

BUILD ?= build
DIST ?= dist
COMMON_DIR ?= third_party/win32-common

CORE_SRC := src/localize.cpp src/util.cpp src/settings.cpp src/hadith.cpp \
	src/search.cpp src/render.cpp
COMMON_SRC := $(COMMON_DIR)/src/json.cpp $(COMMON_DIR)/src/atomic_file.cpp \
	$(COMMON_DIR)/src/text_util.cpp $(COMMON_DIR)/src/search_text.cpp
APP_SRC := src/main.cpp src/mainwindow.cpp src/dialogs.cpp
MINIZ_SRC := $(COMMON_DIR)/src/third_party/miniz/miniz.c \
	$(COMMON_DIR)/src/third_party/miniz/miniz_tinfl.c \
	$(COMMON_DIR)/src/third_party/miniz/miniz_tdef.c

COMMON_OBJ := $(patsubst $(COMMON_DIR)/src/%.cpp,$(BUILD)/common_%.o,$(COMMON_SRC))
COMMON_TEST_OBJ := $(patsubst $(COMMON_DIR)/src/%.cpp,$(BUILD)/common_%.test.o,$(COMMON_SRC))
CORE_OBJ := $(patsubst src/%.cpp,$(BUILD)/%.o,$(CORE_SRC)) $(COMMON_OBJ)
APP_OBJ := $(patsubst src/%.cpp,$(BUILD)/%.o,$(APP_SRC))
MINIZ_OBJ := $(patsubst $(COMMON_DIR)/src/third_party/miniz/%.c,$(BUILD)/miniz_%.o,$(MINIZ_SRC))
TEST_CORE_OBJ := $(patsubst src/%.cpp,$(BUILD)/%.test.o,$(CORE_SRC)) $(COMMON_TEST_OBJ)

GEN := build/gen/data.rc build/gen/data_ids.h
VERSION_ARGS := --name "Isnad" --description "Isnad" --internal Isnad --exe Isnad.exe

.PHONY: all app dist test tests data clean

all: app

app: $(DIST)/Isnad.exe

data:
	python3 tools/build_data.py
	python3 tools/pack_data.py

$(GEN) &: tools/pack_data.py tools/build_data.py data/books.json $(wildcard data/books/*.json)
	python3 tools/pack_data.py

$(BUILD)/gen/version.h $(BUILD)/gen/version.rc $(BUILD)/gen/version.iss $(BUILD)/gen/gen_version.manifest &: VERSION tools/gen_version.py src/app.manifest | $(BUILD)
	python3 tools/gen_version.py $(VERSION_ARGS)

$(BUILD)/version.res: $(BUILD)/gen/version.rc | $(BUILD)
	$(RC) -I src -I build/gen -i $< -O coff -o $@

$(BUILD)/%.o: src/%.cpp src/*.h $(BUILD)/gen/data_ids.h $(BUILD)/gen/version.h | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/%.test.o: src/%.cpp src/*.h $(BUILD)/gen/data_ids.h $(BUILD)/gen/version.h | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/common_%.o: $(COMMON_DIR)/src/%.cpp $(COMMON_DIR)/src/*.h | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/common_%.test.o: $(COMMON_DIR)/src/%.cpp $(COMMON_DIR)/src/*.h | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/miniz_%.o: $(COMMON_DIR)/src/third_party/miniz/%.c $(COMMON_DIR)/src/third_party/miniz/*.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/app.res: src/app.rc src/app.manifest $(BUILD)/gen/gen_version.manifest src/resource.h $(GEN) \
		src/assets/app.ico \
		build/gen/meta.json.z build/gen/chunk_0000.json.z \
		build/gen/chunk_1374.json.z \
		build/gen/search_0.json.z build/gen/search_1.json.z | $(BUILD)
	$(RC) -I src -I build/gen -i src/app.rc -O coff -o $@

$(BUILD):
	mkdir -p $(BUILD)

$(DIST)/Isnad.exe: $(CORE_OBJ) $(MINIZ_OBJ) $(APP_OBJ) $(BUILD)/app.res $(BUILD)/version.res
	mkdir -p $(DIST)
	$(CXX) $(LDFLAGS) -o $@ $(CORE_OBJ) $(MINIZ_OBJ) $(APP_OBJ) \
		$(BUILD)/app.res $(BUILD)/version.res $(LDLIBS)

dist: app

$(BUILD)/test_isnad.exe: tests/test_isnad.cpp $(TEST_CORE_OBJ) $(MINIZ_OBJ) \
		$(BUILD)/app.res | $(BUILD)
	$(CXX) $(CXXFLAGS) -mconsole -static -static-libgcc -static-libstdc++ \
		-o $@ tests/test_isnad.cpp $(TEST_CORE_OBJ) $(MINIZ_OBJ) \
		$(BUILD)/app.res $(LDLIBS)

test: $(BUILD)/test_isnad.exe
tests: $(BUILD)/test_isnad.exe

clean:
	rm -rf $(BUILD) $(DIST)
