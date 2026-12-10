# Desktop engine matches (not part of the GBA build)
# Run from this folder: make -f ai_match.mk && ./ai_match <games> <player A> <player B>
CXX ?= g++
CC ?= gcc
SRC := ai_match.cpp ../src/chess_rules.cpp ../src/ai_engine.cpp $(wildcard ../src/microchess/*.cpp)
INC := -I../src -I../src/microchess -I../src/mcumax
ai_match: $(SRC) mcu-max.o $(wildcard ../src/*.h ../src/microchess/*.h ../src/mcumax/*.h) ai_match.mk
	$(CXX) -std=c++17 -O2 -Wall -Wno-unused-variable $(INC) -o $@ $(SRC) mcu-max.o
mcu-max.o: ../src/mcumax/mcu-max.bn_iwram.c ../src/mcumax/mcu-max.h
	$(CC) -std=c99 -O2 -Wall $(INC) -x c -c $< -o $@
clean:
	rm -f ai_match mcu-max.o
