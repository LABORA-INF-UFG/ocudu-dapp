# SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
# SPDX-License-Identifier: BSD-3-Clause-Open-MPI


# - Try to find mbedtls
#
# Once done this will define
#  MBEDTLS_FOUND        - System has mbedtls
#  MBEDTLS_INCLUDE_DIRS - The mbedtls include directories
#  MBEDTLS_LIBRARIES    - The mbedtls library

# This project targets mbedTLS 3. Some distributions install mbedTLS 3 alongside a
# newer default version in a version-suffixed location (e.g. Debian/Ubuntu use
# /usr/include/mbedtls3 and /usr/lib/mbedtls3). Prefer that installation, both for
# pkg-config and for the include/library search below, so that a newer default
# mbedTLS is not picked up by accident.
set(_MBEDTLS3_INCLUDE_HINT "")
set(_MBEDTLS3_LIB_HINT "")
set(_MBEDTLS3_PKGCONFIG_DIR "/usr/lib/mbedtls3/pkgconfig")
if(EXISTS "/usr/include/mbedtls3/mbedtls/md.h" AND EXISTS "${_MBEDTLS3_PKGCONFIG_DIR}/mbedtls.pc")
    set(_MBEDTLS3_INCLUDE_HINT "/usr/include/mbedtls3")
    set(_MBEDTLS3_LIB_HINT "/usr/lib/mbedtls3")
    set(_MBEDTLS3_PKGCONFIG_PATCHED TRUE)
    set(_MBEDTLS3_OLD_PKG_CONFIG_PATH "$ENV{PKG_CONFIG_PATH}")
    if(_MBEDTLS3_OLD_PKG_CONFIG_PATH)
        set(ENV{PKG_CONFIG_PATH} "${_MBEDTLS3_PKGCONFIG_DIR}:${_MBEDTLS3_OLD_PKG_CONFIG_PATH}")
    else()
        set(ENV{PKG_CONFIG_PATH} "${_MBEDTLS3_PKGCONFIG_DIR}")
    endif()
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(PC_MBEDTLS mbedtls)

if(_MBEDTLS3_PKGCONFIG_PATCHED)
    if(_MBEDTLS3_OLD_PKG_CONFIG_PATH)
        set(ENV{PKG_CONFIG_PATH} "${_MBEDTLS3_OLD_PKG_CONFIG_PATH}")
    else()
        unset(ENV{PKG_CONFIG_PATH})
    endif()
endif()
unset(_MBEDTLS3_OLD_PKG_CONFIG_PATH)
unset(_MBEDTLS3_PKGCONFIG_PATCHED)

#find Mbedtls
find_path(
    MBEDTLS_INCLUDE_DIRS
    NAMES mbedtls/md.h
    HINTS ${_MBEDTLS3_INCLUDE_HINT}
          $ENV{MBEDTLS_DIR}/include
          ${PC_MBEDTLS_INCLUDEDIR}
          ${CMAKE_INSTALL_PREFIX}/include
    PATHS /usr/local/include
          /usr/include
)

find_library(
    MBEDTLS_LIBRARIES
    NAMES mbedcrypto
    HINTS ${_MBEDTLS3_LIB_HINT}
          $ENV{MBEDTLS_DIR}/lib
          ${PC_MBEDTLS_LIBDIR}
          ${CMAKE_INSTALL_PREFIX}/lib
          ${CMAKE_INSTALL_PREFIX}/lib64
    PATHS /usr/local/lib
          /usr/local/lib64
          /usr/lib
          /usr/lib64
)

find_library(
    MBEDTLS_STATIC_LIBRARIES
    NAMES libmbedcrypto.a
    HINTS ${_MBEDTLS3_LIB_HINT}
          $ENV{MBEDTLS_DIR}/lib
          ${PC_MBEDTLS_LIBDIR}
          ${CMAKE_INSTALL_PREFIX}/lib
          ${CMAKE_INSTALL_PREFIX}/lib64
    PATHS /usr/local/lib
          /usr/local/lib64
          /usr/lib
          /usr/lib64
)

message(STATUS "MBEDTLS LIBRARIES: " ${MBEDTLS_LIBRARIES})
message(STATUS "MBEDTLS STATIC LIBRARIES: " ${MBEDTLS_STATIC_LIBRARIES})
message(STATUS "MBEDTLS INCLUDE DIRS: " ${MBEDTLS_INCLUDE_DIRS})

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(MbedTLS DEFAULT_MSG MBEDTLS_LIBRARIES MBEDTLS_INCLUDE_DIRS)
mark_as_advanced(MBEDTLS_LIBRARIES MBEDTLS_STATIC_LIBRARIES MBEDTLS_INCLUDE_DIRS)
