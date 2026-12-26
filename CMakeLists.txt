cmake_minimum_required(VERSION 3.15)
project(XIA2tree VERSION 1.9.1 LANGUAGES C CXX)

# Default to the project version when git information is unavailable
set(FULL_VERSION "${PROJECT_VERSION}")

# Every target, the user sort plugins included, is C++20 (this used to come from ROOT's targets).
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Other projects can use the sort as a library: add this repository with add_subdirectory,
# FetchContent or CPM, and link to OCL::Sort. They get only the libraries by default.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(XIA2TREE_IS_MAIN_PROJECT ON)
else()
    set(XIA2TREE_IS_MAIN_PROJECT OFF)
endif()
option(XIA2TREE_BUILD_PROGRAMS "Build the programs and the example plugins, and make packages" ${XIA2TREE_IS_MAIN_PROJECT})
option(ENABLE_TESTS "Build and register tests" OFF)
option(ENABLE_SANITIZERS "Enable all sanetizers on binary" OFF)

include(cmake/CPM.cmake)
include(cmake/GitVersion.cmake)
get_version_from_git()

# PackageProject.cmake will be used to make our target installable
CPMAddPackage("gh:TheLartians/PackageProject.cmake@1.13.0")

find_package(Threads REQUIRED)
# NoROOTo writes the output file (tree, metadata and histograms); ROOT is not needed.
# Added before Histogram, which uses the same version.
# To build against local checkouts, configure with -DCPM_NoROOTo_SOURCE=/path/to/NoROOTo
# and -DCPM_Histogram_SOURCE=/path/to/Histogram.
CPMAddPackage(
        NAME NoROOTo
        VERSION 0.5.1
        GITHUB_REPOSITORY vetlewi/NoROOTo
        GIT_TAG v0.5.1
)

CPMAddPackage(
        NAME Histogram
        VERSION 4.1.0
        GITHUB_REPOSITORY vetlewi/Histogram
        GIT_TAG v4.1.0
)

add_library(structopt INTERFACE)
target_include_directories(structopt
    INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/include/third_party
)

CPMAddPackage(
        NAME indicators
        GITHUB_REPOSITORY p-ranav/indicators
        #VERSION 2.3
        GIT_TAG 3872f37abd90d7557bac5f834bfb45bd6c75259a
        OPTIONS "INDICATORS_BUILD_TESTS OFF" "INDICATORS_SAMPLES OFF" "INDICATORS_DEMO OFF"
)

if(NOT TARGET yaml-cpp::yaml-cpp) # a project that uses this one may have it already
    CPMAddPackage(
            NAME yaml-cpp
            GITHUB_REPOSITORY jbeder/yaml-cpp
            GIT_TAG 56e3bb550c91fd7005566f19c079cb7a503223cf
    )
endif()

CPMAddPackage(
        NAME magic_enum
        GITHUB_REPOSITORY Neargye/magic_enum
        VERSION 0.9.6
)

CPMAddPackage(
        NAME hwinfo
        GITHUB_REPOSITORY lfreist/hwinfo
        GIT_TAG 88c5072c4a137d54e94c7e712ae28ac284f1dd9b # tag c++17
        # Only the components MetadataWriter uses (CPU, RAM, OS) are built.
        OPTIONS "HWINFO_SHARED OFF" "HWINFO_STATIC ON"
                "HWINFO_BATTERY OFF" "HWINFO_DISK OFF" "HWINFO_GPU OFF"
                "HWINFO_MAINBOARD OFF" "HWINFO_NETWORK OFF"
                "BUILD_EXAMPLES OFF" "BUILD_TESTING OFF"
)
set_target_properties(hwinfo_cpu hwinfo_os hwinfo_ram PROPERTIES POSITION_INDEPENDENT_CODE ON)

CPMAddPackage(
        NAME cmake-scripts
        GITHUB_REPOSITORY StableCoder/cmake-scripts
        GIT_TAG 003c241725972de76e87afc0986209829b9a7d4f
)

### Generate version file ###
configure_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/include/version.h.in
        ${CMAKE_CURRENT_BINARY_DIR}/version.h
)

add_library(XIAfuncs
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Format/event.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Format/TDRParser.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tasks/Buffer.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tasks/Calibrator.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tasks/Singles.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tasks/Sort.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tasks/Coincidence.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tasks/ParticleAnalysis.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tasks/StepTask.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tasks/Splitter.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tasks/TDRReader.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tasks/Trigger.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tasks/XIAReader.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/RootInterface/MetadataWriter.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/RootInterface/TTreeManager.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/PhysicalParam/ConfigManager.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/PhysicalParam/ParticleRange.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/PhysicalParam/XIA_CFD.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tools/CommandLineInterface.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tools/MemoryMap.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tools/ProgressUI.cpp
)
set_target_properties(XIAfuncs PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(XIAfuncs
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/include/Format
        ${CMAKE_CURRENT_SOURCE_DIR}/include/PhysicalParam
        ${CMAKE_CURRENT_SOURCE_DIR}/include/RootInterface
        ${CMAKE_CURRENT_SOURCE_DIR}/include/Tasks
        ${CMAKE_CURRENT_SOURCE_DIR}/include/Tools
    PRIVATE
        ${CMAKE_CURRENT_BINARY_DIR}
)

add_library(metadatawriter
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tools/Metadata.cpp
)
set_target_properties(metadatawriter PROPERTIES CXX_STANDARD 20 POSITION_INDEPENDENT_CODE ON)
target_include_directories(metadatawriter
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/include/Tools
)
target_link_libraries(metadatawriter PUBLIC lfreist-hwinfo::hwinfo)
add_library(OCL::metadatawriter ALIAS metadatawriter)

add_library(UserSort
        ${CMAKE_CURRENT_SOURCE_DIR}/src/UserSort/DynamicLibrary.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/UserSort/UserSortManager.cpp)

target_include_directories(UserSort
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include/UserSort
)

target_link_libraries(UserSort PRIVATE XIAfuncs)

set_target_properties(UserSort PROPERTIES CXX_STANDARD 20)
set_target_properties(UserSort PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_library(OCL::UserSort ALIAS UserSort)

set_target_properties(XIAfuncs PROPERTIES CXX_STANDARD 20 POSITION_INDEPENDENT_CODE ON)
target_link_libraries(XIAfuncs
    PUBLIC
        OCL::Histogram
        OCL::UserSort
        OCL::metadatawriter
        NoROOTo::NoROOTo
        indicators::indicators
        structopt
        yaml-cpp::yaml-cpp
        magic_enum::magic_enum
)

# The sort: Task::Pipeline, and everything it needs.
add_library(XIA2treeSort ${CMAKE_CURRENT_SOURCE_DIR}/src/Tasks/Pipeline.cpp)
set_target_properties(XIA2treeSort PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(XIA2treeSort PUBLIC UserSort XIAfuncs OCL::Histogram)
target_compile_features(XIA2treeSort PUBLIC cxx_std_20)
add_library(OCL::Sort ALIAS XIA2treeSort)

if(XIA2TREE_BUILD_PROGRAMS)

add_library(ParticleCoincidenceSort MODULE ParticleCoincidenceSort.cpp)
set_target_properties(ParticleCoincidenceSort PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(ParticleCoincidenceSort PUBLIC OCL::UserSort)

add_library(Co60CoincidenceSort MODULE Co60_coincidence_sort.cpp)
set_target_properties(Co60CoincidenceSort PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(Co60CoincidenceSort PUBLIC OCL::UserSort)

add_library(TimingInvestigation MODULE TimingInvestigation.cpp)
set_target_properties(TimingInvestigation PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(TimingInvestigation PUBLIC OCL::UserSort)

target_link_libraries(ParticleCoincidenceSort PRIVATE OCL::Histogram XIAfuncs UserSort)
target_link_libraries(Co60CoincidenceSort PRIVATE OCL::Histogram XIAfuncs UserSort)
target_link_libraries(TimingInvestigation PRIVATE OCL::Histogram XIAfuncs UserSort)

add_executable(XIA2tree main.cpp)
set_target_properties(XIA2tree PROPERTIES CXX_STANDARD 20 POSITION_INDEPENDENT_CODE ON)
target_link_libraries(XIA2tree PRIVATE OCL::Sort)
add_dependencies(XIA2tree ParticleCoincidenceSort)

add_executable(FileInspector FileInspector.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Format/TDRParser.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Tools/MemoryMap.cpp)
target_include_directories(FileInspector
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/include/Format
        ${CMAKE_CURRENT_SOURCE_DIR}/include/Tools
    PRIVATE
        ${CMAKE_CURRENT_BINARY_DIR}
)
set_target_properties(FileInspector PROPERTIES CXX_STANDARD 20)


# Install rules and the .deb/.rpm packages
include(cmake/Packaging.cmake)

endif() # XIA2TREE_BUILD_PROGRAMS

if(ENABLE_TESTS)
    enable_testing()
    add_subdirectory(test)
endif()
