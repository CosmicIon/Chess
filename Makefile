# Cross-platform Makefile for ChessCPP (Windows cmd/MinGW and Linux/macOS)
CXX      := g++
BUILD    ?= release

BASE_FLAGS := -std=c++17 -Wall -Wextra -pedantic -MMD -MP
ifeq ($(BUILD),debug)
    CXXFLAGS := $(BASE_FLAGS) -O0 -g
else
    CXXFLAGS := $(BASE_FLAGS) -O2
endif

SRC_DIR   := src
INC_DIR   := include
TEST_DIR  := tests
BUILD_DIR := build

CORE_SRCS := $(filter-out $(SRC_DIR)/main.cpp $(SRC_DIR)/wasm_api.cpp, $(wildcard $(SRC_DIR)/*.cpp))
CORE_OBJS := $(patsubst $(SRC_DIR)/%.cpp, $(BUILD_DIR)/%.o, $(CORE_SRCS))
MAIN_OBJ  := $(BUILD_DIR)/main.o
TEST_OBJ  := $(BUILD_DIR)/test_main.o
DEPS      := $(CORE_OBJS:.o=.d) $(MAIN_OBJ:.o=.d) $(TEST_OBJ:.o=.d)

ifeq ($(OS),Windows_NT)
    EXE_EXT := .exe
    RUN_PREFIX :=
    MKDIR_BUILD = if not exist $(BUILD_DIR) mkdir $(BUILD_DIR)
    RM_BUILD = if exist $(BUILD_DIR) rmdir /s /q $(BUILD_DIR)
    RM_BIN = if exist $(TARGET) del /q $(TARGET) & if exist $(TEST_TARGET) del /q $(TEST_TARGET)
else
    EXE_EXT :=
    RUN_PREFIX := ./
    MKDIR_BUILD = mkdir -p $(BUILD_DIR)
    RM_BUILD = rm -rf $(BUILD_DIR)
    RM_BIN = rm -f $(TARGET) $(TEST_TARGET)
endif

TARGET      := chess$(EXE_EXT)
TEST_TARGET := chess_tests$(EXE_EXT)

all: $(TARGET)

$(TARGET): $(CORE_OBJS) $(MAIN_OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $^

$(TEST_TARGET): $(CORE_OBJS) $(TEST_OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $^

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -I$(INC_DIR) -c $< -o $@

$(BUILD_DIR)/test_main.o: $(TEST_DIR)/test_main.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -I$(INC_DIR) -c $< -o $@

$(BUILD_DIR):
	@$(MKDIR_BUILD)

test: $(TEST_TARGET)
	$(RUN_PREFIX)$(TEST_TARGET)

perft: $(TARGET)
	$(RUN_PREFIX)$(TARGET) --perft 4

clean:
	@$(RM_BUILD)
	@$(RM_BIN)

-include $(DEPS)

.PHONY: all test perft clean
