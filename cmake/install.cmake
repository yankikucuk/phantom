# Installs the kit that games are made with, as docs/decisions/engineSdk.md
# decides: the shared library and its public headers, the tools, the
# scripts of the art tool, the project template and the CMake package.
# "cmake --install build/<preset> --prefix <folder>" writes it.

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(PHANTOM_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/Phantom")
set(PHANTOM_SHARE_INSTALL_DIR "${CMAKE_INSTALL_DATADIR}/phantom")

set_target_properties(phantomLibrary PROPERTIES EXPORT_NAME phantom)
set_target_properties(phantomEdit PROPERTIES EXPORT_NAME phantomEdit)
set_target_properties(phantomArtTool PROPERTIES EXPORT_NAME phantomArt)
set_target_properties(phantomPackTool PROPERTIES EXPORT_NAME phantomPack)

install(TARGETS phantomLibrary phantomEdit phantomArtTool phantomPackTool
    EXPORT PhantomTargets
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/phantom"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    FILES_MATCHING PATTERN "*.h")
install(FILES "${PROJECT_BINARY_DIR}/include/phantom/version.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/phantom")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/tools/blender/"
    DESTINATION "${PHANTOM_SHARE_INSTALL_DIR}/blender"
    FILES_MATCHING PATTERN "*.py")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/templates/game/"
    DESTINATION "${PHANTOM_SHARE_INSTALL_DIR}/template")
install(FILES "${PROJECT_SOURCE_DIR}/cmake/floatCheck.cmake"
    DESTINATION "${PHANTOM_SHARE_INSTALL_DIR}/cmake")

install(EXPORT PhantomTargets
    NAMESPACE Phantom::
    DESTINATION "${PHANTOM_CMAKE_INSTALL_DIR}")
configure_package_config_file("${PROJECT_SOURCE_DIR}/cmake/package/PhantomConfig.cmake.in"
    "${PROJECT_BINARY_DIR}/package/PhantomConfig.cmake"
    INSTALL_DESTINATION "${PHANTOM_CMAKE_INSTALL_DIR}"
    PATH_VARS PHANTOM_SHARE_INSTALL_DIR)
# Before the first major version every minor version may break games, as
# semantic versioning allows, so a game asks for the same minor version.
if(PROJECT_VERSION_MAJOR EQUAL 0)
    set(phantomCompatibility SameMinorVersion)
else()
    set(phantomCompatibility SameMajorVersion)
endif()
write_basic_package_version_file("${PROJECT_BINARY_DIR}/package/PhantomConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}" COMPATIBILITY ${phantomCompatibility})
install(FILES "${PROJECT_BINARY_DIR}/package/PhantomConfig.cmake"
    "${PROJECT_BINARY_DIR}/package/PhantomConfigVersion.cmake"
    DESTINATION "${PHANTOM_CMAKE_INSTALL_DIR}")
