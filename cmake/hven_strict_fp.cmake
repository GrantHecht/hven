################################################################################
# The strict floating-point exception (CLAUDE.md section 7).
#
# hven compiles under one uniform flag regime, which in Release is fast-math class
# (HVEN_FP_MODE, cmake/hven_compile_options.cmake). A short, CLOSED list of translation units and
# one vendored target are the exception: their correctness arguments assume IEEE binary64
# round-to-nearest evaluation, one operation at a time, without contraction or reassociation, so
# they are compiled strict. The list is _hven_strict_fp_closed_list below; adding to it needs the
# same approval the exception itself had, except that a further certificate module of the QP
# kernel and its test file carry a standing approval (CLAUDE.md section 7); they are still
# listed here explicitly.
#
#   hven_strict_fp_options(<out-var> [GROUP])
#       The options that make a TU strict on this toolchain: /fp:strict under an MSVC-style
#       frontend, -fno-fast-math -ffp-contract=off otherwise. They are appended AFTER the
#       target's own options (source-level options come last on the compile line, and a target's
#       own options come after the directory's), so they override any fast-math flag given
#       earlier: clang's -fno-fast-math resets every fast-math sub-flag set before it.
#       De-duplication: CMake drops a repeated single option, keeping the FIRST copy. lusol-cpp
#       sets -ffp-contract=off itself, so on its target a plain list would lose our later copy
#       and leave -fno-fast-math last, whose effect on the contraction setting has differed
#       between clang versions. GROUP returns the options as one SHELL: group, which is kept
#       whole and in place; it is the form for target options. Source COMPILE_OPTIONS do not
#       accept SHELL: (it reaches the compiler verbatim) and are not de-duplicated against the
#       target's options (checked: both copies stay on the line), so sources take the plain list.
#
#   hven_strict_fp_sources(TARGET_DIRECTORY <target> SOURCES <absolute path>...)
#       Compile these sources of <target> strict, and register them for the check.
#
#   hven_strict_fp_target(<target>)
#       Compile every source of <target> strict (a vendored library), and register it.
#
#   hven_check_strict_fp()
#       The postcondition, run DEFERRED at the end of the project's top directory (after
#       tests/ has been added). It fails the configure if
#         - something is registered that is not on the closed list, or a closed-list entry
#           whose owner is configured (the library always, a test when its target exists)
#           is not registered;
#         - a registered source does not END with the strict options (each held once), or
#           carries a forbidden flag in its own COMPILE_OPTIONS or COMPILE_FLAGS;
#         - a registered library source (under src/) lacks the in-file pragmas that hold it
#           strict in the HVEN_TESTING object library, a different directory scope the source
#           property does not reach;
#         - a registered target's COMPILE_OPTIONS do not END with the strict group (held once), a library
#           it links contributes compile options (they would land after the strict ones), or one
#           of its sources carries a forbidden flag.
#       It reads back what will be on the compile line rather than trusting that the helpers
#       above were called, so a later set_source_files_properties() that replaces the property,
#       a source moved to another target, or a deleted line all trip it.
################################################################################

# The closed list. Paths are relative to the project's source directory; a target is
# "target:<name>".
set(_hven_strict_fp_closed_list
    # The exact Farkas recheck's error-free summation (the precedent).
    "src/qp/walk/exact_sum.cpp"
    # The QP kernel's certificate translation units.
    "src/qp/kernel/fp_outward.cpp"
    "src/qp/kernel/rank_certificate.cpp"
    "src/qp/kernel/descent_certificate.cpp"
    # The rank certificate's test: its case generators must give the same doubles in every
    # build and on every platform (its hash pins assert it).
    "tests/qp/test_rank_certificate.cpp"
    # The descent certificate's test, for the same reason.
    "tests/qp/test_descent_certificate.cpp"
    # The vendored sparse LU (dep/lusol-cpp), validated bit-for-bit with contraction off.
    "target:lusol"
    # The smoke test that calls it, compiled under the same regime.
    "tests/qp/test_lusol_smoke.cpp"
)

# Flags that must not appear in a registered source's or target's own options. The strict
# options come last, so a forbidden flag earlier on the line is overridden; one in these
# properties is refused anyway, because it states an intent the exception forbids.
set(_hven_strict_fp_forbidden_regex
    "(^|[ ;:])(-ffast-math|-Ofast|-ffp-contract=(fast|on|fast-honor-pragmas)|-funsafe-math-optimizations|-fassociative-math|-freciprocal-math|-fno-signed-zeros|-ffinite-math-only|-fapprox-func|-ffp-model=(fast|aggressive)|-fno-honor-nans|-fno-honor-infinities|[/-]fp:fast|/clang:-ffast-math)($|[ ;])")

function(hven_strict_fp_options out)
    if(MSVC OR (WIN32 AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"))
        set(_opts "/fp:strict")
    else()
        set(_opts "-fno-fast-math;-ffp-contract=off")
    endif()
    if("GROUP" IN_LIST ARGN)
        list(JOIN _opts " " _opts)
        set(_opts "SHELL:${_opts}")
    endif()
    set(${out} "${_opts}" PARENT_SCOPE)
endfunction()

function(hven_strict_fp_sources)
    cmake_parse_arguments(PARSE_ARGV 0 A "" "TARGET_DIRECTORY" "SOURCES")
    if(NOT A_TARGET_DIRECTORY OR NOT A_SOURCES)
        message(FATAL_ERROR "hven_strict_fp_sources: TARGET_DIRECTORY and SOURCES are required")
    endif()
    hven_strict_fp_options(_opts)
    foreach(_src IN LISTS A_SOURCES)
        if(NOT IS_ABSOLUTE "${_src}")
            message(FATAL_ERROR "hven_strict_fp_sources: ${_src} is not an absolute path")
        endif()
        set_source_files_properties("${_src}" TARGET_DIRECTORY ${A_TARGET_DIRECTORY}
            PROPERTIES COMPILE_OPTIONS "${_opts}")
        set_property(GLOBAL APPEND PROPERTY HVEN_STRICT_FP_SOURCES "${A_TARGET_DIRECTORY}|${_src}")
    endforeach()
endfunction()

function(hven_strict_fp_target target)
    hven_strict_fp_options(_opts GROUP)
    target_compile_options(${target} PRIVATE ${_opts})
    set_property(GLOBAL APPEND PROPERTY HVEN_STRICT_FP_TARGETS "${target}")
endfunction()

# <opts> must end with <strict> (a list), hold each of its entries once (an earlier copy would
# be the one de-duplication keeps), and not name a forbidden flag.
function(_hven_strict_fp_require_tail what opts strict)
    list(LENGTH strict _ns)
    list(LENGTH opts _no)
    set(_tail "")
    if(_no GREATER_EQUAL _ns)
        math(EXPR _first "${_no} - ${_ns}")
        list(SUBLIST opts ${_first} ${_ns} _tail)
    endif()
    set(_once TRUE)
    foreach(_s IN LISTS strict)
        set(_count 0)
        foreach(_o IN LISTS opts)
            if(_o STREQUAL _s)
                math(EXPR _count "${_count} + 1")
            endif()
        endforeach()
        if(NOT _count EQUAL 1)
            set(_once FALSE)
        endif()
    endforeach()
    if(NOT "${_tail}" STREQUAL "${strict}" OR NOT _once)
        message(FATAL_ERROR
            "hven: ${what} is on the strict floating-point list (CLAUDE.md section 7) but its "
            "options do not end with the strict ones '${strict}', each held once: '${opts}'. "
            "Something replaced, duplicated or appended to them; the strict options must come "
            "last.")
    endif()
    if("${opts}" MATCHES "${_hven_strict_fp_forbidden_regex}")
        message(FATAL_ERROR
            "hven: ${what} is on the strict floating-point list (CLAUDE.md section 7) but its own "
            "options name a forbidden flag ('${CMAKE_MATCH_2}'): '${opts}'.")
    endif()
endfunction()

function(_hven_strict_fp_require_no_forbidden what flags)
    if("${flags}" MATCHES "${_hven_strict_fp_forbidden_regex}")
        message(FATAL_ERROR
            "hven: ${what} is on the strict floating-point list (CLAUDE.md section 7) but carries "
            "a forbidden flag ('${CMAKE_MATCH_2}'): '${flags}'.")
    endif()
endfunction()

function(hven_check_strict_fp)
    get_property(_sources GLOBAL PROPERTY HVEN_STRICT_FP_SOURCES)
    get_property(_targets GLOBAL PROPERTY HVEN_STRICT_FP_TARGETS)
    set(_registered "")

    foreach(_entry IN LISTS _sources)
        string(REPLACE "|" ";" _pair "${_entry}")
        list(GET _pair 0 _tgt)
        list(GET _pair 1 _src)
        file(RELATIVE_PATH _rel "${PROJECT_SOURCE_DIR}" "${_src}")
        list(APPEND _registered "${_rel}")
        if(NOT TARGET ${_tgt})
            message(FATAL_ERROR "hven: strict floating-point source ${_rel} names target "
                "${_tgt}, which does not exist.")
        endif()
        get_target_property(_tsrcs ${_tgt} SOURCES)
        get_target_property(_tdir ${_tgt} SOURCE_DIR)
        set(_found FALSE)
        foreach(_s IN LISTS _tsrcs)
            if(NOT IS_ABSOLUTE "${_s}")
                set(_s "${_tdir}/${_s}")
            endif()
            if(_s STREQUAL _src)
                set(_found TRUE)
            endif()
        endforeach()
        if(NOT _found)
            message(FATAL_ERROR "hven: strict floating-point source ${_rel} is not a source of "
                "${_tgt}: the source moved, so its strict options no longer apply where it is "
                "compiled.")
        endif()
        get_source_file_property(_opts "${_src}" TARGET_DIRECTORY ${_tgt} COMPILE_OPTIONS)
        if(NOT _opts)
            set(_opts "")
        endif()
        hven_strict_fp_options(_strict)
        _hven_strict_fp_require_tail("${_rel} (target ${_tgt})" "${_opts}" "${_strict}")
        get_source_file_property(_flags "${_src}" TARGET_DIRECTORY ${_tgt} COMPILE_FLAGS)
        if(_flags)
            _hven_strict_fp_require_no_forbidden("${_rel} (target ${_tgt})" "${_flags}")
        endif()
        if(_rel MATCHES "^src/")
            file(READ "${_src}" _text)
            foreach(_p IN ITEMS "#pragma float_control(precise, on)"
                                "#pragma clang fp contract(off)"
                                "#pragma clang fp reassociate(off)")
                string(FIND "${_text}" "${_p}" _at)
                if(_at EQUAL -1)
                    message(FATAL_ERROR "hven: strict floating-point library source ${_rel} "
                        "lacks '${_p}'. The HVEN_TESTING object library compiles it in another "
                        "directory scope, where only the in-file pragmas hold it strict.")
                endif()
            endforeach()
        endif()
    endforeach()

    foreach(_tgt IN LISTS _targets)
        list(APPEND _registered "target:${_tgt}")
        get_target_property(_opts ${_tgt} COMPILE_OPTIONS)
        hven_strict_fp_options(_group GROUP)
        _hven_strict_fp_require_tail("target ${_tgt}" "${_opts}" "${_group}")
        get_target_property(_libs ${_tgt} LINK_LIBRARIES)
        if(_libs)
            foreach(_l IN LISTS _libs)
                if(TARGET ${_l})
                    get_target_property(_iopts ${_l} INTERFACE_COMPILE_OPTIONS)
                    if(_iopts)
                        message(FATAL_ERROR "hven: strict floating-point target ${_tgt} links "
                            "${_l}, which adds compile options after the strict ones: "
                            "'${_iopts}'.")
                    endif()
                endif()
            endforeach()
        endif()
        get_target_property(_tsrcs ${_tgt} SOURCES)
        get_target_property(_tdir ${_tgt} SOURCE_DIR)
        foreach(_s IN LISTS _tsrcs)
            if(NOT IS_ABSOLUTE "${_s}")
                set(_s "${_tdir}/${_s}")
            endif()
            foreach(_prop IN ITEMS COMPILE_OPTIONS COMPILE_FLAGS)
                get_source_file_property(_v "${_s}" TARGET_DIRECTORY ${_tgt} ${_prop})
                if(_v)
                    _hven_strict_fp_require_no_forbidden("${_s} (target ${_tgt})" "${_v}")
                endif()
            endforeach()
        endforeach()
    endforeach()

    # The list is closed: nothing registered beyond it, and nothing on it left out. A test
    # entry is owed only when the tests are configured.
    foreach(_r IN LISTS _registered)
        if(NOT _r IN_LIST _hven_strict_fp_closed_list)
            message(FATAL_ERROR "hven: ${_r} is compiled strict floating-point but is not on the "
                "closed list in cmake/hven_strict_fp.cmake. The list is closed (CLAUDE.md "
                "section 7): an addition needs approval.")
        endif()
    endforeach()
    foreach(_c IN LISTS _hven_strict_fp_closed_list)
        if(_c MATCHES "^tests/" AND NOT HVEN_BUILD_TESTS)
            continue()
        endif()
        if(NOT _c IN_LIST _registered)
            message(FATAL_ERROR "hven: ${_c} is on the strict floating-point list but is not "
                "compiled strict in this configuration.")
        endif()
    endforeach()
endfunction()
