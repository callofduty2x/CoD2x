cmake_minimum_required(VERSION 3.10)

#set(CMAKE_USE_RELATIVE_PATHS ON)

project(CoD2x LANGUAGES C CXX)

# symbols_mss32.h / symbols_libcod2x.h are generated build outputs (not committed). Regenerate them from
# the linked binary (Release, two-pass). GENERATE_SYMBOLS=OFF skips it (e.g. to unblock CI while the
# toolchain is being sorted) - the build then ships with the placeholder (fewer resolved names, still works).
option(GENERATE_SYMBOLS "Regenerate symbols_*.h from the linked binary after linking (Release)" ON)

# Optimization of the C / C++ code of CoD2x (the flags are added after -O0, the last -O wins).
# Release: optimized for size, but every function stays one real function, so a crash report shows the same call stack
# as without optimization and the names of symbols_mss32.h match:
#   -fno-omit-frame-pointer             ebp chain for the stack walk of the crash handler
#   -fno-strict-aliasing                game memory is read through pointers of other types
#   -fno-inline                         a function is not merged into its caller (asm_call.h is, it asks for it)
#   -fno-optimize-sibling-calls         "return f();" stays a call, the caller stays on the stack
#   -fno-ipa-sra -fno-ipa-cp -fno-partial-inlining -fno-reorder-blocks-and-partition
#                                       no copies / parts of a function (name.isra, name.constprop, name.part, name.cold)
#   -fno-ipa-icf                        two functions with the same code are not merged into one
# Debug: -O0. OPTIMIZE overrides both: -DOPTIMIZE=-O0, or "-DOPTIMIZE=-O2 -fno-omit-frame-pointer -fno-strict-aliasing"
set(OPTIMIZE "" CACHE STRING "Optimization flags of the C / C++ code, empty = default of the build type")
if (OPTIMIZE)
  separate_arguments(OPTIMIZE_FLAGS UNIX_COMMAND "${OPTIMIZE}")
elseif (CMAKE_BUILD_TYPE STREQUAL "Release")
  set(OPTIMIZE_FLAGS -Os -fno-omit-frame-pointer -fno-strict-aliasing -fno-inline -fno-optimize-sibling-calls
      -fno-ipa-sra -fno-ipa-cp -fno-partial-inlining -fno-reorder-blocks-and-partition -fno-ipa-icf)
else()
  set(OPTIMIZE_FLAGS "")
endif()

# Write an empty placeholder if the generated header is missing, so the first (pass-1) compile succeeds.
if (WIN32 AND NOT EXISTS "${CMAKE_SOURCE_DIR}/src/mss32/symbols_mss32.h")
  file(WRITE "${CMAKE_SOURCE_DIR}/src/mss32/symbols_mss32.h"
    "#ifndef SYMBOLS_MSS32_H\n#define SYMBOLS_MSS32_H\n#include <stdint.h>\nstruct Mss32Symbol { uint32_t rva; uint32_t len; const char* name; };\nstatic inline const Mss32Symbol* symbols_mss32_find(uint32_t) { return nullptr; }\n#endif\n")
endif()
if (UNIX AND NOT WIN32 AND NOT EXISTS "${CMAKE_SOURCE_DIR}/src/linux/symbols_libcod2x.h")
  file(WRITE "${CMAKE_SOURCE_DIR}/src/linux/symbols_libcod2x.h"
    "#ifndef SYMBOLS_LIBCOD2X_H\n#define SYMBOLS_LIBCOD2X_H\n#include <stdint.h>\nstruct LibCod2xSymbol { uint32_t rva; uint32_t len; const char* name; };\nstatic inline const LibCod2xSymbol* symbols_libcod2x_find(uint32_t) { return nullptr; }\n#endif\n")
endif()


# -----------------------------------
# Function that collects all files with given extensions from a base directory (recursively)
# -----------------------------------
function(find_files_by_extension OUT_LIST BASE_DIR)
  set(full_base "${CMAKE_SOURCE_DIR}/${BASE_DIR}")
  if (EXISTS "${full_base}")
    set(local "")
    foreach(ext IN LISTS ARGN)
      file(GLOB_RECURSE found "${full_base}/*.${ext}")
      foreach(f ${found})
        file(RELATIVE_PATH relf "${CMAKE_SOURCE_DIR}" "${f}")
        list(APPEND local "${relf}")
      endforeach()
    endforeach()
    set(${OUT_LIST} ${local} PARENT_SCOPE)
  else()
    message(WARNING "Directory not found: ${full_base}")
    set(${OUT_LIST} "" PARENT_SCOPE)
  endif()
endfunction()

# Shared sources (C/C++)
find_files_by_extension(SHARED_SRC "src/shared" c cpp)


# Define files to embed
# CoD2x IWD files - only the client has them, the server does not need them (iwd.cpp)
#
set(COD2X_IWDS
    iw_CoD2x_01
    iw_CoD2x_02
    # Languages: the .str files with all languages and the fonts (src/embedded/localized_CoD2x_01)
    localized_CoD2x_01
)

# Released IWDs - the ones that were in an official release - with the sha256 of the released file. A released file
# never changes, new content gets the next number:
#   - the build fails if a released file differs from its sha256 (tools/check_released_iwd.cmake)
#   - IWD_RELEASED_<name> tells iwd.cpp which files a test version writes under their release name
# When a version with an IWD in work is released officially: add its line here (certutil -hashfile <file> SHA256).
set(IWD_RELEASED_SHA256_iw_CoD2x_01 fcb20f972cea3ed57eb2479976626fbe34bc1a58cea2d626135e379b51c2fa16) # 1.4.5.1

set(EMBED_FILES "")
set(COD2X_IWDS_DEFINITIONS "")
foreach(IWD_NAME ${COD2X_IWDS})
    if(DEFINED IWD_RELEASED_SHA256_${IWD_NAME})
        list(APPEND COD2X_IWDS_DEFINITIONS IWD_RELEASED_${IWD_NAME}=1)
    else()
        list(APPEND COD2X_IWDS_DEFINITIONS IWD_RELEASED_${IWD_NAME}=0)
    endif()
    if(WIN32)
        list(APPEND EMBED_FILES ${CMAKE_SOURCE_DIR}/src/embedded/${IWD_NAME}.iwd)
    endif()
endforeach()
# Only for iwd.cpp: a change of the list does not rebuild everything
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/shared/iwd.cpp PROPERTIES COMPILE_DEFINITIONS "${COD2X_IWDS_DEFINITIONS}")

if(WIN32)
    # Demo player for the web browser, built in the repository CoD2-Web (src/embedded/cod2web.md)
    list(APPEND EMBED_FILES ${CMAKE_SOURCE_DIR}/src/embedded/cod2web.html.gz)
endif()

# Pick objcopy output format depending on platform
if(WIN32)
    set(OBJCOPY_FORMAT pe-i386)
else()
    set(OBJCOPY_FORMAT elf32-i386)
endif()

set(EMBED_OBJECTS "")

foreach(FILE ${EMBED_FILES})
    # Extract directory and filename
    get_filename_component(FILE_DIR ${FILE} DIRECTORY)
    get_filename_component(NAME ${FILE} NAME)

    # Replace '.' with '_' so symbol names are valid
    string(REPLACE "." "_" SYMBOL ${NAME})

    set(OUT_OBJ ${CMAKE_CURRENT_BINARY_DIR}/${NAME}.o)
    set_source_files_properties(${OUT_OBJ} PROPERTIES
        GENERATED TRUE
        EXTERNAL_OBJECT TRUE
    )
    # A released file must be the released one
    set(CHECK_RELEASED "")
    set(CHECK_RELEASED_SCRIPT "")
    get_filename_component(NAME_WE ${FILE} NAME_WE)
    if(DEFINED IWD_RELEASED_SHA256_${NAME_WE})
        set(CHECK_RELEASED_SCRIPT ${CMAKE_SOURCE_DIR}/tools/check_released_iwd.cmake)
        set(CHECK_RELEASED COMMAND ${CMAKE_COMMAND} -DFILE=${FILE} -DSHA256=${IWD_RELEASED_SHA256_${NAME_WE}} -P ${CHECK_RELEASED_SCRIPT})
    endif()

    add_custom_command(
        OUTPUT ${OUT_OBJ}
        ${CHECK_RELEASED}
        # Run objcopy with working directory set to FILE_DIR
        COMMAND ${CMAKE_COMMAND} -E chdir ${FILE_DIR}
            ${CMAKE_OBJCOPY}
                -I binary
                -O ${OBJCOPY_FORMAT}
                --binary-architecture i386
                ${NAME} ${OUT_OBJ}
        DEPENDS ${FILE} ${CHECK_RELEASED_SCRIPT}
        COMMENT "Embedding ${FILE}"
    )

    list(APPEND EMBED_OBJECTS ${OUT_OBJ})
endforeach()



# -----------------------------------
# Windows: mss32.dll (C/C++ + NASM + RC)
# -----------------------------------
if (WIN32)
  enable_language(ASM_NASM)
  enable_language(RC)

  find_files_by_extension(MSS32_CC  "src/mss32" c cpp asm rc def)

  add_library(mss32 SHARED
    ${MSS32_CC}
    ${SHARED_SRC}
    ${EMBED_OBJECTS}
  )

  target_compile_features(mss32 PRIVATE cxx_std_17)

  set_target_properties(mss32 PROPERTIES
    PREFIX ""
    OUTPUT_NAME "mss32.build"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/bin/windows"
  )

  target_include_directories(mss32 PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/shared"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/mss32"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/openssl_mingw/include/"
  )

  # Per-language compile options, with DEBUG=1 defined in Debug mode
  target_compile_options(mss32 PRIVATE
    $<$<OR:$<COMPILE_LANGUAGE:C>,$<COMPILE_LANGUAGE:CXX>>:
        -Wall -Wextra -Wno-unused-parameter -Wno-address-of-packed-member
        -g -m32 -msse -O0
        -pipe # pass assembly to the assembler in memory; temp .s files in %TEMP% got corrupted by antivirus scans during parallel builds
        -DCJSON_CDECL=__cdecl
        -DMG_TLS=MG_TLS_OPENSSL -DMG_ENABLE_POSIX_FS=0
        -fdiagnostics-color=always
        $<$<CONFIG:Debug>:-DDEBUG=1>
        # EXCEPTION_TEST=ON compiles in the crash-handler self test (triggered at runtime with
        # "+set exception_test <mode>"). Off for shipping builds. See src/mss32/exception.cpp.
        $<$<BOOL:${EXCEPTION_TEST}>:-DEXCEPTION_TEST=1>
    >
    $<$<COMPILE_LANGUAGE:ASM_NASM>:
        -f win32
    >
  )
  foreach(flag ${OPTIMIZE_FLAGS})
    target_compile_options(mss32 PRIVATE $<$<OR:$<COMPILE_LANGUAGE:C>,$<COMPILE_LANGUAGE:CXX>>:${flag}>)
  endforeach()

  target_link_libraries(mss32 PRIVATE
    kernel32 wininet dbghelp ole32 oleaut32 uuid gdi32 shlwapi
    "${CMAKE_SOURCE_DIR}/tools/openssl_mingw/lib/libssl.a"
    "${CMAKE_SOURCE_DIR}/tools/openssl_mingw/lib/libcrypto.a"
    ws2_32 crypt32
    -static-libgcc -static-libstdc++ -static pthread stdc++
  )

  

  # Generate symbols_mss32.h from the just-linked (pre-strip) DLL.
  # Only runs for Release builds; Debug builds skip this to avoid the two-pass requirement.
  # Must be listed BEFORE the strip command so the COFF symbol table is still intact.
  if (CMAKE_BUILD_TYPE STREQUAL "Release" AND GENERATE_SYMBOLS)
    # nm: the vendored toolchain when present (local), else nm from PATH (CI). Override with -DMSS32_NM=...
    if (NOT DEFINED MSS32_NM)
      if (EXISTS "${CMAKE_SOURCE_DIR}/tools/mingw/bin/nm.exe")
        set(MSS32_NM "${CMAKE_SOURCE_DIR}/tools/mingw/bin/nm.exe")
      else()
        set(MSS32_NM "nm")
      endif()
    endif()
    # PowerShell is the one interpreter present on every Windows build host (local cmd/mingw build
    # AND the CI runner); bash is not, and a stray C:\Windows\System32\bash.exe is the WSL launcher,
    # which can't take Windows paths. So Windows always uses the PowerShell generator (Linux uses bash).
    add_custom_command(TARGET mss32 POST_BUILD
      COMMAND powershell -ExecutionPolicy Bypass -File
          "${CMAKE_SOURCE_DIR}/src/other/generate_mss32_symbols_h.ps1"
          -DllPath "$<TARGET_FILE:mss32>"
          -OutHdr  "${CMAKE_SOURCE_DIR}/src/mss32/symbols_mss32.h"
          -NmExe   "${MSS32_NM}"
      COMMENT "Generating symbols_mss32.h"
      VERBATIM)
  endif()

  # Optional strip after link (for release packaging)
  if (CMAKE_BUILD_TYPE STREQUAL "Release")
    if (NOT CMAKE_STRIP)
      find_program(CMAKE_STRIP NAMES strip)
    endif()
    if (CMAKE_STRIP)
      add_custom_command(TARGET mss32 POST_BUILD
        COMMAND echo Stripping mss32.dll...
        COMMAND "${CMAKE_STRIP}" "$<TARGET_FILE:mss32>"
        COMMENT "Stripping mss32.dll"
        VERBATIM)
    else()
      message(WARNING "STRIP_MSS32=ON but 'strip' not found in PATH.")
    endif()
  endif()

endif()

# -----------------------------------
# Linux: linux.so
# -----------------------------------
if (UNIX AND NOT WIN32)

  find_files_by_extension(LNX_CC "src/linux" c cpp)

  add_library(linux SHARED
    ${LNX_CC}
    ${SHARED_SRC}
    ${EMBED_OBJECTS}
  )

  target_compile_features(linux PRIVATE cxx_std_17)

  message(STATUS "Found Linux source files: ${LNX_CC}")

  set_target_properties(linux PROPERTIES
    PREFIX ""
    OUTPUT_NAME "libCoD2x"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/bin/linux"
  )

  target_include_directories(linux PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/shared"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/linux"
  )

  target_compile_options(linux PRIVATE
    -Wall -Wextra -Wno-unused-parameter
    -g -m32 -msse -O0 -fPIC
    -DMG_TLS=MG_TLS_OPENSSL
    -fdiagnostics-color=always
    $<$<CONFIG:Debug>:-DDEBUG=1>
    # EXCEPTION_TEST=ON compiles in the crash-handler self test (triggered at runtime with the
    # COD2X_EXCEPTION_TEST env var). Off for shipping builds. See src/linux/exception.cpp.
    $<$<BOOL:${EXCEPTION_TEST}>:-DEXCEPTION_TEST=1>
  )
  # The same optimization flags as the Windows build (empty for Debug)
  target_compile_options(linux PRIVATE ${OPTIMIZE_FLAGS})

  set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -m32 -shared -static-libgcc -static-libstdc++")

  target_link_libraries(linux PRIVATE
    /usr/lib/i386-linux-gnu/libssl.a
    /usr/lib/i386-linux-gnu/libcrypto.a
    dl pthread
  )

  # Generate symbols_libcod2x.h from the just-linked .so so the crash handler can resolve our own
  # (static) functions. One-build-behind pattern, like symbols_mss32.h; Release only (two-pass build).
  if (CMAKE_BUILD_TYPE STREQUAL "Release" AND GENERATE_SYMBOLS)
    add_custom_command(TARGET linux POST_BUILD
      COMMAND bash "${CMAKE_SOURCE_DIR}/src/other/generate_libcod2x_symbols.sh"
              "$<TARGET_FILE:linux>" "${CMAKE_SOURCE_DIR}/src/linux/symbols_libcod2x.h" "nm"
      COMMENT "Generating symbols_libcod2x.h"
      VERBATIM)
  endif()

endif()