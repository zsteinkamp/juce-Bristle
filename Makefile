PLUGIN         := Bristle
USER_PLUGINS   := $(HOME)/Library/Audio/Plug-Ins
SYSTEM_PLUGINS := /Library/Audio/Plug-Ins
INSTALLED      := VST3/$(PLUGIN).vst3 Components/$(PLUGIN).component
PKG_IDS        := us.steinkamp.Bristle.vst3 us.steinkamp.Bristle.au
BUILT          := build/$(PLUGIN)_artefacts/Release

.PHONY: build install clean

build:
	cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
	cmake --build build --config Release --parallel

install: build
	codesign --verify --strict $(BUILT)/VST3/$(PLUGIN).vst3 $(BUILT)/AU/$(PLUGIN).component
	mkdir -p $(USER_PLUGINS)/VST3 $(USER_PLUGINS)/Components
	rsync -a --delete $(BUILT)/VST3/$(PLUGIN).vst3 $(USER_PLUGINS)/VST3/
	rsync -a --delete $(BUILT)/AU/$(PLUGIN).component $(USER_PLUGINS)/Components/
	-@killall -9 AudioComponentRegistrar 2>/dev/null

# Remove installed plug-ins from the user folder (manual copies) and the
# system folder (.pkg installer), and forget the installer receipts.
# Only asks for sudo when there is something system-wide to remove.
clean:
	rm -rf $(addprefix $(USER_PLUGINS)/,$(INSTALLED))
	@for f in $(addprefix $(SYSTEM_PLUGINS)/,$(INSTALLED)); do \
	  if [ -e "$$f" ]; then echo "sudo rm -rf $$f"; sudo rm -rf "$$f"; fi; \
	done
	@for id in $(PKG_IDS); do \
	  if pkgutil --pkg-info $$id >/dev/null 2>&1; then echo "sudo pkgutil --forget $$id"; sudo pkgutil --forget $$id >/dev/null; fi; \
	done
	-@killall -9 AudioComponentRegistrar 2>/dev/null
