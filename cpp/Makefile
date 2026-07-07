CXX ?= g++
CXXFLAGS ?= -std=c++17 -O3 -Wall -Wextra -pedantic
TARGET := cpp_search
SOURCES := main.cpp position.cpp position_io.cpp position_movegen.cpp position_attack.cpp position_rules.cpp move_ordering.cpp search.cpp search_tt.cpp search_ordering.cpp profile.cpp profile_output.cpp

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SOURCES)
	$(CXX) $(CXXFLAGS) -o $@ $(SOURCES)

clean:
	rm -f $(TARGET) $(TARGET).exe
