THIS_MAKEFILE := $(lastword $(MAKEFILE_LIST))
ROOT_DIR      := $(patsubst %/,%,$(dir $(abspath $(THIS_MAKEFILE))))

CXX      ?= g++
CXXFLAGS := -std=c++23 -Wall -Wextra -Wpedantic -O2
CPPFLAGS := -I$(ROOT_DIR)/include -MMD -MP
LDFLAGS  :=
LDLIBS   :=

rwildcard = $(foreach d,$(wildcard $(1:=/*)),$(call rwildcard,$d,$2) $(filter $(subst *,%,$2),$d))

ifeq ($(OS),Windows_NT)
	EXE       := .exe
	FIX_PATH  = $(subst /,\,$1)
	MKDIR     = if not exist "$(call FIX_PATH,$1)" mkdir "$(call FIX_PATH,$1)"
	RMDIR     = if exist "$(call FIX_PATH,$1)" rmdir /s /q "$(call FIX_PATH,$1)"
	RUN_CMD   = cd /d "$(call FIX_PATH,$(ROOT_DIR))" && "$(call FIX_PATH,$(TARGET))"
else
	EXE       :=
	MKDIR     = mkdir -p "$1"
	RMDIR     = rm -rf "$1"
	RUN_CMD   = cd "$(ROOT_DIR)" && "$(TARGET)"
endif

SRC_DIR   := $(ROOT_DIR)/src
BUILD_DIR := $(ROOT_DIR)/build
OBJ_DIR   := $(BUILD_DIR)/obj
DEP_DIR   := $(BUILD_DIR)/deps
BIN_DIR   := $(ROOT_DIR)/bin
TARGET    := $(BIN_DIR)/storage-engine$(EXE)

SOURCES := $(sort $(call rwildcard,$(SRC_DIR),*.cpp))
OBJECTS := $(patsubst $(SRC_DIR)/%.cpp,$(OBJ_DIR)/%.o,$(SOURCES))
DEPENDS := $(patsubst $(SRC_DIR)/%.cpp,$(DEP_DIR)/%.d,$(SOURCES))

.DEFAULT_GOAL := all
.PHONY: all clean rebuild run debug info test tests

all: $(TARGET)

$(TARGET): $(OBJECTS)
	@$(call MKDIR,$(dir $@))
	$(CXX) $(LDFLAGS) $^ -o "$@" $(LDLIBS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp $(THIS_MAKEFILE)
	@$(call MKDIR,$(dir $@))
	@$(call MKDIR,$(dir $(patsubst $(SRC_DIR)/%.cpp,$(DEP_DIR)/%.d,$<)))
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c "$<" -o "$@" -MF "$(patsubst $(SRC_DIR)/%.cpp,$(DEP_DIR)/%.d,$<)"

run: all
	@$(RUN_CMD)

test tests:
	@./test.sh

debug: CXXFLAGS := -std=c++23 -Wall -Wextra -Wpedantic -g -O0
debug: rebuild

clean:
	@$(call RMDIR,$(BUILD_DIR))
	@$(call RMDIR,$(BIN_DIR))

rebuild: clean all

info:
	@echo OS      = $(OS)
	@echo TARGET  = $(TARGET)
	@echo OBJ_DIR = $(OBJ_DIR)
	@echo DEP_DIR = $(DEP_DIR)
	@echo SOURCES = $(SOURCES)

-include $(DEPENDS)