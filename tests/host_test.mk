# Desktop tests for the engine port and rules layer (not part of the GBA build)
# Run from this folder: make -f host_test.mk && ./host_test [games] [level 0-2]
CXX ?= g++
SRC := host_test.cpp ../src/chess_rules.cpp $(wildcard ../src/microchess/*.cpp)
host_test: $(SRC) $(wildcard ../src/*.h ../src/microchess/*.h) host_test.mk
	$(CXX) -std=c++17 -O2 -Wall -Wno-unused-variable -I../src -I../src/microchess -o $@ $(SRC)
clean:
	rm -f host_test
