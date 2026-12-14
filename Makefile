# Simple C++17 build with required MOSEK linking (C API)

CXX ?= g++

# Build mode: release | debug
BUILD ?= release

BIN_DIR := build/bin
BINARIES := $(BIN_DIR)/main $(BIN_DIR)/ub_improve

# Source layout
SRC_DIRS := src
ALL_SRCS := $(shell find $(SRC_DIRS) -name '*.cpp')
ENTRY_SRCS := src/main.cpp src/ub_improve.cpp
COMMON_SRCS := $(filter-out $(ENTRY_SRCS),$(ALL_SRCS)) tests/graph_reduction_tests.cpp
MAIN_OBJDIR := build/obj/main
UB_IMPROVE_OBJDIR := build/obj/ub_improve
MAIN_SRCS := $(COMMON_SRCS) src/main.cpp
MAIN_OBJS := $(patsubst %.cpp,$(MAIN_OBJDIR)/%.o,$(MAIN_SRCS))
UB_IMPROVE_SRCS := $(COMMON_SRCS) src/ub_improve.cpp
UB_IMPROVE_OBJS := $(patsubst %.cpp,$(UB_IMPROVE_OBJDIR)/%.o,$(UB_IMPROVE_SRCS))
MAIN_DEPS := $(MAIN_OBJS:.o=.d)
UB_IMPROVE_DEPS := $(UB_IMPROVE_OBJS:.o=.d)
DEPS := $(MAIN_DEPS) $(UB_IMPROVE_DEPS)

# Base flags
CXXFLAGS += -std=c++17 -MMD -MP -Wall -Wextra -Iinclude
CXXFLAGS += -Wno-unused-parameter -Wno-unused-variable -Wno-unused-but-set-variable -Wno-sign-compare -Wno-reorder
UB_IMPROVE_CXXFLAGS = $(CXXFLAGS) -DCONSOLE_OUTPUT_OVERRIDE=true
LDFLAGS  :=
LDLIBS   :=

ifeq ($(BUILD),debug)
  CXXFLAGS += -O0 -g
else
  CXXFLAGS += -O3
endif

# ---- Required MOSEK support ----
# Your header is in:
#   /opt/mosek/11.1/tools/platform/linux64x86/h/mosek.h
# So MOSEKDIR should be:
#   /opt/mosek/11.1/tools/platform/linux64x86
MOSEKDIR  ?= /opt/mosek/11.1/tools/platform/linux64x86

CXXFLAGS += -I$(MOSEKDIR)/h
LDFLAGS  += -L$(MOSEKDIR)/bin -Wl,-rpath,$(MOSEKDIR)/bin
LDLIBS   += -lmosek64 -lpthread -ldl

all: main

main: $(BIN_DIR)/main

ub_improve: $(BIN_DIR)/ub_improve

$(BIN_DIR)/main: $(MAIN_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BIN_DIR)/ub_improve: $(UB_IMPROVE_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(MAIN_OBJDIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

$(UB_IMPROVE_OBJDIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(UB_IMPROVE_CXXFLAGS) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

run: main
	./$(BIN_DIR)/main

clean:
ifeq ($(OS),Windows_NT)
	del /Q $(subst /,\,$(MAIN_OBJS) $(UB_IMPROVE_OBJS) $(BINARIES) $(DEPS) main ub_improve) 2>NUL || exit 0
else
	rm -rf $(MAIN_OBJDIR) $(UB_IMPROVE_OBJDIR) $(BIN_DIR) main ub_improve bin
endif

-include $(DEPS)

.PHONY: all main ub_improve run clean
