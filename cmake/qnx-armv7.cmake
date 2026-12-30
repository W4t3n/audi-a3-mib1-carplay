# Toolchain para la MMI MIB1 High (QNX Neutrino, ARMv7 little-endian).
# PROVISIONAL: la versión de QNX y la CPU exactas se confirmarán con el inventario
# (docs/EXTRACCION.md). Requiere el SDK de QNX con QNX_HOST y QNX_TARGET definidos.

set(CMAKE_SYSTEM_NAME QNX)
set(CMAKE_SYSTEM_PROCESSOR armv7)

if(NOT DEFINED ENV{QNX_HOST} OR NOT DEFINED ENV{QNX_TARGET})
  message(FATAL_ERROR "Define QNX_HOST y QNX_TARGET (ejecuta qnxsdp-env.sh del SDK de QNX)")
endif()

set(QNX_HOST   $ENV{QNX_HOST})
set(QNX_TARGET $ENV{QNX_TARGET})

set(CMAKE_C_COMPILER   "${QNX_HOST}/usr/bin/qcc")
set(CMAKE_C_COMPILER_TARGET gcc_ntoarmv7le)
set(CMAKE_SYSROOT "${QNX_TARGET}")

set(CMAKE_FIND_ROOT_PATH "${QNX_TARGET}" "${QNX_TARGET}/armle-v7")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
