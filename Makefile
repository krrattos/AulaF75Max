# Native Linux OpenRGB 1.1 (API 5) plugin build.
CXX ?= c++
OPENRGB_SRC ?= ../openrgb
JSON_INC ?= ../json/single_include
MOC ?= /usr/lib/qt6/moc
PKG_CONFIG ?= pkg-config
PACKAGES = Qt6Core Qt6Gui Qt6Widgets hidapi-hidraw
PKG_CFLAGS = $(shell $(PKG_CONFIG) --cflags $(PACKAGES))
PKG_LIBS = $(shell $(PKG_CONFIG) --libs $(PACKAGES))
INCLUDES = -I. -I"$(OPENRGB_SRC)" -I"$(OPENRGB_SRC)/RGBController" -I"$(JSON_INC)"
HEADERS = hid_transport.h protocol.h layout.h live_pacing.h filesystem.h

.PHONY: all check-deps test clean
all: AulaF75Max.so

check-deps:
	@test -f "$(OPENRGB_SRC)/OpenRGBPluginInterface.h" || { echo 'Set OPENRGB_SRC to the original OpenRGB 1.1 source tree.'; exit 1; }
	@test -f "$(JSON_INC)/nlohmann/json.hpp" || { echo 'Set JSON_INC to the nlohmann/json single_include directory.'; exit 1; }
	@test -x "$(MOC)" || { echo 'Qt6 moc missing: install qt6-base or supply MOC=/path/to/moc.'; exit 1; }
	@$(PKG_CONFIG) --atleast-version=0.14.0 hidapi-hidraw || { echo 'HIDAPI >= 0.14.0 is required.'; exit 1; }
	@$(PKG_CONFIG) --exists $(PACKAGES) || { echo 'Qt6 and hidapi-hidraw development dependencies required.'; exit 1; }

F75Max.moc: F75Max.cpp metadata.json $(HEADERS) | check-deps
	"$(MOC)" $(INCLUDES) $(filter -I% -D%,$(PKG_CFLAGS)) -DQT_NO_DEBUG F75Max.cpp -o $@

AulaF75Max.so: F75Max.cpp F75Max.moc $(HEADERS) | check-deps
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -O2 -fPIC -shared -pthread -DQT_NO_DEBUG $(INCLUDES) $(PKG_CFLAGS) F75Max.cpp -o $@ $(LDFLAGS) $(PKG_LIBS)

test: test_pacing test_protocol
	./test_pacing
	./test_protocol
	@echo 'Hardware-free pacing and packet tests passed.'

test_pacing: test_pacing.cpp live_pacing.h
	$(CXX) -std=c++17 -O2 -Wall -Wextra $< -o $@

test_protocol: test_protocol.cpp protocol.h layout.h
	$(CXX) -std=c++17 -O2 -Wall -Wextra $< -o $@

clean:
	rm -f AulaF75Max.so F75Max.moc test_pacing test_protocol
