################################################################################
# The strict floating-point exception (CLAUDE.md section 7).
#
# hven compiles under one uniform flag regime (HVEN_FP_MODE, cmake/hven_compile_options.cmake). Its
# default, STRICT, has no fast-math flag but leaves the compiler free to contract a product and a
# sum into one operation; SAFER_FAST is fast-math class. The exception is code whose correctness
# argument assumes IEEE binary64 round-to-nearest evaluation, one operation at a time, without
# contraction or reassociation. That code lives in the strict directories (src/strict_fp/ and
# tests/qp/strict_fp/): every .cpp under one of them is compiled strict, and nothing outside them
# is, except the vendored LU library target `lusol` and, with HVEN_WITH_SPRAL, the vendored
# targets `metis_nd` and `ssids`. Adding a file to a strict directory needs
# the same approval the exception itself had, except that a further certificate module of the QP
# kernel and its test file carry a standing approval (CLAUDE.md section 7).
#
#   hven_strict_fp_options(<out-var>)
#       The strict options as one SHELL: group: /fp:strict under an MSVC-style frontend,
#       -fno-fast-math -ffp-contract=off otherwise, followed by the frontend's no-LTO
#       option. A group is kept whole and in place:
#       CMake's de-duplication would otherwise drop a repeated single option keeping the FIRST
#       copy (lusol-cpp sets -ffp-contract=off itself), leaving -fno-fast-math last, whose
#       effect on the contraction setting has differed between clang versions.
#
#   hven_add_strict_fp_library(<name> LIKE <target> DIRECTORY <absolute dir>)
#       An OBJECT library of every .cpp under <dir>, compiled as <target>'s own sources are
#       (include directories, definitions, compile features, options and link libraries are read
#       from <target>, the link libraries as they stand at the call, without Eigen) with the strict
#       group appended to its options, so it overrides any fast-math flag given earlier: clang's
#       -fno-fast-math resets every fast-math sub-flag set before it. The caller absorbs
#       $<TARGET_OBJECTS:<name>>; the library is never linked, so it appears in no export set.
#
#   hven_strict_fp_target(<target>)
#       Compile every source of <target> strict (a vendored library), and register it.
#
#   hven_check_strict_fp()
#       The postcondition, run DEFERRED at the end of the project's top directory (after
#       tests/ has been added). It fails the configure if
#         - a strict target has lost its IPO override or its no-LTO option;
#         - a strict library's COMPILE_OPTIONS do not END with the strict group (held once), one
#           of its sources carries a forbidden flag, or a library <target> links contributes a
#           forbidden one;
#         - a source under src/strict_fp/ lacks the in-file pragmas that also hold it strict
#           under clang;
#         - hven does not absorb hven_strict_fp's objects;
#         - hven, or a <target> above, compiles a strict-directory source itself (without the
#           strict options) or gives one of its own sources the strict options;
#         - the registered vendored targets are not exactly the ones listed below, the
#           COMPILE_OPTIONS of one of them do not END with the strict group, a library it links
#           contributes compile options (they would land after the strict ones), or one of its
#           sources carries a forbidden flag.
#       It reads back what will be on the compile line rather than trusting that the helpers
#       above were called, so a replaced property or a deleted line trips it.
################################################################################

# The strict targets that are not built from a strict directory, all vendored: the sparse LU
# (dep/lusol-cpp), validated bit-for-bit with contraction off, and with HVEN_WITH_SPRAL the
# ordering (dep/metis-nd), whose orders must not depend on the compiler, and the factorization
# (dep/ssids-cpp), which places its fused operations itself and tests for NaN.
set(_hven_strict_fp_vendored_targets lusol)
if(HVEN_WITH_SPRAL)
    list(APPEND _hven_strict_fp_vendored_targets metis_nd ssids)
endif()

# Flags that must not appear in a registered source's or target's own options. The strict
# options come last, so a forbidden flag earlier on the line is overridden; one in these
# properties is refused anyway, because it states an intent the exception forbids.
set(_hven_strict_fp_forbidden_regex
    "(^|[ ;:])(-ffast-math|-Ofast|-ffp-contract=(fast|on|fast-honor-pragmas)|-funsafe-math-optimizations|-fassociative-math|-freciprocal-math|-fno-signed-zeros|-ffinite-math-only|-fapprox-func|-ffp-model=(fast|aggressive|precise)|-fno-honor-nans|-fno-honor-infinities|[/-]fp:(fast|precise|contract|except-))($|[ ;>])")
set(_hven_strict_fp_lto_regex "(^|[ \t;:\"])(-flto(=[^ \t;>\"]+)?|[/-][Gg][Ll])($|[ \t;>\"])")
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        set(_hven_strict_fp_no_lto /clang:-fno-lto)
    else()
        set(_hven_strict_fp_no_lto -fno-lto)
    endif()
endif()

function(hven_strict_fp_options out)
    if(MSVC OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        set(_opts "/fp:strict")
    else()
        set(_opts "-fno-fast-math -ffp-contract=off")
    endif()
    if(_hven_strict_fp_no_lto)
        string(APPEND _opts " ${_hven_strict_fp_no_lto}")
    endif()
    set(${out} "SHELL:${_opts}" PARENT_SCOPE)
endfunction()

set(_hven_strict_fp_ipo_properties INTERPROCEDURAL_OPTIMIZATION)
foreach(_config IN LISTS CMAKE_CONFIGURATION_TYPES CMAKE_BUILD_TYPE)
    string(TOUPPER "${_config}" _config)
    list(APPEND _hven_strict_fp_ipo_properties INTERPROCEDURAL_OPTIMIZATION_${_config})
endforeach()

function(_hven_strict_fp_disable_lto target)
    foreach(_prop IN LISTS _hven_strict_fp_ipo_properties)
        set_property(TARGET ${target} PROPERTY ${_prop} OFF)
    endforeach()
    if(_hven_strict_fp_no_lto)
        # Transitive interface options follow the target's options. Source options follow both.
        _hven_strict_fp_target_sources(_srcs ${target})
        set_property(SOURCE ${_srcs} TARGET_DIRECTORY ${target} APPEND
            PROPERTY COMPILE_OPTIONS ${_hven_strict_fp_no_lto})
    endif()
endfunction()

# <target>'s link libraries as plain names and paths, any $<BUILD_INTERFACE:...> wrapper removed
# (a wrapped list is one expression holding semicolons, so it is unwrapped on the whole string).
function(_hven_strict_fp_link_libraries out target)
    get_target_property(_libs ${target} LINK_LIBRARIES)
    if(NOT _libs)
        set(_libs "")
    endif()
    string(REGEX REPLACE "\\$<BUILD_INTERFACE:([^<>]*)>" "\\1" _libs "${_libs}")
    set(${out} "${_libs}" PARENT_SCOPE)
endfunction()

function(hven_add_strict_fp_library name)
    cmake_parse_arguments(PARSE_ARGV 1 A "" "LIKE;DIRECTORY" "")
    if(NOT A_LIKE OR NOT A_DIRECTORY)
        message(FATAL_ERROR "hven_add_strict_fp_library: LIKE and DIRECTORY are required")
    endif()
    file(GLOB_RECURSE _srcs CONFIGURE_DEPENDS "${A_DIRECTORY}/*.cpp")
    if(NOT _srcs)
        message(FATAL_ERROR "hven_add_strict_fp_library: no .cpp under ${A_DIRECTORY}")
    endif()
    list(SORT _srcs)
    hven_strict_fp_options(_strict)
    add_library(${name} OBJECT ${_srcs})
    # Eigen is left out here and below, so a strict file that includes it does not compile. Its
    # functions are inline: the linker may keep the copy another file, or a consumer, compiled
    # with fast-math.
    target_include_directories(${name} PRIVATE
        "$<FILTER:$<TARGET_PROPERTY:${A_LIKE},INCLUDE_DIRECTORIES>,EXCLUDE,/dep/eigen$>")
    target_compile_definitions(${name} PRIVATE $<TARGET_PROPERTY:${A_LIKE},COMPILE_DEFINITIONS>)
    target_compile_features(${name} PRIVATE $<TARGET_PROPERTY:${A_LIKE},COMPILE_FEATURES>)
    _hven_strict_fp_link_libraries(_libs ${A_LIKE})
    list(REMOVE_ITEM _libs Eigen3::Eigen hven_dep_eigen)
    target_link_libraries(${name} PRIVATE ${_libs})
    # Last: the strict group must end the option list.
    target_compile_options(${name} PRIVATE
        $<TARGET_PROPERTY:${A_LIKE},COMPILE_OPTIONS> ${_strict})
    _hven_strict_fp_disable_lto(${name})
    set_property(GLOBAL APPEND PROPERTY HVEN_STRICT_FP_LIBRARIES "${name}|${A_LIKE}")
endfunction()

function(hven_strict_fp_target target)
    hven_strict_fp_options(_opts)
    target_compile_options(${target} PRIVATE ${_opts})
    _hven_strict_fp_disable_lto(${target})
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
            "hven: ${what} is strict floating-point (CLAUDE.md section 7) but its "
            "options do not end with the strict ones '${strict}', each held once: '${opts}'. "
            "Something replaced, duplicated or appended to them; the strict options must come "
            "last.")
    endif()
    if("${opts}" MATCHES "${_hven_strict_fp_forbidden_regex}")
        message(FATAL_ERROR
            "hven: ${what} is strict floating-point (CLAUDE.md section 7) but its own "
            "options name a forbidden flag ('${CMAKE_MATCH_2}'): '${opts}'.")
    endif()
endfunction()

function(_hven_strict_fp_require_no_forbidden what flags)
    if("${flags}" MATCHES "${_hven_strict_fp_forbidden_regex}")
        message(FATAL_ERROR
            "hven: ${what} is strict floating-point (CLAUDE.md section 7) but carries "
            "a forbidden flag ('${CMAKE_MATCH_2}'): '${flags}'.")
    endif()
    if("${flags}" MATCHES "${_hven_strict_fp_lto_regex}")
        message(FATAL_ERROR "hven: ${what} adds an LTO flag after the strict options: '${flags}'.")
    endif()
endfunction()

# The absolute paths of <target>'s compiled sources (object-library entries left out).
function(_hven_strict_fp_target_sources out target)
    get_target_property(_tsrcs ${target} SOURCES)
    get_target_property(_tdir ${target} SOURCE_DIR)
    set(_abs "")
    foreach(_s IN LISTS _tsrcs)
        if(_s MATCHES "^\\$<")
            continue()
        endif()
        if(NOT IS_ABSOLUTE "${_s}")
            set(_s "${_tdir}/${_s}")
        endif()
        list(APPEND _abs "${_s}")
    endforeach()
    set(${out} "${_abs}" PARENT_SCOPE)
endfunction()

# No source of <target> may carry a forbidden flag in its own properties.
function(_hven_strict_fp_require_clean_sources target)
    _hven_strict_fp_target_sources(_srcs ${target})
    foreach(_s IN LISTS _srcs)
        foreach(_prop IN ITEMS COMPILE_OPTIONS COMPILE_FLAGS)
            get_source_file_property(_v "${_s}" TARGET_DIRECTORY ${target} ${_prop})
            if(_v)
                _hven_strict_fp_require_no_forbidden("${_s} (target ${target})" "${_v}")
            endif()
        endforeach()
        if(_hven_strict_fp_no_lto)
            get_source_file_property(_opts "${_s}" TARGET_DIRECTORY ${target} COMPILE_OPTIONS)
            if(NOT "${_opts}" MATCHES "(^|;)${_hven_strict_fp_no_lto}$")
                message(FATAL_ERROR "hven: strict floating-point source ${_s} in ${target} "
                    "requires ${_hven_strict_fp_no_lto} after interface options.")
            endif()
        endif()
    endforeach()
endfunction()

function(_hven_strict_fp_require_no_lto target opts)
    foreach(_prop IN LISTS _hven_strict_fp_ipo_properties)
        get_target_property(_ipo ${target} ${_prop})
        if(NOT _ipo STREQUAL "OFF")
            message(FATAL_ERROR "hven: strict floating-point target ${target} requires ${_prop}=OFF.")
        endif()
    endforeach()
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU" AND
       (NOT _hven_strict_fp_no_lto OR NOT "${opts}" MATCHES " ${_hven_strict_fp_no_lto}$"))
        message(FATAL_ERROR "hven: strict floating-point target ${target} must end its "
            "strict options with -fno-lto.")
    endif()
endfunction()

# <target> is an ordinary one: it compiles nothing from a strict directory and gives none of its
# own sources the strict options. Either would be strictness decided outside the directories.
function(_hven_strict_fp_require_ordinary target)
    _hven_strict_fp_target_sources(_srcs ${target})
    foreach(_s IN LISTS _srcs)
        file(RELATIVE_PATH _rel "${PROJECT_SOURCE_DIR}" "${_s}")
        if(_rel MATCHES "(^|/)strict_fp/")
            message(FATAL_ERROR "hven: ${_rel} is under a strict floating-point directory but "
                "target ${target} compiles it itself, without the strict options.")
        endif()
        foreach(_prop IN ITEMS COMPILE_OPTIONS COMPILE_FLAGS)
            get_source_file_property(_v "${_s}" TARGET_DIRECTORY ${target} ${_prop})
            if(_v MATCHES "-fno-fast-math|-ffp-contract=off|[/-]fp:strict")
                message(FATAL_ERROR "hven: ${_rel} (target ${target}) is given strict "
                    "floating-point options of its own ('${_v}'). Strict code lives in a strict "
                    "directory (CLAUDE.md section 7).")
            endif()
        endforeach()
    endforeach()
endfunction()

function(hven_check_strict_fp)
    get_property(_libraries GLOBAL PROPERTY HVEN_STRICT_FP_LIBRARIES)
    get_property(_targets GLOBAL PROPERTY HVEN_STRICT_FP_TARGETS)
    hven_strict_fp_options(_group)

    set(_ordinary hven)
    set(_names "")
    foreach(_entry IN LISTS _libraries)
        string(REPLACE "|" ";" _pair "${_entry}")
        list(GET _pair 0 _lib)
        list(GET _pair 1 _like)
        list(APPEND _names "${_lib}")
        list(APPEND _ordinary "${_like}")
        get_target_property(_opts ${_lib} COMPILE_OPTIONS)
        _hven_strict_fp_require_tail("target ${_lib}" "${_opts}" "${_group}")
        _hven_strict_fp_require_no_lto(${_lib} "${_opts}")
        _hven_strict_fp_require_clean_sources(${_lib})
        # A dependency's interface options land after the target's own, the strict group
        # included.
        _hven_strict_fp_link_libraries(_deps ${_lib})
        foreach(_d IN LISTS _deps)
            if(TARGET ${_d})
                get_target_property(_iopts ${_d} INTERFACE_COMPILE_OPTIONS)
                if(_iopts)
                    _hven_strict_fp_require_no_forbidden("${_d}, linked by ${_lib}," "${_iopts}")
                endif()
            endif()
        endforeach()
        _hven_strict_fp_target_sources(_srcs ${_lib})
        foreach(_src IN LISTS _srcs)
            file(RELATIVE_PATH _rel "${PROJECT_SOURCE_DIR}" "${_src}")
            if(_rel MATCHES "^src/")
                file(READ "${_src}" _text)
                foreach(_p IN ITEMS "#pragma float_control(precise, on)"
                                    "#pragma clang fp contract(off)"
                                    "#pragma clang fp reassociate(off)")
                    string(FIND "${_text}" "${_p}" _at)
                    if(_at EQUAL -1)
                        message(FATAL_ERROR "hven: strict floating-point library source ${_rel} "
                            "lacks '${_p}'.")
                    endif()
                endforeach()
            endif()
        endforeach()
    endforeach()

    if(NOT "hven_strict_fp" IN_LIST _names)
        message(FATAL_ERROR "hven: the strict floating-point library hven_strict_fp was not "
            "declared.")
    endif()
    get_target_property(_hsrcs hven SOURCES)
    if(NOT "$<TARGET_OBJECTS:hven_strict_fp>" IN_LIST _hsrcs)
        message(FATAL_ERROR "hven: the hven target does not absorb the objects of "
            "hven_strict_fp.")
    endif()

    list(REMOVE_DUPLICATES _ordinary)
    foreach(_t IN LISTS _ordinary)
        _hven_strict_fp_require_ordinary(${_t})
    endforeach()

    if(NOT "${_targets}" STREQUAL "${_hven_strict_fp_vendored_targets}")
        message(FATAL_ERROR "hven: the vendored targets compiled strict floating-point are "
            "'${_targets}', not '${_hven_strict_fp_vendored_targets}' (CLAUDE.md section 7).")
    endif()
    foreach(_tgt IN LISTS _targets)
        get_target_property(_opts ${_tgt} COMPILE_OPTIONS)
        _hven_strict_fp_require_tail("target ${_tgt}" "${_opts}" "${_group}")
        _hven_strict_fp_require_no_lto(${_tgt} "${_opts}")
        _hven_strict_fp_link_libraries(_libs ${_tgt})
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
        _hven_strict_fp_require_clean_sources(${_tgt})
    endforeach()
endfunction()
