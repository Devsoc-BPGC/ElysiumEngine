# ==============================================================================
#  Shared dependency resolution (LIBDIR -> find_package -> FetchContent)
# ==============================================================================

if(ELYSIUM_LIBDIR AND EXISTS "${ELYSIUM_LIBDIR}")
    message(STATUS "Using ELYSIUM_LIBDIR: ${ELYSIUM_LIBDIR}")
    list(PREPEND CMAKE_PREFIX_PATH
        "${ELYSIUM_LIBDIR}/sfml"
        "${ELYSIUM_LIBDIR}/spdlog"
        "${ELYSIUM_LIBDIR}/yaml-cpp"
        "${ELYSIUM_LIBDIR}"
    )
elseif(ELYSIUM_LIBDIR)
    message(WARNING "ELYSIUM_LIBDIR is set to '${ELYSIUM_LIBDIR}', but the directory does not exist.")
endif()

# --- 1. Resolve SFML 3.x ---
find_package(SFML 3 COMPONENTS Graphics Window System Audio QUIET)

if(NOT SFML_FOUND)
    message(STATUS "SFML 3 not found via find_package; falling back to FetchContent (3.1.0)")
    include(FetchContent)

    set(SFML_BUILD_EXAMPLES      OFF CACHE BOOL "" FORCE)
    set(SFML_BUILD_TEST_PROGRAMS OFF CACHE BOOL "" FORCE)
    set(SFML_BUILD_DOC           OFF CACHE BOOL "" FORCE)
    set(SFML_INSTALL             OFF CACHE BOOL "" FORCE)
    set(SFML_BUILD_NETWORK       OFF CACHE BOOL "" FORCE)
    set(SFML_BUILD_AUDIO         ON  CACHE BOOL "" FORCE)

    FetchContent_Declare(
        SFML
        GIT_REPOSITORY https://github.com/SFML/SFML.git
        GIT_TAG        3.1.0
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(SFML)
else()
    message(STATUS "Found SFML ${SFML_VERSION} via find_package")
endif()

# --- 2. Resolve spdlog ---
find_package(spdlog QUIET)

if(NOT spdlog_FOUND)
    message(STATUS "spdlog not found via find_package; falling back to FetchContent (v1.15.3)")
    include(FetchContent)

    set(SPDLOG_FMT_EXTERNAL  OFF CACHE BOOL "" FORCE)
    set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
    set(SPDLOG_BUILD_TESTS   OFF CACHE BOOL "" FORCE)
    set(SPDLOG_INSTALL       OFF CACHE BOOL "" FORCE)
    set(SPDLOG_BUILD_SHARED  OFF CACHE BOOL "" FORCE)

    FetchContent_Declare(
        spdlog
        GIT_REPOSITORY https://github.com/gabime/spdlog.git
        GIT_TAG        v1.15.3
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(spdlog)
else()
    message(STATUS "Found spdlog ${spdlog_VERSION} via find_package")
endif()

# --- 3. Resolve yaml-cpp ---
find_package(yaml-cpp QUIET)

if(NOT yaml-cpp_FOUND)
    message(STATUS "yaml-cpp not found via find_package; falling back to FetchContent (0.8.0)")
    include(FetchContent)

    set(YAML_CPP_BUILD_TOOLS   OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_BUILD_TESTS   OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_BUILD_CONTRIB OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_INSTALL       OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_FORMAT_SOURCE OFF CACHE BOOL "" FORCE)
    set(YAML_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

    set(_elysium_had_policy_min FALSE)
    if(DEFINED CMAKE_POLICY_VERSION_MINIMUM)
        set(_elysium_had_policy_min TRUE)
        set(_elysium_prev_policy_min "${CMAKE_POLICY_VERSION_MINIMUM}")
    endif()
    set(CMAKE_POLICY_VERSION_MINIMUM "3.5")

    FetchContent_Declare(
        yaml-cpp
        GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
        GIT_TAG        0.8.0
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(yaml-cpp)

    if(_elysium_had_policy_min)
        set(CMAKE_POLICY_VERSION_MINIMUM "${_elysium_prev_policy_min}")
    else()
        unset(CMAKE_POLICY_VERSION_MINIMUM)
    endif()

    if(TARGET yaml-cpp AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        # yaml-cpp 0.8.0 omits <cstdint> in emitterutils.cpp on newer libstdc++/GCC
        target_compile_options(yaml-cpp PRIVATE -include cstdint)
    endif()
else()
    message(STATUS "Found yaml-cpp ${yaml-cpp_VERSION} via find_package")
endif()

if(TARGET yaml-cpp AND NOT TARGET yaml-cpp::yaml-cpp)
    add_library(yaml-cpp::yaml-cpp ALIAS yaml-cpp)
endif()
