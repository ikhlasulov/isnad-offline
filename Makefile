CC = i686-w64-mingw32-gcc
CXX = i686-w64-mingw32-g++
RC = i686-w64-mingw32-windres

CXXFLAGS ?= -std=c++17 -O2 -msse2 -mfpmath=sse -Wall -Wextra -Wpedantic \
	-DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -Isrc -Isrc/third_party/miniz -Ibuild/gen
CFLAGS ?= -O2 -Wall -Wextra -Wno-type-limits -Isrc/third_party/miniz
LDFLAGS ?= -municode -mwindows -static -static-libgcc -static-libstdc++
LDLIBS ?= -lcomctl32 -lshell32 -luser32 -lgdi32 -ladvapi32

BUILD ?= build
DIST ?= dist

CORE_SRC := src/util.cpp src/json.cpp src/settings.cpp src/hadith.cpp \
	src/search.cpp src/render.cpp
APP_SRC := src/main.cpp src/mainwindow.cpp src/dialogs.cpp
MINIZ_SRC := src/third_party/miniz/miniz.c src/third_party/miniz/miniz_tinfl.c \
	src/third_party/miniz/miniz_tdef.c

CORE_OBJ := $(patsubst src/%.cpp,$(BUILD)/%.o,$(CORE_SRC))
APP_OBJ := $(patsubst src/%.cpp,$(BUILD)/%.o,$(APP_SRC))
MINIZ_OBJ := $(patsubst src/third_party/miniz/%.c,$(BUILD)/miniz_%.o,$(MINIZ_SRC))
TEST_CORE_OBJ := $(patsubst src/%.cpp,$(BUILD)/%.test.o,$(CORE_SRC))

GEN := build/gen/data.rc build/gen/data_ids.h

.PHONY: all app dist test tests data clean

all: app

app: $(DIST)/Isnad.exe

data:
	python3 tools/pack_data.py

$(GEN): tools/pack_data.py data/books.json data/books/001.json data/books/002.json data/books/003.json data/books/004.json data/books/005.json data/books/006.json data/books/007.json data/books/008.json data/books/009.json
	python3 tools/pack_data.py

$(BUILD)/%.o: src/%.cpp src/*.h | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/%.test.o: src/%.cpp src/*.h | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/miniz_%.o: src/third_party/miniz/%.c src/third_party/miniz/*.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/app.res: src/app.rc src/app.manifest src/resource.h $(GEN) \
		src/assets/app.ico \
		build/gen/meta.json.z build/gen/section_001_001.json.z \
		build/gen/section_009_029.json.z \
		build/gen/search_0.json.z build/gen/search_1.json.z | $(BUILD)
	$(RC) -I src -I build/gen -i src/app.rc -O coff -o $@

$(BUILD):
	mkdir -p $(BUILD)

$(DIST)/Isnad.exe: $(CORE_OBJ) $(MINIZ_OBJ) $(APP_OBJ) $(BUILD)/app.res
	mkdir -p $(DIST)
	$(CXX) $(LDFLAGS) -o $@ $(CORE_OBJ) $(MINIZ_OBJ) $(APP_OBJ) \
		$(BUILD)/app.res $(LDLIBS)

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
