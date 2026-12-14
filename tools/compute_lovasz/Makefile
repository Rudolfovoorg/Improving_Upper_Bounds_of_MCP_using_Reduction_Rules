CXX ?= g++
CXXFLAGS ?= -O2 -std=c++17 -Wall -Wextra -pedantic

TARGET := mosek_comp_lovasz
SRC := mosek_comp_lovasz.cpp

MOSEK_PLATFORM ?= linux64x86
MOSEK_HOME ?= $(if $(MSKHOME),$(MSKHOME),/opt/mosek/11.1)

ifneq ($(wildcard $(MOSEK_HOME)/h/mosek.h),)
DEFAULT_MOSEK_INCLUDE := $(MOSEK_HOME)/h
DEFAULT_MOSEK_LIBDIR := $(MOSEK_HOME)/bin
else
DEFAULT_MOSEK_INCLUDE := $(MOSEK_HOME)/tools/platform/$(MOSEK_PLATFORM)/h
DEFAULT_MOSEK_LIBDIR := $(MOSEK_HOME)/tools/platform/$(MOSEK_PLATFORM)/bin
endif

MOSEK_INCLUDE ?= $(DEFAULT_MOSEK_INCLUDE)
MOSEK_LIBDIR ?= $(DEFAULT_MOSEK_LIBDIR)

CPPFLAGS += -I$(MOSEK_INCLUDE)
LDFLAGS += -L$(MOSEK_LIBDIR) -Wl,-rpath,$(MOSEK_LIBDIR)
LDLIBS += -lmosek64

.PHONY: all clean check-mosek

all: $(TARGET)

check-mosek:
	@test -f "$(MOSEK_INCLUDE)/mosek.h" || { echo "Could not find mosek.h in $(MOSEK_INCLUDE). Set MOSEK_HOME, MSKHOME, or MOSEK_INCLUDE."; exit 1; }
	@test -f "$(MOSEK_LIBDIR)/libmosek64.so" || { echo "Could not find libmosek64.so in $(MOSEK_LIBDIR). Set MOSEK_HOME, MSKHOME, or MOSEK_LIBDIR."; exit 1; }

$(TARGET): $(SRC) | check-mosek
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@ $(LDFLAGS) $(LDLIBS)

clean:
	$(RM) $(TARGET)
