# Install rules for XIA2tree's own files, and CPack settings for the .deb and .rpm packages.
#
# Everything is in the install component "xia2tree". The CPM dependencies are linked statically
# and have install rules of their own (headers, static libraries); packaging only this component
# keeps those files out of the packages.

include(GNUInstallDirs)

set(XIA2TREE_DOCDIR "${CMAKE_INSTALL_DATAROOTDIR}/doc/xia2tree")

install(TARGETS XIA2tree
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT xia2tree
)
install(FILES
        ${PROJECT_SOURCE_DIR}/resources/zrange_p.dat
        ${PROJECT_SOURCE_DIR}/resources/zrange_d.dat
        ${PROJECT_SOURCE_DIR}/resources/zrange_t.dat
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/xia2tree COMPONENT xia2tree
)
install(FILES
        ${PROJECT_SOURCE_DIR}/LICENSE
        ${PROJECT_SOURCE_DIR}/README.md
        ${PROJECT_SOURCE_DIR}/CITATION.cff
    DESTINATION ${XIA2TREE_DOCDIR} COMPONENT xia2tree
)
install(DIRECTORY ${PROJECT_SOURCE_DIR}/docs
    DESTINATION ${XIA2TREE_DOCDIR} COMPONENT xia2tree
    FILES_MATCHING PATTERN "*.md"
)
# The licences of the libraries linked into the binary must follow it.
foreach(dependency IN ITEMS NoROOTo Histogram indicators yaml-cpp magic_enum hwinfo)
    install(FILES ${${dependency}_SOURCE_DIR}/LICENSE
        DESTINATION ${XIA2TREE_DOCDIR}/third_party
        RENAME LICENSE.${dependency}
        COMPONENT xia2tree
    )
endforeach()

# ---- CPack ----

# Commits after a tag get e.g. 1.9.0+git2.d7dcc46, which sorts between 1.9.0 and 1.9.1.
set(XIA2TREE_PACKAGE_VERSION "${PROJECT_VERSION}")
if("${GIT_DESCRIBE}" MATCHES "-([0-9]+)-g([0-9a-f]+)$")
    string(APPEND XIA2TREE_PACKAGE_VERSION "+git${CMAKE_MATCH_1}.${CMAKE_MATCH_2}")
endif()

# The distribution we are building on decides the package format.
set(DISTRO_ID "")
set(DISTRO_LIKE "")
set(DISTRO_VERSION "")
if(EXISTS /etc/os-release)
    file(STRINGS /etc/os-release OS_RELEASE)
    foreach(line IN LISTS OS_RELEASE)
        if(line MATCHES "^(ID|ID_LIKE|VERSION_ID)=\"?([^\"]*)\"?$")
            if(CMAKE_MATCH_1 STREQUAL "ID")
                set(DISTRO_ID "${CMAKE_MATCH_2}")
            elseif(CMAKE_MATCH_1 STREQUAL "ID_LIKE")
                set(DISTRO_LIKE "${CMAKE_MATCH_2}")
            else()
                set(DISTRO_VERSION "${CMAKE_MATCH_2}")
            endif()
        endif()
    endforeach()
endif()

if(NOT CPACK_GENERATOR)
    if("${DISTRO_ID} ${DISTRO_LIKE}" MATCHES "debian|ubuntu")
        set(CPACK_GENERATOR DEB)
    elseif("${DISTRO_ID} ${DISTRO_LIKE}" MATCHES "fedora|rhel|centos")
        set(CPACK_GENERATOR RPM)
    else()
        set(CPACK_GENERATOR TGZ)
    endif()
endif()

set(CPACK_PACKAGE_NAME xia2tree)
set(CPACK_PACKAGE_VERSION "${XIA2TREE_PACKAGE_VERSION}")
set(CPACK_PACKAGE_VENDOR "Oslo Cyclotron Laboratory")
set(CPACK_PACKAGE_CONTACT "Vetle W. Ingeberg <vetlewi@users.noreply.github.com>")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/vetlewi/XIA2tree")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Sort XIA Pixie-16 list-mode data into ROOT files")
set(CPACK_PACKAGE_DESCRIPTION
"XIA2tree reads list-mode data from XIA Pixie-16 digitizers, applies
detector calibrations, builds events and writes histograms, and optionally
trees, to ROOT files. It is made for experiments at the Oslo Cyclotron
Laboratory. ROOT is not needed to run it.")
set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};${PROJECT_NAME};xia2tree;/")
set(CPACK_STRIP_FILES ON)

# The distribution is part of the release (1~ubuntu24.04), so that upgrading the distribution
# also upgrades the package.
set(CPACK_DEBIAN_PACKAGE_RELEASE "1~${DISTRO_ID}${DISTRO_VERSION}")
set(CPACK_DEBIAN_PACKAGE_SECTION science)
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
find_program(DPKG_EXECUTABLE dpkg)
if(DPKG_EXECUTABLE)
    execute_process(
        COMMAND ${DPKG_EXECUTABLE} --print-architecture
        OUTPUT_VARIABLE CPACK_DEBIAN_PACKAGE_ARCHITECTURE
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
endif()
# Not the default name: GitHub renames release files that contain a "~".
set(CPACK_DEBIAN_FILE_NAME
    "xia2tree_${CPACK_PACKAGE_VERSION}-1_${DISTRO_ID}${DISTRO_VERSION}_${CPACK_DEBIAN_PACKAGE_ARCHITECTURE}.deb")

set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-only AND MIT")
set(CPACK_RPM_PACKAGE_RELEASE 1)
set(CPACK_RPM_PACKAGE_RELEASE_DIST ON) # .el9, .fc43, ...
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)

include(CPack)
