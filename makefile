# ========================================================================================================
# Version
# ========================================================================================================
# Uses a.b.c.d versioning style using this sequence:
#      a - major       - always 1
#      b - minor       - always 4
#      c - protocol    - CoD2x breaking change that affects both client and server
#      d - patch       - CoD2x non-breaking change to client or server that is backward compatible
# Sequence:
#      1.3
#      1.4.1.1         - first release
#      1.4.1.2         - patch to client or server, backward compatible
#      1.4.1.3-test.1  - test version
#      1.4.1.3-test.2
#      1.4.1.3
#      1.4.2.1         - new protocol, breaking change, old client can not connect new server
#      1.4.2.2
#      ...

# CoD2 version, increased from 1.3 to 1.4
VERSION_MAJOR = 1
VERSION_MINOR = 4

# CoD2x protocol version
# Should be increased only if the changed functionalities that affect both server and client
# Newer client can connect older server
# Older client can not connect newer server
VERSION_PROTOCOL = 7

# CoD2x patch version
# Should be increased when new version is released and the changes are backward compatible
VERSION_PATCH = 1

# CoD2x test version (e.g. -test.1)
VERSION_TEST = -test.3
VERSION_IS_TEST = 1

# Full version string
# Example "1.4.1.1"  or  "1.4.1.1-test.1"
VERSION = $(VERSION_MAJOR).$(VERSION_MINOR).$(VERSION_PROTOCOL).$(VERSION_PATCH)$(VERSION_TEST)
VERSION_COMMA = $(VERSION_MAJOR),$(VERSION_MINOR),$(VERSION_PROTOCOL),$(VERSION_PATCH)

# Print the current version string (CI verifies the release tag matches this). No build.
.PHONY: print-version
print-version:
	@echo $(VERSION)


# The Windows recipes are cmd commands (del, move, >nul, \ in paths). Run from Git Bash, make would use its sh:
# the build would go to "buildwin-Debug" and ">nul" would create a file "nul" in the repo.
ifeq ($(OS),Windows_NT)
SHELL := cmd.exe
endif


# ========================================================================================================
# Directories and Files
# ========================================================================================================
DEBUG ?= 1

ifeq ($(DEBUG),1)
	BUILD_TYPE = Debug
else
	BUILD_TYPE = Release
endif

CMAKE = cmake

# Windows settings
WIN_BUILD_DIR = build/win-$(BUILD_TYPE)
WIN_GAME_DIR  = bin\windows
WIN_GENERATOR = "Ninja"
WIN_TARGET    = mss32

# Linux settings
LINUX_BUILD_DIR = build/linux-$(BUILD_TYPE)
LINUX_GAME_DIR  = bin/linux
LINUX_GENERATOR = "Ninja"
LINUX_TARGET    = linux



# ========================================================================================================
# Clean all
# ========================================================================================================
.PHONY: clean

clean: clean_win clean_linux



# =========================================
# Windows targets
# =========================================
.PHONY: rebuild_win build_win build_win_test configure_win clean_win

rebuild_win: clean_win build_win

# Crash-handler self-test build: same as build_win but with the EXCEPTION_TEST capability compiled in.
# Run the client with "+set exception_test <mode>" to trigger a scenario (see src/mss32/exception.cpp
# and tools/test/run_crash_tests.ps1).
build_win_test: WIN_EXTRA_CMAKE = -DEXCEPTION_TEST=ON
build_win_test: build_win

configure_win:
	@echo ">> Configuring Windows $(BUILD_TYPE) build...";
	$(CMAKE) -S . -B $(WIN_BUILD_DIR) -G $(WIN_GENERATOR) -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) $(WIN_EXTRA_CMAKE)

# The MinGW assembler (binutils 2.43.1) randomly rejects valid input ("unknown pseudo-op: `.ascii'")
# when many instances run at once. A failed build is retried, ninja rebuilds only the failed objects.
WIN_BUILD_CMD = $(CMAKE) --build $(WIN_BUILD_DIR) --target $(WIN_TARGET) --parallel
WIN_BUILD_RETRY = $(WIN_BUILD_CMD) || $(WIN_BUILD_CMD) || $(WIN_BUILD_CMD)

build_win: prebuild configure_win
	$(WIN_BUILD_RETRY)
ifeq ($(BUILD_TYPE),Release)
	@echo Re-building with accurate mss32 symbols...
	$(WIN_BUILD_RETRY)
	@rem The symbols embedded by a build are the ones of the build before it. When the first build started
	@rem from an old symbols header, the second one can still move functions, so a third one is needed to
	@rem embed the symbols of the final layout. It does nothing when the symbols did not change.
	$(WIN_BUILD_RETRY)
endif

	@echo Renaming mss32.build.dll to mss32.dll + deleting old versions...
	@del /Q "$(WIN_GAME_DIR)\mss32.dll*" >nul 2>&1
	@del /Q "$(WIN_GAME_DIR)\mss32_hotreload_*.dll" >nul 2>&1
	@cmd /Q /C "cd "$(WIN_GAME_DIR)" && for /L %i in (1,1,10) do if not exist mss32.dll.%i.old (ren mss32.dll mss32.dll.%i.old >nul 2>&1 & goto :done) & :done"
	@move /Y "$(WIN_GAME_DIR)\mss32.build.dll" "$(WIN_GAME_DIR)\mss32.dll" >nul 2>&1
	@echo Done.
	@echo.

clean_win:
ifeq ($(OS),Windows_NT)
	@if exist "build/win-Release" rmdir /S /Q "build/win-Release"
	@if exist "build/win-Debug" rmdir /S /Q "build/win-Debug"
else
	@rm -rf build/win-Release build/win-Debug
endif


# =========================================
# Linux targets
# =========================================
.PHONY: rebuild_linux build_linux build_linux_test configure_linux clean_linux

rebuild_linux: clean build_linux

# Crash-handler self-test build: same as build_linux but with the EXCEPTION_TEST capability compiled in.
# Run the server with "COD2X_EXCEPTION_TEST=<mode>" to trigger a scenario (see src/linux/exception.cpp and
# tools/test/run_crash_tests_linux.sh).
build_linux_test: LINUX_EXTRA_CMAKE = -DEXCEPTION_TEST=ON
build_linux_test: build_linux

configure_linux:
	@echo ">> Configuring Linux $(BUILD_TYPE) build...";
	$(CMAKE) -S . -B $(LINUX_BUILD_DIR) -G $(LINUX_GENERATOR) -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) $(LINUX_EXTRA_CMAKE)

build_linux: prebuild configure_linux
	@echo ">> Building Linux $(BUILD_TYPE)...";
	$(CMAKE) --build $(LINUX_BUILD_DIR) --target $(LINUX_TARGET) --parallel
ifeq ($(BUILD_TYPE),Release)
	@echo Re-building with accurate libCoD2x symbols...
	$(CMAKE) --build $(LINUX_BUILD_DIR) --target $(LINUX_TARGET) --parallel
	@# Third build: embeds the symbols of the final layout when the second build still moved functions
	@# (see build_win), does nothing when the symbols did not change
	$(CMAKE) --build $(LINUX_BUILD_DIR) --target $(LINUX_TARGET) --parallel
endif

clean_linux:
ifeq ($(OS),Windows_NT)
	@if exist "build/linux-Release" rmdir /S /Q "build/linux-Release"
	@if exist "build/linux-Debug" rmdir /S /Q "build/linux-Debug"
else
	@rm -rf build/linux-Release build/linux-Debug
endif




# ========================================================================================================
# Prebuild
# ========================================================================================================
.PHONY: prebuild

prebuild: src/shared/version.h src/mss32/version.rc
	@echo "Current working directory: $(CURDIR)"


ifeq ($(OS),Windows_NT)
    ECHO_QUOTE =
    ECHO_QUOTE_ESCAPED = "
else
    ECHO_QUOTE = "
	ECHO_QUOTE_ESCAPED = \"
endif

# Rule to generate version.h every time the makefile changes
VERSION_H = src/shared/version.h
src/shared/version.h: makefile
	@echo Generating version.h...

# The redirect goes first: cmd's echo would write the whitespace before a trailing '>' into the file
	@>$(VERSION_H)  echo $(ECHO_QUOTE)#define APP_VERSION_MAJOR $(VERSION_MAJOR)$(ECHO_QUOTE)
	@>>$(VERSION_H) echo $(ECHO_QUOTE)#define APP_VERSION_MINOR $(VERSION_MINOR)$(ECHO_QUOTE)
	@>>$(VERSION_H) echo $(ECHO_QUOTE)#define APP_VERSION_PROTOCOL $(VERSION_PROTOCOL)$(ECHO_QUOTE)
	@>>$(VERSION_H) echo $(ECHO_QUOTE)#define APP_VERSION_PATCH $(VERSION_PATCH)$(ECHO_QUOTE)
	@>>$(VERSION_H) echo $(ECHO_QUOTE)#define APP_VERSION_IS_TEST $(VERSION_IS_TEST)$(ECHO_QUOTE)
	@>>$(VERSION_H) echo $(ECHO_QUOTE)#define APP_VERSION $(ECHO_QUOTE_ESCAPED)$(VERSION)$(ECHO_QUOTE_ESCAPED)$(ECHO_QUOTE)

	@echo $(VERSION) writed to $(VERSION_H)
	@echo   Done.

ifeq ($(OS),Windows_NT)
# Generate version.rc file if makefile has changed
VERSION_RC = src/mss32/version.rc
src/mss32/version.rc: makefile
	@echo Generating version.rc...

	@>$(VERSION_RC)  echo 1 VERSIONINFO
	@>>$(VERSION_RC) echo FILEVERSION $(VERSION_COMMA)
	@>>$(VERSION_RC) echo PRODUCTVERSION $(VERSION_COMMA)
	@>>$(VERSION_RC) echo BEGIN
	@>>$(VERSION_RC) echo     BLOCK "StringFileInfo"
	@>>$(VERSION_RC) echo     BEGIN
	@>>$(VERSION_RC) echo         BLOCK "040904b0"
	@>>$(VERSION_RC) echo         BEGIN
	@>>$(VERSION_RC) echo             VALUE "ProductName", "CoD2x"
	@>>$(VERSION_RC) echo             VALUE "ProductVersion", "$(VERSION)"
	@>>$(VERSION_RC) echo         END
	@>>$(VERSION_RC) echo     END
	@>>$(VERSION_RC) echo     BLOCK "VarFileInfo"
	@>>$(VERSION_RC) echo     BEGIN
	@>>$(VERSION_RC) echo         VALUE "Translation", 0x0409, 1200
	@>>$(VERSION_RC) echo     END
	@>>$(VERSION_RC) echo END

	@echo   Done.
	@echo.
endif


# ========================================================================================================
# Create .cpp and .h template
# ========================================================================================================
# Depend on the files to not overwrite existing files
template: $(DIR)/$(CLASSNAME).h $(DIR)/$(CLASSNAME).cpp

$(DIR)/$(CLASSNAME).h $(DIR)/$(CLASSNAME).cpp: src/_template.h.in src/_template.cpp.in
	@powershell -Command "Get-Content src/_template.h.in | ForEach-Object { $$_ -replace '@CLASSNAME@','$(CLASSNAME)' }" > $(DIR)/$(CLASSNAME).h
	@powershell -Command "Get-Content src/_template.cpp.in | ForEach-Object { $$_ -replace '@CLASSNAME@','$(CLASSNAME)' }" > $(DIR)/$(CLASSNAME).cpp
	@echo Created $(DIR)/$(CLASSNAME).h and $(DIR)/$(CLASSNAME).cpp
	
	@code --reuse-window $(DIR)/$(CLASSNAME).cpp


# ========================================================================================================
# Ziping
# ========================================================================================================
# Release archives (CoD2x_<ver>_<os>.zip) are built by CI (.github/scripts/package.sh), not here.
# This section only builds the embedded IWD asset below.

ZIP_EXEC = 7za.exe


# ========================================================================================================
# Zip embedded IWD files
# ========================================================================================================
.PHONY: zip_iwd

# IWD number of the IWD in work, increase for each new IWD created. A released IWD is never zipped again: the build
# fails if its file changes (IWD_RELEASED_SHA256_<name> in CMakeLists.txt)
IWD_NUM ?= 02
# IWD series: iw_CoD2x_ (client assets) or localized_CoD2x_ (the language IWD: make zip_iwd IWD_PREFIX=localized_CoD2x_ IWD_NUM=01)
IWD_PREFIX ?= iw_CoD2x_

IWD_DIR = src/embedded/$(IWD_PREFIX)$(IWD_NUM)
IWD_FILE = $(IWD_PREFIX)$(IWD_NUM).iwd

zip_iwd:
	@echo Zipping files from $(IWD_DIR) into $(IWD_FILE) ...
	@cd $(IWD_DIR) && (if exist "..\$(IWD_FILE)" del "..\$(IWD_FILE)") && $(ZIP_EXEC) a -tzip "..\$(IWD_FILE)" *
	@echo Done: $(IWD_FILE)
