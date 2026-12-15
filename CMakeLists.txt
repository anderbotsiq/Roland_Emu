cmake_minimum_required(VERSION 3.16)
if(APPLE)
	# macOS: Big Sur and later, the first with Apple Silicon
	set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "the oldest macOS the build runs on")
endif()
project(scemu C CXX)
if(APPLE)
	enable_language(OBJC OBJCXX)
	# Darwin's own calls (flock, ...) beside the _POSIX_C_SOURCE the sources ask for; Apple's GL without its warnings
	add_compile_definitions(_DARWIN_C_SOURCE GL_SILENCE_DEPRECATION)
	# the plugins' bundles export their entries alone
	set(CMAKE_C_VISIBILITY_PRESET hidden)
	set(CMAKE_CXX_VISIBILITY_PRESET hidden)
	set(CMAKE_OBJC_VISIBILITY_PRESET hidden)
	set(CMAKE_OBJCXX_VISIBILITY_PRESET hidden)
	set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
	# what nothing reaches is left out of every binary (the plugins, the apps, the tools)
	add_link_options(-Wl,-dead_strip)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
# everything goes into the plugin, a shared object, as much as into the tools
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(SCEMU_BUILD_TOOLS "Build the command-line tools" ON)
option(SCEMU_EXTERNAL_EXEC_ALLOCATOR
	"Do not build sljit's executable-memory allocator; the integrator supplies one through scemu_config" OFF)
option(SCEMU_H8500_JIT "Build the H8/510 dynamic translator (the interpreter stays the fallback)" ON)
option(SCEMU_BUILD_PLUGIN "Build the CLAP plugin" ON)
# the XV-3080 as an LV2 for the Zynthian (docs/zynthian.md); of itself only on one
set(SCEMU_ON_ZYNTHIAN OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND EXISTS /zynthian/zynthian-ui)
	set(SCEMU_ON_ZYNTHIAN ON)
endif()
option(SCEMU_BUILD_LV2 "Build the XV-3080's LV2 plugin (Linux)" ${SCEMU_ON_ZYNTHIAN})
option(SCEMU_SP_ONE_SHOT_MUTE "Silence an S-7xx one-shot voice after its loop (not the measured chip)" ON)

# ---------------------------------------------------------------------------
# sljit, built from the submodule as a static library

add_library(sljit STATIC thirdparty/sljit/sljit_src/sljitLir.c)
target_include_directories(sljit PUBLIC thirdparty/sljit/sljit_src)
target_compile_definitions(sljit PUBLIC SLJIT_CONFIG_AUTO=1 SLJIT_DEBUG=0 SLJIT_VERBOSE=0)
if(SCEMU_EXTERNAL_EXEC_ALLOCATOR)
	target_compile_definitions(sljit PUBLIC SLJIT_EXECUTABLE_ALLOCATOR=0)
endif()
if(NOT MSVC)
	target_compile_options(sljit PRIVATE -w)
endif()

# ---------------------------------------------------------------------------
# the library

# what the library is built from: the CPU cores, the chips, the peripherals, the state stream, the JIT's memory
# and the MIDI queue; internal, reached through scemu
add_library(scemu_core STATIC
	src/cpu/h8500.c
	src/cpu/i80c196kb.c
	src/cpu/sh2.c
	src/cpu/sh7042.c
	src/cpu/sh7034.c
	src/cpu/sh7709.c
	src/cpu/sh2_jit.c
	src/dsp/xp.c
	src/dsp/xv.c
	src/dsp/xv_drc.c
	src/dsp/gp.c
	src/dsp/lsp.c
	src/dsp/mr.c
	src/dsp/meq.c
	src/dsp/mix.c
	src/dsp/sp.c
	src/dsp/tvf.c
	src/analog/analog.c
	src/analog/jv880_out.c
	src/analog/sc55_out.c
	src/analog/jd800_out.c
	src/analog/xv_out.c
	src/analog/jv1080_out.c
	src/analog/sc88_out.c
	src/analog/s770_out.c
	src/periph/uipc.c
	src/periph/sc88_hle.c
	src/periph/sc55_hle.c
	src/periph/usb_midi.c
	src/periph/i8251.c
	src/periph/lcd.c
	src/periph/glcd.c
	src/periph/flash.c
	src/periph/m66273.c
	src/periph/fdc37c78.c
	src/periph/i2c_eeprom.c
	src/periph/sed1335.c
	src/periph/t6963c.c
	src/periph/rf5c16.c
	src/periph/msx_mouse.c
	src/periph/rc100_hle.c
	src/periph/st7565.c
	src/periph/t6a04.c
	src/periph/esp53c9x.c
	src/periph/smartmedia.c
	src/periph/scsi.c
	src/periph/upd765.c
	src/periph/ee93c46.c
	src/periph/mb89352.c
	src/core/state.c
	src/core/midi_queue.c
	src/core/jit.c
	src/core/bus.c
	src/core/relay.c
)
if(SCEMU_H8500_JIT)
	target_sources(scemu_core PRIVATE src/cpu/h8500_jit.c)
	target_compile_definitions(scemu_core PUBLIC SCEMU_H8500_JIT=1)
endif()
target_compile_definitions(scemu_core PRIVATE SCEMU_SP_ONE_SHOT_MUTE=$<BOOL:${SCEMU_SP_ONE_SHOT_MUTE}>)
target_include_directories(scemu_core PUBLIC src)
target_link_libraries(scemu_core PRIVATE sljit)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
	# core/relay.c's helper thread
	find_package(Threads REQUIRED)
	target_link_libraries(scemu_core PUBLIC Threads::Threads)
endif()
if(NOT MSVC)
	target_link_libraries(scemu_core PUBLIC m)
	target_compile_options(scemu_core PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function)
endif()

# PUGL, from the submodule: the plugin's and scgui's windows, drawn with OpenGL
find_package(OpenGL QUIET)
if(WIN32)
	set(PUGL_PLATFORM thirdparty/pugl/src/win.c thirdparty/pugl/src/win_gl.c)
	set(PUGL_LIBS gdi32 user32 shlwapi dwmapi)
	set(PUGL_FOUND ${OpenGL_FOUND})
elseif(APPLE)
	# Cocoa, and NSOpenGL's legacy (2.1) context
	set(PUGL_PLATFORM thirdparty/pugl/src/mac.m thirdparty/pugl/src/mac_gl.m)
	set(PUGL_LIBS "-framework Cocoa" "-framework CoreVideo" "-framework QuartzCore" "-framework IOKit" "-framework OpenGL")
	set(PUGL_FOUND ${OpenGL_FOUND})
else()
	find_package(X11 QUIET)
	set(PUGL_PLATFORM thirdparty/pugl/src/x11.c thirdparty/pugl/src/x11_gl.c)
	set(PUGL_LIBS ${X11_LIBRARIES} ${X11_Xext_LIB})
	set(PUGL_FOUND ${OpenGL_FOUND})
	if(NOT X11_FOUND OR NOT X11_Xext_FOUND)
		set(PUGL_FOUND FALSE)
	endif()
endif()
if(PUGL_FOUND)
	add_library(pugl STATIC thirdparty/pugl/src/common.c thirdparty/pugl/src/internal.c ${PUGL_PLATFORM})
	target_include_directories(pugl PUBLIC thirdparty/pugl/include)
	target_compile_definitions(pugl PUBLIC PUGL_STATIC PRIVATE PUGL_INTERNAL USE_XRANDR=0)
	if(APPLE)
		# Objective-C classes share one namespace in a process: names of this build's own, so that two plugins with
		# PUGL in one host (or two versions of this one) do not take each other's views
		if(NOT SCEMU_OBJC_SUFFIX)
			string(RANDOM LENGTH 8 ALPHABET abcdefghijklmnopqrstuvwxyz0123456789 suffix)
			set(SCEMU_OBJC_SUFFIX ${suffix} CACHE STRING "the suffix of PUGL's Objective-C class names")
		endif()
		foreach(class PuglWrapperView PuglWindow PuglWindowDelegate PuglOpenGLView PuglGlLayer PuglGlLayerView PuglGlBlitView
		              PuglStubView PuglCairoView PuglVulkanView)
			target_compile_definitions(pugl PRIVATE ${class}=Scemu${class}_${SCEMU_OBJC_SUFFIX})
		endforeach()
	elseif(NOT WIN32)
		target_compile_definitions(pugl PRIVATE _POSIX_C_SOURCE=200809L)
		# the pointer's shapes over the widgets, when libXcursor is there
		if(X11_Xcursor_FOUND)
			target_link_libraries(pugl PUBLIC ${X11_Xcursor_LIB})
		else()
			target_compile_definitions(pugl PRIVATE USE_XCURSOR=0)
		endif()
	endif()
	target_link_libraries(pugl PUBLIC ${PUGL_LIBS} OpenGL::GL)
	if(NOT MSVC)
		target_compile_options(pugl PRIVATE -w)
	endif()
endif()

# scemu, the library: every machine on its board
add_library(scemu STATIC
	src/scemu/scemu.c
	src/scemu/midi_map.c
	src/scemu/modes.c
	src/periph/wave_rom.c
	src/periph/xv_ga.c
	src/board/sc88.c
	src/board/sc8850.c
	src/board/sc8820.c
	src/board/sc55.c
	src/board/sc55mk2.c
	src/board/xv3080.c
	src/board/jv1080.c
	src/board/xv5080.c
	src/board/jv880.c
	src/board/sd.c
	src/board/fantom.c
	src/periph/s7_ga.c
	src/periph/s7_ext.c
	src/board/sp700.c
	src/board/s760.c
	src/board/s770.c
)
target_include_directories(scemu PUBLIC src)
target_link_libraries(scemu PUBLIC scemu_core)
target_link_libraries(scemu PRIVATE sljit)
if(NOT MSVC)
	target_compile_options(scemu PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function)
endif()

# the XV editor's JavaScript (src/editor) in QuickJS-ng, its modules and maps built in
set(QJS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(thirdparty/quickjs EXCLUDE_FROM_ALL)
file(GLOB_RECURSE EDITOR_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/src/editor CONFIGURE_DEPENDS
	src/editor/js/*.js src/editor/maps/*.json src/editor/panel/*.png src/editor/panel/*.json src/editor/editor.css)
list(SORT EDITOR_FILES)
list(TRANSFORM EDITOR_FILES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/src/editor/ OUTPUT_VARIABLE EDITOR_FILE_PATHS)
# the address maps synthfs keeps (thirdparty/synthfs/maps), under the editor's own maps/
file(GLOB SYNTHFS_MAPS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/synthfs/maps/*.json)
if(NOT SYNTHFS_MAPS)
	message(FATAL_ERROR "thirdparty/synthfs/maps is missing: git submodule update --init")
endif()
list(SORT SYNTHFS_MAPS)
foreach(f ${SYNTHFS_MAPS})
	get_filename_component(name ${f} NAME)
	if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/editor/maps/${name})
		message(FATAL_ERROR "maps/${name} is in src/editor/maps and in thirdparty/synthfs/maps")
	endif()
	list(APPEND EDITOR_FILES maps/${name}=${f})
	list(APPEND EDITOR_FILE_PATHS ${f})
endforeach()
string(REPLACE ";" "," EDITOR_FILE_LIST "${EDITOR_FILES}")
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/editor_bundle.c
	COMMAND ${CMAKE_COMMAND} -DBASE=${CMAKE_CURRENT_SOURCE_DIR}/src/editor "-DFILES=${EDITOR_FILE_LIST}"
	        -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/editor_bundle.c -P ${CMAKE_CURRENT_SOURCE_DIR}/src/editor/bundle.cmake
	DEPENDS ${EDITOR_FILE_PATHS} ${CMAKE_CURRENT_SOURCE_DIR}/src/editor/bundle.cmake
	COMMENT "the editor's files")
# quickdom: the editor's document and window, styles, layout, fonts, input and drawing (with GL and the window
# when there is PUGL), from the submodule or a working copy of it
set(QUICKDOM_DIR "" CACHE PATH "a quickdom checkout to build instead of the submodule thirdparty/quickdom")
if(NOT QUICKDOM_DIR)
	set(QUICKDOM_DIR ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/quickdom)
endif()
if(NOT EXISTS ${QUICKDOM_DIR}/thirdparty/nanovg/src/nanovg.h)
	message(FATAL_ERROR "quickdom is not there: git submodule update --init --recursive thirdparty/quickdom")
endif()
if(TARGET pugl)
	set(QUICKDOM_GL ON CACHE BOOL "" FORCE)
	set(QUICKDOM_PUGL ON CACHE BOOL "" FORCE)
	set(QUICKDOM_PUGL_TARGET pugl CACHE STRING "" FORCE)
endif()
add_subdirectory(${QUICKDOM_DIR} ${CMAKE_CURRENT_BINARY_DIR}/quickdom EXCLUDE_FROM_ALL)
if(APPLE)
	# macOS: the editor's files apart from editor_host, built in for scgui and scemu-cli (editor_files), and for the
	# plugins in Contents/Resources/editor.pak beside the binary (editor_files_pak): one copy in a bundle rather than
	# one in each of its binary's architectures
	add_library(editor_host STATIC src/editor/host.c)
	add_library(editor_files STATIC ${CMAKE_CURRENT_BINARY_DIR}/editor_bundle.c)
	set(EDITOR_PAK ${CMAKE_CURRENT_BINARY_DIR}/editor.pak)
	add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/editor_bundle_pak.c ${EDITOR_PAK}
		COMMAND ${CMAKE_COMMAND} -DBASE=${CMAKE_CURRENT_SOURCE_DIR}/src/editor "-DFILES=${EDITOR_FILE_LIST}" -DPAK=1
		        -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/editor_bundle_pak.c -P ${CMAKE_CURRENT_SOURCE_DIR}/src/editor/bundle.cmake
		COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/src/editor/pak.sh ${EDITOR_PAK} ${EDITOR_FILE_PATHS}
		DEPENDS ${EDITOR_FILE_PATHS} ${CMAKE_CURRENT_SOURCE_DIR}/src/editor/bundle.cmake
		        ${CMAKE_CURRENT_SOURCE_DIR}/src/editor/pak.sh
		COMMENT "the editor's files for the plugins (editor.pak)" VERBATIM)
	add_library(editor_files_pak STATIC ${CMAKE_CURRENT_BINARY_DIR}/editor_bundle_pak.c src/editor/pak_mac.c)
	add_custom_target(editor_pak DEPENDS ${EDITOR_PAK})
	add_dependencies(editor_files_pak editor_pak)
else()
	add_library(editor_host STATIC src/editor/host.c ${CMAKE_CURRENT_BINARY_DIR}/editor_bundle.c)
endif()
target_include_directories(editor_host PUBLIC src)
target_link_libraries(editor_host PUBLIC quickdom PRIVATE qjs m)


# Standard MIDI Files, and the text in their names
add_library(scemu_smf STATIC src/smf/smf.c src/smf/sjis.c)
target_include_directories(scemu_smf PUBLIC src)
if(NOT MSVC)
	target_compile_options(scemu_smf PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# Recomposer songs made Standard MIDI Files: rcm2smf (the submodule's converter) in QuickJS-ng
set(RCM_FILES rcm_converter.js rcm_ctrl_converter.js)
list(TRANSFORM RCM_FILES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/rcm2smf/ OUTPUT_VARIABLE RCM_FILE_PATHS)
string(REPLACE ";" "," RCM_FILE_LIST "${RCM_FILES}")
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/rcm_bundle.c
	COMMAND ${CMAKE_COMMAND} -DBASE=${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/rcm2smf "-DFILES=${RCM_FILE_LIST}" -DNAME=rcm_bundle
	        -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/rcm_bundle.c -P ${CMAKE_CURRENT_SOURCE_DIR}/src/editor/bundle.cmake
	DEPENDS ${RCM_FILE_PATHS} ${CMAKE_CURRENT_SOURCE_DIR}/src/editor/bundle.cmake
	COMMENT "rcm2smf's modules")
add_library(scemu_rcm STATIC src/smf/rcm.c ${CMAKE_CURRENT_BINARY_DIR}/rcm_bundle.c)
target_link_libraries(scemu_rcm PUBLIC scemu_smf PRIVATE qjs)
if(NOT MSVC)
	target_compile_options(scemu_rcm PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# ---------------------------------------------------------------------------
# zlib, for the ROM zips and the plugin's state
find_package(ZLIB QUIET)
# where the system has none (the Windows build): miniz's zlib, from thirdparty/miniz
if(NOT ZLIB_FOUND AND NOT TARGET ZLIB::ZLIB)
	add_library(miniz STATIC thirdparty/miniz/miniz.c)
	target_include_directories(miniz PUBLIC thirdparty/miniz/zlib thirdparty/miniz)
	target_compile_options(miniz PRIVATE -w)
	add_library(ZLIB::ZLIB ALIAS miniz)
endif()
# ---------------------------------------------------------------------------
# PortAudio, PortMidi and libsamplerate, built from the submodules as static
# libraries, for the players; the library itself resamples nothing

if(SCEMU_BUILD_TOOLS)
	set(BUILD_SHARED_LIBS OFF)
	set(PA_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
	set(PA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
	set(PA_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
	set(BUILD_PORTMIDI_TESTS OFF CACHE BOOL "" FORCE)
	set(BUILD_JAVA_NATIVE_INTERFACE OFF CACHE BOOL "" FORCE)
	set(BUILD_TESTING OFF)              # libsamplerate's tests, through the CTest module
	set(LIBSAMPLERATE_EXAMPLES OFF)     # they want libsndfile
	set(LIBSAMPLERATE_INSTALL OFF)
	set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
	add_subdirectory(thirdparty/portaudio EXCLUDE_FROM_ALL)
	add_subdirectory(thirdparty/portmidi EXCLUDE_FROM_ALL)
	set_target_properties(portaudio portmidi PROPERTIES C_EXTENSIONS ON)
	if(NOT MSVC)
		target_compile_options(portaudio PRIVATE -w)
		target_compile_options(portmidi PRIVATE -w)
	endif()
endif()
# libsamplerate for the players and the plugins alike
if(SCEMU_BUILD_TOOLS OR SCEMU_BUILD_PLUGIN OR SCEMU_BUILD_LV2)
	set(BUILD_SHARED_LIBS OFF)
	set(BUILD_TESTING OFF)
	set(LIBSAMPLERATE_EXAMPLES OFF)
	set(LIBSAMPLERATE_INSTALL OFF)
	set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
	set(CMAKE_POLICY_VERSION_MINIMUM 3.5)   # libsamplerate asks for 3.1
	add_subdirectory(thirdparty/libsamplerate EXCLUDE_FROM_ALL)
	unset(CMAKE_POLICY_VERSION_MINIMUM)
	if(NOT MSVC)
		target_compile_options(samplerate PRIVATE -w)
	endif()
endif()

# synthfs, the sampler disk images' and wave boards' formats and lists: the host's, so not in wasm builds
if(NOT EMSCRIPTEN)
	if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/synthfs/CMakeLists.txt)
		message(FATAL_ERROR "thirdparty/synthfs is missing: git submodule update --init")
	endif()
	add_subdirectory(thirdparty/synthfs EXCLUDE_FROM_ALL)
endif()

# what the player, the plugin and the renderer share around the library: the ROM sets found by content and read
# from zips, the machines' files, the glass, the resampler, the Sound Canvases' key combinations, and the player's
# settings and machine
if(TARGET samplerate)
	add_library(scemu_host STATIC src/host/roms.c src/host/keys.c src/host/build.c src/host/volume.c src/host/resample.c
		src/host/files.c src/host/glass.c src/host/lcd_font.c src/host/combos.c src/host/conf.c src/host/machine.c src/host/states.c src/host/auxmix.c src/host/drive_sound.c src/host/library.c src/host/contents.c src/host/warm.c)
	target_include_directories(scemu_host PUBLIC src)
	target_link_libraries(scemu_host PUBLIC scemu scemu_smf ZLIB::ZLIB samplerate)
	target_link_libraries(scemu_host PUBLIC synthfs)
	find_package(Threads REQUIRED)
	target_link_libraries(scemu_host PUBLIC Threads::Threads)
	if(WIN32)
		target_link_libraries(scemu_host PUBLIC shell32)
	endif()
	if(NOT MSVC)
		target_compile_options(scemu_host PRIVATE -Wall -Wextra -Wno-unused-parameter)
	endif()
endif()

# the renderer, and what a Sound Canvas calls its sounds for the editor's name files (docs/editor/web/make_names.py)
if(SCEMU_BUILD_TOOLS)
	add_executable(scemu-cli src/cli/cli.c)
	target_link_libraries(scemu-cli PRIVATE scemu_host editor_host scemu_rcm)
	if(APPLE)
		target_link_libraries(scemu-cli PRIVATE editor_files)
	endif()
	add_executable(scemu-names src/cli/names.c)
	target_link_libraries(scemu-names PRIVATE scemu_host)
	# the JUNO-DS's renumbered SRX boards, on images the test makes (no ROMs)
	add_executable(scemu-test-boards EXCLUDE_FROM_ALL tools/test-boards/main.c)
	target_link_libraries(scemu-test-boards PRIVATE scemu_host sljit)
	# the XV-3080's patches by name, for the Zynthian's preset list (docs/zynthian.md)
	add_executable(xv-names EXCLUDE_FROM_ALL tools/zynthian/xv_names.c src/plugin/lv2/profile.c src/plugin/lv2/boards.c)
	target_include_directories(xv-names PRIVATE src)
	target_link_libraries(xv-names PRIVATE scemu_host)
	if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
		# the machines' share of a core, block by block (docs/zynthian.md)
		add_executable(scemu-bench EXCLUDE_FROM_ALL tools/zynthian/bench.c)
		target_link_libraries(scemu-bench PRIVATE scemu_host sljit m)
	endif()
endif()

# the editor in a window of its own: quickdom's PUGL view
if(TARGET quickdom_pugl)
	add_library(editor_window STATIC src/editor/window.c)
	target_include_directories(editor_window PUBLIC src)
	target_link_libraries(editor_window PUBLIC editor_host quickdom_pugl m)
	if(APPLE)
		# the plugin's log file and its view as the host's window has it
		target_sources(editor_window PRIVATE src/editor/mac_view.m)
		target_link_libraries(editor_window PUBLIC "-framework Cocoa" "-framework QuartzCore")
	endif()
	if(NOT MSVC)
		target_compile_options(editor_window PRIVATE -Wall -Wextra -Wno-unused-parameter)
	endif()
	# the desktop's own file dialogs, from the submodule: the XDG portal over D-Bus, Windows' own, macOS' NSOpenPanel
	find_package(PkgConfig QUIET)
	if(PkgConfig_FOUND AND NOT WIN32)
		pkg_check_modules(DBUS QUIET dbus-1)
	endif()
	find_package(Threads)
	if((WIN32 OR APPLE OR DBUS_FOUND) AND Threads_FOUND AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/nfd/CMakeLists.txt)
		set(NFD_PORTAL ON CACHE BOOL "" FORCE)
		set(NFD_WAYLAND OFF CACHE BOOL "" FORCE)
		set(NFD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
		set(NFD_INSTALL OFF CACHE BOOL "" FORCE)
		add_subdirectory(thirdparty/nfd EXCLUDE_FROM_ALL)
		target_link_libraries(editor_window PRIVATE nfd Threads::Threads)
		target_compile_definitions(editor_window PRIVATE EDITOR_BROWSE=1)
	else()
		message(STATUS "the editor's file dialogs skipped: needs D-Bus (dbus-1), Windows or macOS")
	endif()
endif()

# scgui, the player: the machine live, its editor in the window
if(SCEMU_BUILD_TOOLS AND TARGET editor_window AND TARGET portaudio)
	add_executable(scgui src/scgui/scgui.c src/scgui/routes.c src/scgui/midi_io.c src/scgui/playlist.c src/scgui/audio.c
	               src/scgui/song.c src/scgui/brush.c src/scgui/convert.c)
	target_link_libraries(scgui PRIVATE scemu_host editor_window scemu_rcm portaudio portmidi)
	if(APPLE)
		target_link_libraries(scgui PRIVATE editor_files)
	endif()
	target_include_directories(scgui PRIVATE thirdparty/portmidi/porttime)
	if(APPLE)
		# scgui.app: Retina's pixels, the microphone's prompt for the inputs
		set_target_properties(scgui PROPERTIES MACOSX_BUNDLE TRUE
			MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/cmake/macos/scgui.Info.plist.in
			MACOSX_BUNDLE_BUNDLE_NAME scgui
			MACOSX_BUNDLE_GUI_IDENTIFIER com.anderbotsiq.scemu.scgui
			MACOSX_BUNDLE_SHORT_VERSION_STRING 0.1.0
			MACOSX_BUNDLE_BUNDLE_VERSION 0.1.0)
	endif()
	if(NOT MSVC)
		target_compile_options(scgui PRIVATE -Wall -Wextra -Wno-unused-parameter)
	endif()
endif()

# scemu.clap, the plugin: one instrument per model, scgui's machine and editor
if(SCEMU_BUILD_PLUGIN AND TARGET editor_window AND TARGET scemu_host AND APPLE)
	# macOS: a plugin per model (clap.c's SCEMU_PLUGIN_MODEL), with this build's vendor and ids; CLAP, VST3 and AUv2
	# through clap-wrapper's clap-first build, or a CLAP alone without it
	option(SCEMU_MAC_WRAPPERS "Build the VST3 and the AU beside the CLAP, with clap-wrapper (downloads it and its SDKs)" ON)
	set(SCEMU_MAC_MODELS xv3080 xv5080 fantom CACHE STRING "the models the macOS build makes a plugin of")
	set(SCEMU_MAC_NAME_xv3080 "XV-3080")
	set(SCEMU_MAC_NAME_xv5080 "XV-5080")
	set(SCEMU_MAC_NAME_fantom "Fantom FA-76")
	# the AU's type, subtype and manufacturer (four characters each)
	set(SCEMU_MAC_AU_xv3080 X308)
	set(SCEMU_MAC_AU_xv5080 X508)
	set(SCEMU_MAC_AU_fantom FA76)
	set(SCEMU_MAC_AU_MANUFACTURER ScEm)
	set(SCEMU_MAC_VENDOR "SoundCarcass Mac")
	set(SCEMU_MAC_BUNDLE_PREFIX "com.anderbotsiq.scemu." CACHE STRING "the macOS bundles' and plugins' ids, the model's name after it")
	set(SCEMU_MAC_VERSION 0.3.0)
	# what every model's plugin is built of
	add_library(scemu_clap INTERFACE)
	target_include_directories(scemu_clap INTERFACE thirdparty/clap/include)
	target_link_libraries(scemu_clap INTERFACE scemu_host editor_window editor_files_pak)
	target_compile_definitions(scemu_clap INTERFACE SCEMU_ID_PREFIX="${SCEMU_MAC_BUNDLE_PREFIX}" SCEMU_VERSION_TEXT="${SCEMU_MAC_VERSION}")
	if(SCEMU_MAC_WRAPPERS)
		# the VST3 SDK and the AudioUnitSDK, built in this directory, are C++17
		if(NOT CMAKE_CXX_STANDARD)
			set(CMAKE_CXX_STANDARD 17)
			set(CMAKE_CXX_STANDARD_REQUIRED ON)
		endif()
		include(FetchContent)
		set(CLAP_SDK_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/clap CACHE PATH "the CLAP SDK clap-wrapper builds with")
		set(CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES ON CACHE BOOL "" FORCE)
		set(CLAP_WRAPPER_COPY_AFTER_BUILD OFF CACHE BOOL "" FORCE)
		FetchContent_Declare(clap-wrapper GIT_REPOSITORY https://github.com/free-audio/clap-wrapper.git
			GIT_TAG v0.18.0 GIT_SHALLOW TRUE)
		FetchContent_MakeAvailable(clap-wrapper)
		set(SCEMU_MAC_FORMATS CLAP VST3 AUV2)
	endif()
	# the editor's files into a plugin's bundle, beside its binary (pak_mac.c reads them)
	function(scemu_mac_add_pak target)
		if(TARGET ${target})
			add_dependencies(${target} editor_pak)
			add_custom_command(TARGET ${target} POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources"
				COMMAND ${CMAKE_COMMAND} -E copy_if_different ${EDITOR_PAK}
				        "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/editor.pak"
				VERBATIM)
		endif()
	endfunction()
	foreach(model ${SCEMU_MAC_MODELS})
		set(name "SoundCarcass ${SCEMU_MAC_NAME_${model}}")
		if(SCEMU_MAC_WRAPPERS)
			# the plugin's code as a static library; SoundCarcass XV-3080.clap, .vst3 and .component from it
			set(impl scemu_impl_${model})
			add_library(${impl} STATIC src/plugin/clap.c)
			target_link_libraries(${impl} PUBLIC scemu_clap)
			target_compile_definitions(${impl} PRIVATE SCEMU_PLUGIN_MODEL="${model}" SCEMU_CLAP_FIRST=1)
			target_compile_options(${impl} PRIVATE -Wall -Wextra -Wno-unused-parameter)
			make_clapfirst_plugins(
				TARGET_NAME scemu_${model}
				IMPL_TARGET ${impl}
				OUTPUT_NAME "${name}"
				ENTRY_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/src/plugin/clap_entry.c
				BUNDLE_IDENTIFIER ${SCEMU_MAC_BUNDLE_PREFIX}${model}
				BUNDLE_VERSION ${SCEMU_MAC_VERSION}
				COPY_AFTER_BUILD FALSE
				PLUGIN_FORMATS ${SCEMU_MAC_FORMATS}
				ASSET_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/plugins
				AUV2_MANUFACTURER_NAME "${SCEMU_MAC_VENDOR}"
				AUV2_MANUFACTURER_CODE ${SCEMU_MAC_AU_MANUFACTURER}
				AUV2_SUBTYPE_CODE ${SCEMU_MAC_AU_${model}}
				AUV2_INSTRUMENT_TYPE aumu)
			foreach(format clap vst3 auv2)
				scemu_mac_add_pak(scemu_${model}_${format})
			endforeach()
		else()
			# SoundCarcass XV-3080.clap/Contents/MacOS/SoundCarcass XV-3080, only clap_entry leaving it
			set(t scemu_clap_${model})
			add_library(${t} MODULE src/plugin/clap.c)
			target_link_libraries(${t} PRIVATE scemu_clap)
			target_compile_definitions(${t} PRIVATE SCEMU_PLUGIN_MODEL="${model}")
			target_compile_options(${t} PRIVATE -Wall -Wextra -Wno-unused-parameter)
			set_target_properties(${t} PROPERTIES BUNDLE TRUE BUNDLE_EXTENSION clap PREFIX "" SUFFIX ""
				OUTPUT_NAME "${name}"
				LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/plugins
				MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/cmake/macos/plugin.Info.plist.in
				MACOSX_BUNDLE_BUNDLE_NAME "${name}"
				MACOSX_BUNDLE_GUI_IDENTIFIER ${SCEMU_MAC_BUNDLE_PREFIX}${model}
				MACOSX_BUNDLE_SHORT_VERSION_STRING ${SCEMU_MAC_VERSION}
				MACOSX_BUNDLE_BUNDLE_VERSION ${SCEMU_MAC_VERSION}
				C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
			target_link_options(${t} PRIVATE
				-Wl,-exported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/src/plugin/clap_exports_macos.txt -Wl,-dead_strip)
			scemu_mac_add_pak(${t})
		endif()
	endforeach()
	# the CI's host: the plugin's view inside a host's window, and a picture of it (tools/mac-test-host/main.mm)
	add_executable(scemu-mac-test-host tools/mac-test-host/main.mm)
	target_include_directories(scemu-mac-test-host PRIVATE thirdparty/clap/include)
	target_link_libraries(scemu-mac-test-host PRIVATE "-framework Cocoa" "-framework AudioToolbox" "-framework AudioUnit"
		"-framework ImageIO" "-framework QuartzCore" "-framework OpenGL")
	if(TARGET base-sdk-vst3)
		target_link_libraries(scemu-mac-test-host PRIVATE base-sdk-vst3)
		target_compile_definitions(scemu-mac-test-host PRIVATE SCEMU_TEST_VST3=1)
	endif()
elseif(SCEMU_BUILD_PLUGIN AND TARGET editor_window AND TARGET scemu_host)
	add_library(scemu_clap MODULE src/plugin/clap.c)
	set_target_properties(scemu_clap PROPERTIES OUTPUT_NAME scemu PREFIX "" SUFFIX ".clap"
		C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
	target_include_directories(scemu_clap PRIVATE thirdparty/clap/include)
	target_link_libraries(scemu_clap PRIVATE scemu_host editor_window)
	if(NOT MSVC)
		target_compile_options(scemu_clap PRIVATE -Wall -Wextra -Wno-unused-parameter)
		target_link_options(scemu_clap PRIVATE -static-libstdc++ -static-libgcc)
	endif()
	if(CMAKE_SYSTEM_NAME STREQUAL "Linux")   # only clap_entry leaves the shared object
		target_link_options(scemu_clap PRIVATE -Wl,--exclude-libs,ALL -Wl,--no-undefined
			-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/src/plugin/clap_exports.map)
	endif()
endif()

# roland-xv3080.lv2, the Zynthian's: the machine, and the editor in a library of its own, loaded where a host shows windows
if(SCEMU_BUILD_LV2 AND TARGET scemu_host)
	if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
		message(FATAL_ERROR "SCEMU_BUILD_LV2: Linux only")
	endif()
	find_path(LV2_INCLUDE_DIR lv2/core/lv2.h)
	if(NOT LV2_INCLUDE_DIR)
		message(FATAL_ERROR "SCEMU_BUILD_LV2: no LV2 headers (lv2-dev)")
	endif()
	set(LV2_BUNDLE ${CMAKE_BINARY_DIR}/lv2/roland-xv3080.lv2)
	add_library(scemu_lv2 MODULE src/plugin/lv2/lv2.c src/plugin/lv2/profile.c src/plugin/lv2/boards.c)
	set_target_properties(scemu_lv2 PROPERTIES OUTPUT_NAME roland-xv3080 PREFIX "" SUFFIX ".so"
		LIBRARY_OUTPUT_DIRECTORY ${LV2_BUNDLE} C_VISIBILITY_PRESET hidden)
	target_include_directories(scemu_lv2 PRIVATE ${LV2_INCLUDE_DIR})
	target_link_libraries(scemu_lv2 PRIVATE scemu_host)
	target_compile_options(scemu_lv2 PRIVATE -Wall -Wextra -Wno-unused-parameter)
	target_link_options(scemu_lv2 PRIVATE -static-libstdc++ -static-libgcc -Wl,--exclude-libs,ALL -Wl,--no-undefined)
	if(NOT TARGET editor_window)
		message(FATAL_ERROR "SCEMU_BUILD_LV2: the panel's window needs OpenGL and X11 (libgl-dev, libx11-dev, libxcursor-dev)")
	endif()
	# damage.cpp stands between the window library and its renderer, by the linker, in this library alone
	add_library(scemu_lv2_ui MODULE src/plugin/lv2/ui.c src/plugin/lv2/damage.cpp src/plugin/lv2/profile.c)
	set_target_properties(scemu_lv2_ui PROPERTIES OUTPUT_NAME roland-xv3080-ui PREFIX "" SUFFIX ".so"
		LIBRARY_OUTPUT_DIRECTORY ${LV2_BUNDLE} C_VISIBILITY_PRESET hidden)
	target_include_directories(scemu_lv2_ui PRIVATE ${LV2_INCLUDE_DIR} thirdparty/quickdom/src)
	target_compile_features(scemu_lv2_ui PRIVATE cxx_std_20)
	target_link_libraries(scemu_lv2_ui PRIVATE editor_window scemu_host X11)
	target_compile_options(scemu_lv2_ui PRIVATE -Wall -Wextra -Wno-unused-parameter)
	target_link_options(scemu_lv2_ui PRIVATE -Wl,--wrap=qdom_gl_create,--wrap=qdom_gl_destroy,--wrap=qdom_gl_draw,--wrap=glDisable,--wrap=glXSwapBuffers,--wrap=XNextEvent -static-libstdc++ -static-libgcc -Wl,--exclude-libs,ALL -Wl,--no-undefined)
	add_dependencies(scemu_lv2 scemu_lv2_ui)
	foreach(f manifest.ttl roland-xv3080.ttl)
		configure_file(src/plugin/lv2/${f} ${LV2_BUNDLE}/${f} COPYONLY)
	endforeach()
endif()

# the editor's ABOUT page: the build's version, and the licences of what the binaries have built in
if(TARGET editor_host)
	set(B ${CMAKE_CURRENT_BINARY_DIR})
	set(T ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty)
	add_custom_target(about_version
		COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR} -DOUTPUT=${B}/about_version.txt
		        -P ${CMAKE_CURRENT_SOURCE_DIR}/src/editor/version.cmake
		BYPRODUCTS ${B}/about_version.txt)
	set(ABOUT_FILES about/version.txt=${B}/about_version.txt about/scemu.txt=${CMAKE_CURRENT_SOURCE_DIR}/LICENSE
		about/sljit.txt=${T}/sljit/LICENSE about/quickjs.txt=${T}/quickjs/LICENSE about/rcm2smf.txt=${T}/rcm2smf/LICENSE
		about/quickdom.txt=${QUICKDOM_DIR}/LICENSE about/nanovg.txt=${QUICKDOM_DIR}/thirdparty/nanovg/LICENSE.txt
		about/noto.txt=${QUICKDOM_DIR}/fonts/OFL.txt about/dejavu.txt=${QUICKDOM_DIR}/fonts/DEJAVU_LICENSE
		about/stb.txt=${B}/about_stb.txt)
	# stb's licence, from the end of the header quickdom builds in
	file(READ ${QUICKDOM_DIR}/thirdparty/stb/stb_truetype.h stb)
	string(FIND "${stb}" "This software is available under 2 licenses" at REVERSE)
	string(SUBSTRING "${stb}" ${at} -1 stb)
	string(REGEX REPLACE "[\r\n-]*[*]/[ \t\r\n]*$" "\n" stb "${stb}")
	file(WRITE ${B}/about_stb.txt.tmp "${stb}")
	file(COPY_FILE ${B}/about_stb.txt.tmp ${B}/about_stb.txt ONLY_IF_DIFFERENT)
	foreach(lib pugl:pugl/COPYING nfd:nfd/LICENSE samplerate:libsamplerate/COPYING portaudio:portaudio/LICENSE.txt
	            portmidi:portmidi/license.txt synthfs:synthfs/LICENSE miniz:miniz/LICENSE scemu_clap:clap/LICENSE)
		string(REPLACE ":" ";" lib ${lib})
		list(GET lib 0 target)
		list(GET lib 1 file)
		if(TARGET ${target})
			string(REGEX REPLACE "/.*" "" name ${file})
			list(APPEND ABOUT_FILES about/${name}.txt=${T}/${file})
		endif()
	endforeach()
	# the macOS VST3 and AU: clap-wrapper (MIT), the VST3 SDK (MIT) and the AudioUnitSDK (Apache 2.0) built in
	if(APPLE AND SCEMU_MAC_WRAPPERS AND TARGET scemu_clap)
		foreach(lib "clap-wrapper=${clap-wrapper_SOURCE_DIR}/LICENSE" "vst3sdk=${B}/cpm/vst3sdk/LICENSE.txt"
		            "audiounitsdk=${B}/cpm/AudioUnitSDK/LICENSE.txt")
			string(REPLACE "=" ";" lib "${lib}")
			list(GET lib 0 name)
			list(GET lib 1 file)
			if(EXISTS "${file}")
				list(APPEND ABOUT_FILES about/${name}.txt=${file})
			endif()
		endforeach()
	endif()
	string(REPLACE ";" "," ABOUT_FILE_LIST "${ABOUT_FILES}")
	string(REGEX REPLACE "(^|,)[^=,]+=" "\\1" ABOUT_FILE_PATHS "${ABOUT_FILE_LIST}")
	string(REPLACE "," ";" ABOUT_FILE_PATHS "${ABOUT_FILE_PATHS}")
	add_custom_command(OUTPUT ${B}/about_bundle.c
		COMMAND ${CMAKE_COMMAND} -DBASE=/ "-DFILES=${ABOUT_FILE_LIST}" -DNAME=about_bundle
		        -DOUTPUT=${B}/about_bundle.c -P ${CMAKE_CURRENT_SOURCE_DIR}/src/editor/bundle.cmake
		DEPENDS ${ABOUT_FILE_PATHS} ${CMAKE_CURRENT_SOURCE_DIR}/src/editor/bundle.cmake
		COMMENT "the ABOUT page's files")
	target_sources(editor_host PRIVATE ${B}/about_bundle.c)
	add_dependencies(editor_host about_version)
endif()
