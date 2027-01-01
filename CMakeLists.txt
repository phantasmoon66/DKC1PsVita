cmake_minimum_required(VERSION 3.20)

project(DKC1PsVita
    VERSION 1.0.0
    DESCRIPTION "Native PlayStation Vita port of Donkey Kong Country 1 (DKC1Recomp)"
    LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

execute_process(
    COMMAND git rev-parse --short HEAD
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE DKC1_BUILD_COMMIT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
if(NOT DKC1_BUILD_COMMIT)
    set(DKC1_BUILD_COMMIT "nogit")
endif()

# Core portable & Vita runtime sources (strictly MIT host code)
set(DKC1_VITA_PORTABLE_SOURCES
    src/vita_log.c
    src/vita_timing.c
    src/vita_viewport.c
    src/vita_rom_verify.c
    src/vita_neon.c
    src/vita_bench.c
    src/vita_audio_ring.c
    src/vita_capture.c
    src/vita_synth_workload.c)

set(DKC1_VITA_PLATFORM_SOURCES
    src/vita_memory.c
    src/vita_cpu.c
    src/vita_gxm.c
    src/vita_audio.c
    src/vita_media.c
    src/vita_input.c)

# ==============================================================================
# PlayStation Vita Cross-Compilation (VitaSDK)
# ==============================================================================
if(VITA)
    include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)

    option(VITA_USE_SHARK "Enable LGPL-3.0 vitaShaRK runtime Cg->GXP compiler + disk cache" ON)
    option(VITA_EMBED_FALLBACK_SHADERS "Embed LGPL-3.0 precompiled blit fallback shaders when libshacccg.suprx is absent" ON)
    option(DKC1_BUILD_ENGINE_LINK_CHECK "Also build DKC1PsVita_EngineStub.vpk when upstream DKC1Recomp is present without generated ROM C" ON)

    set(DKC1_VITA_ROM_VARIANT "AUTO" CACHE STRING "Target ROM variant for full build (AUTO, USA, EU)")
    set_property(CACHE DKC1_VITA_ROM_VARIANT PROPERTY STRINGS AUTO USA EU)

    set(DKC1_RECOMP_ROOT "" CACHE PATH "Path to upstream DKC1Recomp checkout (with snesrecomp submodule)")
    set(DKC1_SNESRECOMP_GEN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/generated/snesrecomp" CACHE PATH
        "Directory containing user-generated private snesrecomp C sources (never committed)")

    # Auto-detect upstream DKC1Recomp if not passed explicitly
    if(NOT DKC1_RECOMP_ROOT)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/DKC1Recomp/snesrecomp/runner/runner.cmake")
            set(DKC1_RECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/DKC1Recomp")
        elseif(EXISTS "/home/antigravity/vita-tools/DKC1Recomp/snesrecomp/runner/runner.cmake")
            set(DKC1_RECOMP_ROOT "/home/antigravity/vita-tools/DKC1Recomp")
        endif()
    endif()

    set(VITA_COMMON_COMPILE_OPTS
        -O3
        -mtune=cortex-a9
        -mfpu=neon
        -mfloat-abi=hard
        -mfp16-format=ieee
        -Wall
        -Wextra
        -Wno-unused-function)

    # Apply -ffast-math ONLY to video/audio SIMD conversion kernels, never globally to emulation math
    set_source_files_properties(src/vita_neon.c src/vita_synth_workload.c
        PROPERTIES COMPILE_OPTIONS "-ffast-math")
    # Avoid GCC 15 autovectorized strict :64 NEON stack stores in SHA-256 routines
    set_source_files_properties(src/vita_rom_verify.c
        PROPERTIES COMPILE_OPTIONS "-fno-tree-vectorize")

    set(VITA_COMMON_LINK_LIBS
        SceGxm_stub
        SceDisplay_stub
        SceCtrl_stub
        SceTouch_stub
        SceAudio_stub
        ScePower_stub
        SceAppMgr_stub
        SceSysmodule_stub
        SceKernelThreadMgr_stub
        SceLibKernel_stub
        m)

    if(VITA_USE_SHARK)
        # Weak SceShaccCg stub so missing libshacccg.suprx degrades cleanly to fallback instead of failing load
        list(APPEND VITA_COMMON_LINK_LIBS
            vitashark
            SceShaccCgExt
            taihen_stub_weak
            SceShaccCg_stub_weak)
    endif()

    # Helper function isolates vita.cmake macro variables so multiple VPK targets never leak flags
    function(dkc1_package_vpk target_elf self_name vpk_name title_id display_name)
        set(VITA_ELF_CREATE_FLAGS "")
        set(VITA_MAKE_FSELF_FLAGS "")
        set(VITA_MKSFOEX_FLAGS "")
        set(VITA_PACK_VPK_FLAGS "")

        vita_create_self(${self_name} ${target_elf} UNSAFE)
        vita_create_vpk(${vpk_name} "${title_id}" ${self_name}
            VERSION "01.00"
            NAME "${display_name}"
            FILE "${CMAKE_CURRENT_SOURCE_DIR}/sce_sys/icon0.png" "sce_sys/icon0.png"
            FILE "${CMAKE_CURRENT_SOURCE_DIR}/sce_sys/livearea/contents/bg.png" "sce_sys/livearea/contents/bg.png"
            FILE "${CMAKE_CURRENT_SOURCE_DIR}/sce_sys/livearea/contents/startup.png" "sce_sys/livearea/contents/startup.png"
            FILE "${CMAKE_CURRENT_SOURCE_DIR}/sce_sys/livearea/contents/template.xml" "sce_sys/livearea/contents/template.xml"
            FILE "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dkc1_present_v.cg" "shaders/dkc1_present_v.cg"
            FILE "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dkc1_present_f.cg" "shaders/dkc1_present_f.cg"
            FILE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" "licenses/LICENSE"
            FILE "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md" "licenses/THIRD_PARTY_NOTICES.md")
    endfunction()

    # --------------------------------------------------------------------------
    # Target 1: ROM-less Bring-Up / Smoke-Test & Benchmark VPK (ALWAYS built)
    # --------------------------------------------------------------------------
    add_executable(DKC1PsVita_Smoke
        ${DKC1_VITA_PORTABLE_SOURCES}
        ${DKC1_VITA_PLATFORM_SOURCES}
        src/vita_main.c)
    target_include_directories(DKC1PsVita_Smoke PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_options(DKC1PsVita_Smoke PRIVATE ${VITA_COMMON_COMPILE_OPTS})
    target_compile_definitions(DKC1PsVita_Smoke PRIVATE
        DKC1_VITA_HAS_ENGINE=0
        DKC1_VITA_HAS_GENERATED=0
        DKC1_BUILD_COMMIT="${DKC1_BUILD_COMMIT}"
        DKC1_BUILD_CONFIG="vita-smoke"
        $<$<BOOL:${VITA_USE_SHARK}>:VITA_USE_SHARK=1>
        $<$<BOOL:${VITA_EMBED_FALLBACK_SHADERS}>:VITA_EMBED_FALLBACK_SHADERS=1>)
    target_link_libraries(DKC1PsVita_Smoke PRIVATE ${VITA_COMMON_LINK_LIBS})
    # Guarantee 64 KiB headroom between LOAD segment 0 and segment 1 for vita-elf-create SCE metadata
    target_link_options(DKC1PsVita_Smoke PRIVATE -Wl,--defsym=__sce_headroom=0x10000)

    dkc1_package_vpk(DKC1PsVita_Smoke eboot_smoke.bin DKC1PsVita_Smoke.vpk "DKC1SMK01" "DKC1 Vita Smoke")

    # --------------------------------------------------------------------------
    # Target 2: Full DKC1Recomp Engine Build (USA or EU Playable VPK when
    #           generated C exists, or ROM-less EngineStub Link-Check VPK)
    # --------------------------------------------------------------------------
    if(DKC1_RECOMP_ROOT AND EXISTS "${DKC1_RECOMP_ROOT}/snesrecomp/runner/runner.cmake")
        set(SNESRECOMP_ROOT "${DKC1_RECOMP_ROOT}/snesrecomp")
        include("${SNESRECOMP_ROOT}/runner/runner.cmake")

        # Generate non-invasive build-dir dual-region copies of dkc1_game.c & ppu.c
        # (NEVER modifies the upstream DKC1Recomp checkout!)
        set(DKC1_PATCHED_DIR "${CMAKE_CURRENT_BINARY_DIR}/patched_upstream")
        execute_process(
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/scripts/prepare_upstream_sources.py"
                "${DKC1_RECOMP_ROOT}"
                "${DKC1_PATCHED_DIR}"
            RESULT_VARIABLE _PATCH_RC)
        if(NOT _PATCH_RC EQUAL 0)
            message(FATAL_ERROR "prepare_upstream_sources.py failed (rc=${_PATCH_RC})")
        endif()

        set(DKC1_ENGINE_SOURCES ${SNESRECOMP_RUNNER_SOURCES})
        list(REMOVE_ITEM DKC1_ENGINE_SOURCES
            "${SNESRECOMP_ROOT}/runner/src/keybinds.c"
            "${SNESRECOMP_ROOT}/runner/src/host_report.c"
            "${SNESRECOMP_ROOT}/runner/src/launcher.c"
            "${SNESRECOMP_ROOT}/runner/src/launcher_cache.c"
            "${SNESRECOMP_ROOT}/runner/src/launcher_picker.c"
            "${SNESRECOMP_ROOT}/runner/src/snes/ppu.c")
        list(APPEND DKC1_ENGINE_SOURCES "${DKC1_PATCHED_DIR}/ppu.c")

        # Upstream DKC1 runner sources (desktop_sram.c -> src/vita_sram.c, dkc1_game.c -> patched copy)
        set(DKC1_RUNNER_SOURCES
            "${DKC1_PATCHED_DIR}/dkc1_game.c"
            "${DKC1_RECOMP_ROOT}/runner/dkc1_video.c"
            "${DKC1_RECOMP_ROOT}/runner/dkc1_baby_kong.c"
            "${DKC1_RECOMP_ROOT}/runner/dkc1_baby_kong_animation.c"
            "${DKC1_RECOMP_ROOT}/runner/dkc1_baby_kong_movement.c"
            "${DKC1_RECOMP_ROOT}/runner/dkc1_dixie_mod.c"
            "${DKC1_RECOMP_ROOT}/runner/dkc1_margin_proxy.c"
            "${DKC1_RECOMP_ROOT}/runner/dkc1_ws_trace.c"
            "${DKC1_RECOMP_ROOT}/runner/input_playback.c"
            "${DKC1_RECOMP_ROOT}/runner/wram_dump.c"
            "${DKC1_RECOMP_ROOT}/runner/dkc1_script.c"
            "${DKC1_RECOMP_ROOT}/runner/dkc1_debug_dump.c"
            "${DKC1_RECOMP_ROOT}/runner/dkc1_flight_recorder.c"
            "${DKC1_RECOMP_ROOT}/runner/dkc1_blank_scan.c"
            "${DKC1_RECOMP_ROOT}/runner/dkc1_invariant_monitor.c"
            "${DKC1_RECOMP_ROOT}/runner/verified_rom.c")

        file(GLOB DKC1_GEN_SOURCES CONFIGURE_DEPENDS "${DKC1_SNESRECOMP_GEN_DIR}/*.c")

        if(DKC1_GEN_SOURCES)
            # Detect whether USA-only dkc1_margin_proxy symbols exist in generated sources
            set(_NEED_EU_MARGIN_STUBS TRUE)
            foreach(_gfile IN LISTS DKC1_GEN_SOURCES)
                if(EXISTS "${_gfile}")
                    file(STRINGS "${_gfile}" _m1 REGEX "CODE_B58052_M0X0\\(" LIMIT_COUNT 1)
                    if(_m1)
                        set(_NEED_EU_MARGIN_STUBS FALSE)
                        break()
                    endif()
                endif()
            endforeach()

            string(TOUPPER "${DKC1_VITA_ROM_VARIANT}" _ROM_VAR)
            if(_ROM_VAR STREQUAL "AUTO")
                if(_NEED_EU_MARGIN_STUBS)
                    set(_ROM_VAR "EU")
                else()
                    set(_ROM_VAR "USA")
                endif()
            endif()

            set(_ENGINE_GEN ${DKC1_GEN_SOURCES})
            if(_NEED_EU_MARGIN_STUBS)
                list(APPEND _ENGINE_GEN src/vita_eu_compat_stubs.c)
            endif()

            if(_ROM_VAR STREQUAL "EU")
                message(STATUS "DKC1PsVita: Building full playable Europe v1.0 VPK -> DKC1PsVita_EU.vpk")
                set(_ENGINE_TARGET "DKC1PsVita_EU")
                set(_ENGINE_SELF   "eboot_eu.bin")
                set(_ENGINE_VPK    "DKC1PsVita_EU.vpk")
                set(_ENGINE_TID    "DKC1EU001")
                set(_ENGINE_NAME   "DKC1 PsVita EU")
                set(_HAS_GEN       1)
                set(_DEFAULT_EU    1)
                set(_BUILD_CFG     "vita-full-eu")
            else()
                message(STATUS "DKC1PsVita: Building full playable USA v1.0 VPK -> DKC1PsVita.vpk")
                set(_ENGINE_TARGET "DKC1PsVita")
                set(_ENGINE_SELF   "eboot.bin")
                set(_ENGINE_VPK    "DKC1PsVita.vpk")
                set(_ENGINE_TID    "DKC1VITA1")
                set(_ENGINE_NAME   "DKC1 PsVita")
                set(_HAS_GEN       1)
                set(_DEFAULT_EU    0)
                set(_BUILD_CFG     "vita-full-usa")
            endif()
        elseif(DKC1_BUILD_ENGINE_LINK_CHECK)
            message(STATUS "DKC1PsVita: No private generated sources -> building ROM-less DKC1PsVita_EngineStub.vpk (full upstream engine link check)")
            set(_ENGINE_TARGET "DKC1PsVita_EngineStub")
            set(_ENGINE_SELF   "eboot_engine_stub.bin")
            set(_ENGINE_VPK    "DKC1PsVita_EngineStub.vpk")
            set(_ENGINE_TID    "DKC1STB01")
            set(_ENGINE_NAME   "DKC1 Vita Engine")
            set(_ENGINE_GEN    src/vita_generated_stub.c)
            set(_HAS_GEN       0)
            set(_DEFAULT_EU    0)
            set(_BUILD_CFG     "vita-engine-stub")
        endif()

        if(DEFINED _ENGINE_TARGET)
            add_executable(${_ENGINE_TARGET}
                ${DKC1_ENGINE_SOURCES}
                ${DKC1_RUNNER_SOURCES}
                ${_ENGINE_GEN}
                ${DKC1_VITA_PORTABLE_SOURCES}
                ${DKC1_VITA_PLATFORM_SOURCES}
                src/vita_sram.c
                src/vita_host_bridge.c
                src/vita_main.c)
            target_include_directories(${_ENGINE_TARGET} PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/src"
                "${DKC1_RECOMP_ROOT}/runner"
                "${DKC1_RECOMP_ROOT}/recomp"
                ${SNESRECOMP_RUNNER_INCLUDE_DIRS})
            # Keep upstream & generated warning noise clean while preserving strict flags on our Vita sources
            set_source_files_properties(${DKC1_ENGINE_SOURCES} ${DKC1_RUNNER_SOURCES} ${_ENGINE_GEN}
                PROPERTIES COMPILE_OPTIONS "-Wno-unused-function;-Wno-unused-parameter;-Wno-sign-compare;-Wno-unused-variable;-Wno-unused-but-set-variable")
            target_compile_options(${_ENGINE_TARGET} PRIVATE
                -O3
                -mtune=cortex-a9
                -mfpu=neon
                -mfloat-abi=hard
                -mfp16-format=ieee
                -Wno-unused-function)
            target_compile_definitions(${_ENGINE_TARGET} PRIVATE
                _POSIX_C_SOURCE=200809L
                SNESRECOMP_TRACE=0
                SNESRECOMP_REVERSE_DEBUG=0
                SNESRECOMP_EXTERNAL_RAM_ROUTINE_GUARDS=1
                SYSTEM_VOLUME_MIXER_AVAILABLE=0
                SNESRECOMP_ENABLE_MODS=0
                DKC1_VITA_HAS_ENGINE=1
                DKC1_VITA_HAS_GENERATED=${_HAS_GEN}
                DKC1_VITA_DEFAULT_EU=${_DEFAULT_EU}
                DKC1_BUILD_COMMIT="${DKC1_BUILD_COMMIT}"
                DKC1_BUILD_CONFIG="${_BUILD_CFG}"
                $<$<BOOL:${VITA_USE_SHARK}>:VITA_USE_SHARK=1>
                $<$<BOOL:${VITA_EMBED_FALLBACK_SHADERS}>:VITA_EMBED_FALLBACK_SHADERS=1>)
            target_link_libraries(${_ENGINE_TARGET} PRIVATE
                ${SNESRECOMP_RUNNER_LIBRARIES}
                ${VITA_COMMON_LINK_LIBS})
            target_link_options(${_ENGINE_TARGET} PRIVATE -Wl,--defsym=__sce_headroom=0x10000)

            dkc1_package_vpk(${_ENGINE_TARGET} ${_ENGINE_SELF} ${_ENGINE_VPK} "${_ENGINE_TID}" "${_ENGINE_NAME}")
        endif()
    else()
        message(STATUS "DKC1PsVita: Upstream DKC1Recomp not found; building standalone DKC1PsVita_Smoke.vpk only")
    endif()

# ==============================================================================
# Host Build: Automated Unit Tests & NEON/Scalar Benchmark Harness
# ==============================================================================
else()
    enable_testing()

    add_executable(dkc1_vita_tests
        tests/test_host_suite.c
        ${DKC1_VITA_PORTABLE_SOURCES}
        src/vita_audio.c
        src/vita_cpu.c
        src/vita_memory.c
        src/vita_media.c)
    target_include_directories(dkc1_vita_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_options(dkc1_vita_tests PRIVATE -O2 -Wall -Wextra -Werror)
    target_link_libraries(dkc1_vita_tests PRIVATE m)
    add_test(NAME dkc1_vita_host_unit_tests COMMAND dkc1_vita_tests)

    add_executable(dkc1_vita_bench
        tests/bench_host_main.c
        ${DKC1_VITA_PORTABLE_SOURCES})
    target_include_directories(dkc1_vita_bench PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_options(dkc1_vita_bench PRIVATE -O3 -Wall -Wextra -Werror)
    target_link_libraries(dkc1_vita_bench PRIVATE m)
    add_test(NAME dkc1_vita_host_benchmark COMMAND dkc1_vita_bench 20)
endif()
