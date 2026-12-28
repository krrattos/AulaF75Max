CXX ?= c++
PKG_CONFIG ?= pkg-config
.PHONY: all test clean
all: benchmark

benchmark: benchmark.cpp hid_transport.h protocol.h live_pacing.h layout.h
	@$(PKG_CONFIG) --atleast-version=0.14.0 hidapi-hidraw || { echo 'HIDAPI >= 0.14 (hidapi-hidraw) required.'; exit 1; }
	$(CXX) -std=c++17 -O2 -Wall -Wextra -pthread $(shell $(PKG_CONFIG) --cflags hidapi-hidraw) benchmark.cpp -o $@ $(shell $(PKG_CONFIG) --libs hidapi-hidraw)

test: test_pacing test_protocol test_ack
	./test_pacing
	./test_protocol
	./test_ack
	@echo 'Hardware-free tests passed.'

test_pacing: test_pacing.cpp live_pacing.h
	$(CXX) -std=c++17 -O2 -Wall -Wextra $< -o $@
test_protocol: test_protocol.cpp protocol.h layout.h
	$(CXX) -std=c++17 -O2 -Wall -Wextra $< -o $@

test_ack: test_ack.cpp hid_transport.h protocol.h live_pacing.h layout.h
	$(CXX) -std=c++17 -O2 -Wall -Wextra -pthread $< -o $@ $(shell $(PKG_CONFIG) --libs hidapi-hidraw)

clean:
	rm -f benchmark test_pacing test_protocol test_ack
