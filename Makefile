CXX=g++
CXXFLAGS=-O2 -std=c++17 -Wall

all: sender receiver

sender: sender.cpp
	$(CXX) $(CXXFLAGS) sender.cpp -o sender

receiver: receiver.cpp
	$(CXX) $(CXXFLAGS) receiver.cpp -o receiver

clean:
	rm -f sender receiver
