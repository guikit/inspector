cmake_minimum_required(VERSION 3.21)
project(guikit_inspector VERSION 1.0.0 LANGUAGES CXX)

if (PROJECT_IS_TOP_LEVEL)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    if (NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
    endif()
    if (MSVC)
        add_compile_options(/utf-8 /Zc:__cplusplus /MP)
    endif()
endif()

option(GUIKIT_INSPECTOR_BUILD_TESTS "Build GuiKit Inspector unit tests" ${PROJECT_IS_TOP_LEVEL})
option(GUIKIT_INSPECTOR_INSTALL "Enable CMake install targets for guikit_inspector" ${PROJECT_IS_TOP_LEVEL})
option(GUIKIT_INSPECTOR_WITH_ARCHIVE "Enable keel::archive format support (.zip/.tar/.tar.gz/.tar.lz4/.tar.xz/.7z)" ON)
option(GUIKIT_INSPECTOR_WITH_FIGFILE "Enable keel::figfile format support (MATLAB .fig HG1/HG2)" ON)
option(GUIKIT_INSPECTOR_WITH_XML "Enable keel::xml format support (XML/SVG/BPMN)" ON)
option(GUIKIT_INSPECTOR_WITH_IMAGEFILE "Enable keel::imagefile format support (PNG/JPEG/TIFF/WebP/BMP/GIF)" ON)
option(GUIKIT_INSPECTOR_WITH_MATFILE "Enable keel::matfile format support (MAT v4/v6/v7/v7.3)" ON)
option(GUIKIT_INSPECTOR_WITH_HDF5 "Enable keel::hdf5 format support (HDF5 / NDE)" ON)
option(GUIKIT_INSPECTOR_WITH_AUDIOFILE "Enable keel::audiofile format support (WAV/FLAC/MP3/AIFF/CAF)" ON)
option(GUIKIT_INSPECTOR_WITH_DICOM "Enable keel::dicom format support (DICOM medical/industrial)" ON)
option(GUIKIT_INSPECTOR_WITH_CSV "Enable keel::csv format support (CSV/TSV)" ON)
option(GUIKIT_INSPECTOR_WITH_XLS "Enable keel::xls format support (XLS/XLSX)" ON)
if (EMSCRIPTEN)
    set(_GUIKIT_INSPECTOR_DEFAULT_AUDIODEVICE OFF)
else()
    set(_GUIKIT_INSPECTOR_DEFAULT_AUDIODEVICE ON)
endif()
option(GUIKIT_INSPECTOR_WITH_AUDIODEVICE "Enable keel::audiodevice live audio preview playback" ${_GUIKIT_INSPECTOR_DEFAULT_AUDIODEVICE})

if (GUIKIT_INSPECTOR_BUILD_TESTS)
    enable_testing()
endif()

if (NOT TARGET guikit::core)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../guikit/CMakeLists.txt")
        add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../guikit" "${CMAKE_CURRENT_BINARY_DIR}/guikit" EXCLUDE_FROM_ALL)
    elseif (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/guikit/CMakeLists.txt")
        add_subdirectory(third_party/guikit EXCLUDE_FROM_ALL)
    else()
        find_package(guikit REQUIRED)
    endif()
endif()

if (NOT TARGET guikit::signal)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../signal/CMakeLists.txt")
        add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../signal" "${CMAKE_CURRENT_BINARY_DIR}/signal" EXCLUDE_FROM_ALL)
    elseif (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/signal/CMakeLists.txt")
        add_subdirectory(third_party/signal EXCLUDE_FROM_ALL)
    else()
        find_package(guikit_signal REQUIRED)
    endif()
endif()

if (NOT TARGET guikit::plot)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../plot/CMakeLists.txt")
        add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../plot" "${CMAKE_CURRENT_BINARY_DIR}/plot" EXCLUDE_FROM_ALL)
    elseif (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/plot/CMakeLists.txt")
        add_subdirectory(third_party/plot EXCLUDE_FROM_ALL)
    else()
        find_package(guikit_plot REQUIRED)
    endif()
endif()

set(_INSPECTOR_FREESTANDING OFF)
if (KEEL_FREESTANDING OR CMAKE_SYSTEM_NAME STREQUAL "Generic")
    set(_INSPECTOR_FREESTANDING ON)
endif()

macro(_guikit_inspector_try_keel OPT_VAR TARGET_ALIAS PKG_NAME REL_NAME BUILD_TESTS_VAR)
    set(_HAVE_${REL_NAME} OFF)
    if (${OPT_VAR})
        if (TARGET ${TARGET_ALIAS})
            set(_HAVE_${REL_NAME} ON)
        elseif (NOT _INSPECTOR_FREESTANDING)
            foreach(_CAND_DIR
                "${CMAKE_CURRENT_SOURCE_DIR}/third_party/${REL_NAME}"
                "${CMAKE_CURRENT_SOURCE_DIR}/../../keelcpp/${REL_NAME}"
                "${CMAKE_CURRENT_SOURCE_DIR}/../../../keelcpp/${REL_NAME}"
            )
                if (EXISTS "${_CAND_DIR}/CMakeLists.txt")
                    set(${BUILD_TESTS_VAR} OFF)
                    set(KEEL_HDF5_BUILD_BENCHMARKS OFF)
                    add_subdirectory("${_CAND_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/keel_${REL_NAME}" EXCLUDE_FROM_ALL)
                    break()
                endif()
            endforeach()
            if (NOT TARGET ${TARGET_ALIAS})
                find_package(${PKG_NAME} QUIET CONFIG)
            endif()
            if (TARGET ${TARGET_ALIAS})
                set(_HAVE_${REL_NAME} ON)
            endif()
        endif()
    endif()
endmacro()

_guikit_inspector_try_keel(GUIKIT_INSPECTOR_WITH_ARCHIVE     keel::archive     keel_archive     archive     KEEL_ARCHIVE_BUILD_TESTS)
_guikit_inspector_try_keel(GUIKIT_INSPECTOR_WITH_IMAGEFILE   keel::imagefile   keel_imagefile   imagefile   KEEL_IMAGEFILE_BUILD_TESTS)
_guikit_inspector_try_keel(GUIKIT_INSPECTOR_WITH_HDF5        keel::hdf5        keel_hdf5        hdf5        KEEL_HDF5_BUILD_TESTS)
_guikit_inspector_try_keel(GUIKIT_INSPECTOR_WITH_MATFILE     keel::matfile     keel_matfile     matfile     KEEL_MATFILE_BUILD_TESTS)
_guikit_inspector_try_keel(GUIKIT_INSPECTOR_WITH_FIGFILE     keel::figfile     keel_figfile     figfile     KEEL_FIGFILE_BUILD_TESTS)
_guikit_inspector_try_keel(GUIKIT_INSPECTOR_WITH_XML         keel::xml         keel_xml         xml         KEEL_XML_BUILD_TESTS)
_guikit_inspector_try_keel(GUIKIT_INSPECTOR_WITH_AUDIOFILE   keel::audiofile   keel_audiofile   audiofile   KEEL_AUDIOFILE_BUILD_TESTS)
_guikit_inspector_try_keel(GUIKIT_INSPECTOR_WITH_DICOM       keel::dicom       keel_dicom       dicom       KEEL_DICOM_BUILD_TESTS)
_guikit_inspector_try_keel(GUIKIT_INSPECTOR_WITH_CSV         keel::csv         keel_csv         csv         KEEL_CSV_BUILD_TESTS)
_guikit_inspector_try_keel(GUIKIT_INSPECTOR_WITH_XLS         keel::xls         keel_xls         xls         KEEL_XLS_BUILD_TESTS)
_guikit_inspector_try_keel(GUIKIT_INSPECTOR_WITH_AUDIODEVICE keel::audiodevice keel_audiodevice audiodevice KEEL_AUDIODEVICE_BUILD_TESTS)

if (TARGET keel_hdf5 AND TARGET hwy)
    get_target_property(_HWY_INC hwy INTERFACE_INCLUDE_DIRECTORIES)
    if (_HWY_INC)
        target_include_directories(keel_hdf5 SYSTEM PRIVATE ${_HWY_INC})
    endif()
endif()

set(GUIKIT_INSPECTOR_SOURCES
    src/guikit/inspector/inspect_types.cpp
    src/guikit/inspector/inspect_text_session.cpp
    src/guikit/inspector/in_memory_inspect_source.cpp
    src/guikit/inspector/file_inspect_source.cpp
    src/guikit/inspector/formats/format_hex.cpp
    src/guikit/inspector/formats/format_archive.cpp
    src/guikit/inspector/formats/format_fig.cpp
    src/guikit/inspector/formats/format_mat.cpp
    src/guikit/inspector/formats/format_hdf5.cpp
    src/guikit/inspector/formats/format_json_xml.cpp
    src/guikit/inspector/formats/format_table.cpp
    src/guikit/inspector/formats/format_media_dicom.cpp
    src/guikit/inspector/formats/format_text.cpp
    src/guikit/inspector/container_inspector.cpp
    src/guikit/inspector/tensor_inspector.cpp
    src/guikit/inspector/signal_inspector.cpp
    src/guikit/inspector/image_inspector.cpp
    src/guikit/inspector/dicom_inspector.cpp
    src/guikit/inspector/figure_inspector.cpp
    src/guikit/inspector/text_inspector.cpp
    src/guikit/inspector/markdown_inspector.cpp
    src/guikit/inspector/hex_inspector.cpp
    src/guikit/inspector/data_inspector.cpp
    src/guikit/inspector/inspector_modal.cpp
)

add_library(guikit_inspector STATIC ${GUIKIT_INSPECTOR_SOURCES})
add_library(guikit::inspector ALIAS guikit_inspector)
set_target_properties(guikit_inspector PROPERTIES EXPORT_NAME inspector)

target_compile_features(guikit_inspector PUBLIC cxx_std_20)
target_include_directories(guikit_inspector
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(guikit_inspector PUBLIC guikit::core guikit::signal guikit::plot)

if (TARGET keel::json)
    target_link_libraries(guikit_inspector PRIVATE $<BUILD_INTERFACE:keel::json>)
endif()

set(_INSPECTOR_GUIDELINE_ROOTS "")
macro(_guikit_inspector_bind_priv FLAG_VAR TARGET_ALIAS DEF_NAME)
    if (${FLAG_VAR} AND TARGET ${TARGET_ALIAS})
        target_link_libraries(guikit_inspector PRIVATE $<BUILD_INTERFACE:${TARGET_ALIAS}>)
        target_compile_definitions(guikit_inspector PRIVATE ${DEF_NAME}=1)
    endif()
endmacro()

_guikit_inspector_bind_priv(_HAVE_archive     keel::archive     GUIKIT_INSPECTOR_HAS_ARCHIVE)
_guikit_inspector_bind_priv(_HAVE_imagefile   keel::imagefile   GUIKIT_INSPECTOR_HAS_IMAGEFILE)
_guikit_inspector_bind_priv(_HAVE_hdf5        keel::hdf5        GUIKIT_INSPECTOR_HAS_HDF5)
_guikit_inspector_bind_priv(_HAVE_matfile     keel::matfile     GUIKIT_INSPECTOR_HAS_MATFILE)
_guikit_inspector_bind_priv(_HAVE_figfile     keel::figfile     GUIKIT_INSPECTOR_HAS_FIGFILE)
_guikit_inspector_bind_priv(_HAVE_xml         keel::xml         GUIKIT_INSPECTOR_HAS_XML)
_guikit_inspector_bind_priv(_HAVE_audiofile   keel::audiofile   GUIKIT_INSPECTOR_HAS_AUDIOFILE)
_guikit_inspector_bind_priv(_HAVE_dicom       keel::dicom       GUIKIT_INSPECTOR_HAS_DICOM)
_guikit_inspector_bind_priv(_HAVE_csv         keel::csv         GUIKIT_INSPECTOR_HAS_CSV)
_guikit_inspector_bind_priv(_HAVE_xls         keel::xls         GUIKIT_INSPECTOR_HAS_XLS)
_guikit_inspector_bind_priv(_HAVE_audiodevice keel::audiodevice GUIKIT_INSPECTOR_HAS_AUDIODEVICE)

foreach(_DEP_TGT guikit::signal guikit::plot guikit::sw)
    if (TARGET ${_DEP_TGT})
        get_target_property(_SIG_INCS ${_DEP_TGT} INTERFACE_INCLUDE_DIRECTORIES)
        foreach(_SINC IN LISTS _SIG_INCS)
            string(REGEX REPLACE "^\\$<BUILD_INTERFACE:([^>]+)>$" "\\1" _SINC_CLEAN "${_SINC}")
            if (NOT _SINC_CLEAN MATCHES "^\\$<" AND EXISTS "${_SINC_CLEAN}")
                list(APPEND _INSPECTOR_GUIDELINE_ROOTS "${_SINC_CLEAN}")
            endif()
        endforeach()
    endif()
endforeach()

if (COMMAND guikit_enforce_guidelines AND COMMAND keel_enforce_guidelines)
    guikit_enforce_guidelines(guikit_inspector
        HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include"
        ALLOWED_INCLUDE_ROOTS ${_INSPECTOR_GUIDELINE_ROOTS}
        STANDALONE_HEADERS ${GUIKIT_INSPECTOR_BUILD_TESTS}
        TEST_NAME guikit_inspector_header_purity_scan
    )
endif()

get_target_property(_INSPECTOR_CORE_IMPORTED guikit::core IMPORTED)
get_target_property(_INSPECTOR_SIG_IMPORTED guikit::signal IMPORTED)
get_target_property(_INSPECTOR_PLOT_IMPORTED guikit::plot IMPORTED)
if (GUIKIT_INSPECTOR_INSTALL AND _INSPECTOR_CORE_IMPORTED AND _INSPECTOR_SIG_IMPORTED AND _INSPECTOR_PLOT_IMPORTED)
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)

    install(TARGETS guikit_inspector
        EXPORT guikitInspectorTargets
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    )
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/guikit"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    )
    install(EXPORT guikitInspectorTargets
        FILE guikitInspectorTargets.cmake
        NAMESPACE guikit::
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/guikit_inspector"
    )
    configure_package_config_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/guikit_inspectorConfig.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/guikit_inspectorConfig.cmake"
        INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/guikit_inspector"
    )
    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/guikit_inspectorConfigVersion.cmake"
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMajorVersion
    )
    install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/guikit_inspectorConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/guikit_inspectorConfigVersion.cmake"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/guikit_inspector"
    )
endif()

if (GUIKIT_INSPECTOR_BUILD_TESTS)
    add_executable(test_inspector
        tests/test_inspector.cpp
    )
    target_link_libraries(test_inspector PRIVATE guikit::inspector)
    if (TARGET guikit::sw)
        target_link_libraries(test_inspector PRIVATE guikit::sw)
        target_compile_definitions(test_inspector PRIVATE TEST_INSPECTOR_HAS_SW=1)
    endif()
    if (TARGET keel::archive)
        target_link_libraries(test_inspector PRIVATE keel::archive)
        target_compile_definitions(test_inspector PRIVATE TEST_INSPECTOR_HAS_ARCHIVE=1)
    endif()
    if (TARGET keel::figfile)
        target_link_libraries(test_inspector PRIVATE keel::figfile)
        target_compile_definitions(test_inspector PRIVATE TEST_INSPECTOR_HAS_FIGFILE=1)
    endif()
    if (TARGET keel::xml)
        target_link_libraries(test_inspector PRIVATE keel::xml)
        target_compile_definitions(test_inspector PRIVATE TEST_INSPECTOR_HAS_XML=1)
    endif()
    if (TARGET keel::matfile)
        target_link_libraries(test_inspector PRIVATE keel::matfile)
        target_compile_definitions(test_inspector PRIVATE TEST_INSPECTOR_HAS_MATFILE=1)
    endif()
    if (TARGET keel::hdf5)
        target_link_libraries(test_inspector PRIVATE keel::hdf5)
        target_compile_definitions(test_inspector PRIVATE TEST_INSPECTOR_HAS_HDF5=1)
    endif()
    if (TARGET keel::dicom)
        target_link_libraries(test_inspector PRIVATE keel::dicom)
        target_compile_definitions(test_inspector PRIVATE TEST_INSPECTOR_HAS_DICOM=1)
    endif()
    if (TARGET keel::imagefile)
        target_link_libraries(test_inspector PRIVATE keel::imagefile)
        target_compile_definitions(test_inspector PRIVATE TEST_INSPECTOR_HAS_IMAGEFILE=1)
    endif()
    if (TARGET keel::audiofile)
        target_link_libraries(test_inspector PRIVATE keel::audiofile)
        target_compile_definitions(test_inspector PRIVATE TEST_INSPECTOR_HAS_AUDIOFILE=1)
    endif()
    if (COMMAND guikit_enforce_guidelines)
        guikit_enforce_guidelines(test_inspector
            ALLOWED_INCLUDE_ROOTS ${_INSPECTOR_GUIDELINE_ROOTS}
        )
    endif()
    add_test(NAME inspector COMMAND test_inspector)
endif()
