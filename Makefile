# Compiler to use for building C++ sources
CXX = g++

# Base compiler flags: C++17 standard and enable all common warnings
CXXFLAGS = -std=c++17 -Wall

# Platform-specific include and linker configuration for SFML
ifeq ($(shell uname), Darwin)
    # macOS: check whether Homebrew is installed in Apple Silicon's /opt/homebrew
    ifeq ($(shell test -d /opt/homebrew && echo yes), yes)
        CXXFLAGS += -I/opt/homebrew/include
        LDFLAGS = -L/opt/homebrew/lib -lsfml-graphics -lsfml-window -lsfml-system -lobjc
    else
        # macOS fallback: use Intel Homebrew / system local prefix
        CXXFLAGS += -I/usr/local/include
        LDFLAGS = -L/usr/local/lib -lsfml-graphics -lsfml-window -lsfml-system -lobjc
    endif
else
    # Non-macOS (e.g., Linux): use system headers and link SFML libraries directly
    CXXFLAGS += -I/usr/include
    LDFLAGS = -lsfml-graphics -lsfml-window -lsfml-system
endif

# Allow overriding SFML location via an explicit SFML_DIR environment/make variable
ifdef SFML_DIR
    CXXFLAGS += -I"$(SFML_DIR)/include"
    LDFLAGS := -L"$(SFML_DIR)/lib" $(LDFLAGS)
endif

# Output binary name and C++ source files to compile
TARGET = hospital_sim
SRCS = main.cpp visual.cpp

# Default target when you just type 'make'
all: $(TARGET)

# Compile and link source files into the target executable
$(TARGET): $(SRCS)
	$(CXX) $(CXXFLAGS) $(SRCS) -o $(TARGET) $(LDFLAGS)

# Aliases for running the program (builds first if needed)
run: $(TARGET)
	./$(TARGET)

start: $(TARGET)
	./$(TARGET)

# Clean up build artifacts
clean:
	rm -f $(TARGET)

# Declare non-file targets so Make does not confuse them with output files
.PHONY: all run start clean
