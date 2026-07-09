CXX ?= g++
CXXFLAGS ?= -std=c++17 -O3 -Wall -Wextra -pedantic
CPPFLAGS ?= -Iposition -Isearch -Iprofile
TARGET := cpp_search
SOURCES := main.cpp \
	position/position.cpp position/position_io.cpp position/position_movegen.cpp \
	position/position_attack.cpp position/position_rules.cpp \
	search/move_ordering.cpp search/search.cpp search/search_quiescence.cpp \
	search/search_stability.cpp search/search_tt.cpp search/search_ordering.cpp \
	profile/profile.cpp profile/profile_output.cpp

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SOURCES)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -o $@ $(SOURCES)

clean:
	rm -f $(TARGET) $(TARGET).exe
