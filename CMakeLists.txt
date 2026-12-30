cmake_minimum_required(VERSION 3.16)
project(mib1_carplay VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(MIB1_BUILD_TOOLS "Herramientas de PC (ckl_dump)" ON)
option(MIB1_BUILD_TESTS "Pruebas unitarias" ON)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

# --- libcarlink: protocolo del adaptador (portable, sin dependencias) ---
add_library(carlink STATIC
  src/carlink/ckl_proto.c
  src/carlink/ckl_session.c
  src/transport/ckl_transport_file.c)
target_include_directories(carlink PUBLIC src/carlink src/transport)

# --- Ruleta y botones de la MMI (servicio DSIKeyPanel; portable, sin dependencias) ---
add_library(entrada STATIC src/entrada/dsi_teclas.c)
target_include_directories(entrada PUBLIC src/entrada src/carlink)

# --- Pantalla del iPhone por cable (portable, sin dependencias) ---
add_library(espejo STATIC src/espejo/qt_proto.c)
target_include_directories(espejo PUBLIC src/espejo)

# --- libmfi: identidad MFi en software (certificado P-256 + clave EC) ---
# micro-ecc 1.1 (BSD-2-Clause) + SHA-256 propio. Sin dependencias del sistema
# salvo la fuente de aleatoriedad para el cegado de la firma (RNG de plataforma).
add_library(mfi STATIC
  src/mfi/mfi_identity.c
  src/mfi/mfi_sha256.c
  third_party/micro-ecc/uECC.c)
target_include_directories(mfi PUBLIC src/mfi third_party/micro-ecc)
if(WIN32)
  target_link_libraries(mfi PUBLIC crypt32 advapi32)
endif()

# --- Capa de protocolo CarPlay nativo: plist + lockdown (C99 puro) ---
add_library(carplay_proto STATIC
  src/carplay/plist.c
  src/carplay/lockdown.c
  src/carplay/usbmux.c
  src/carplay/ld_io.c
  src/carplay/iap2.c
  src/carplay/iap2_carplay.c)
target_include_directories(carplay_proto PUBLIC src/carplay)
target_link_libraries(carplay_proto PUBLIC mfi)

# --- Transporte USB para PC (opcional, necesita libusb-1.0) ---
if(NOT QNX)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(LIBUSB QUIET IMPORTED_TARGET libusb-1.0)
  endif()
endif()

# ckl_dump usa POSIX (getopt, clock_gettime): en Windows, usar WSL o MSYS2.
if(MIB1_BUILD_TOOLS AND NOT QNX AND NOT MSVC)
  add_executable(ckl_dump tools/ckl_dump/main.c)
  target_link_libraries(ckl_dump PRIVATE carlink)
  if(LIBUSB_FOUND)
    target_sources(ckl_dump PRIVATE src/transport/ckl_transport_libusb.c)
    target_compile_definitions(ckl_dump PRIVATE CKL_HAVE_LIBUSB=1)
    target_link_libraries(ckl_dump PRIVATE PkgConfig::LIBUSB)
    message(STATUS "ckl_dump: con soporte USB (libusb ${LIBUSB_VERSION})")
  else()
    message(STATUS "ckl_dump: SIN libusb -> solo modo reproducción (-r)")
  endif()
endif()

if(MIB1_BUILD_TOOLS AND NOT CMAKE_CROSSCOMPILING)
  add_executable(mfi_selftest tools/mfi_selftest/main.c)
  target_link_libraries(mfi_selftest PRIVATE mfi)
endif()

if(MIB1_BUILD_TESTS AND NOT CMAKE_CROSSCOMPILING)
  enable_testing()
  add_executable(test_carlink tests/test_carlink.c)
  target_link_libraries(test_carlink PRIVATE carlink)
  add_test(NAME carlink COMMAND test_carlink)
  add_executable(test_dsi_teclas tests/test_dsi_teclas.c)
  target_link_libraries(test_dsi_teclas PRIVATE entrada)
  add_test(NAME dsi_teclas COMMAND test_dsi_teclas)
  add_executable(test_qt_proto tests/test_qt_proto.c tests/sim/iphone_sim.c)
  target_link_libraries(test_qt_proto PRIVATE espejo)
  add_test(NAME qt_proto COMMAND test_qt_proto)

  add_executable(test_mfi tests/test_mfi.c)
  target_link_libraries(test_mfi PRIVATE mfi)
  add_test(NAME mfi COMMAND test_mfi)

  add_executable(test_lockdown tests/test_lockdown.c)
  target_link_libraries(test_lockdown PRIVATE carplay_proto)
  add_test(NAME lockdown COMMAND test_lockdown)

  add_executable(test_usbmux tests/test_usbmux.c)
  target_link_libraries(test_usbmux PRIVATE carplay_proto)
  add_test(NAME usbmux COMMAND test_usbmux)

  add_executable(test_carkit tests/test_carkit.c)
  target_link_libraries(test_carkit PRIVATE carplay_proto)
  add_test(NAME carkit COMMAND test_carkit)

  add_executable(test_iap2 tests/test_iap2.c)
  target_link_libraries(test_iap2 PRIVATE carplay_proto)
  add_test(NAME iap2 COMMAND test_iap2)

  add_executable(test_iap2_auth tests/test_iap2_auth.c)
  target_link_libraries(test_iap2_auth PRIVATE carplay_proto)
  add_test(NAME iap2_auth COMMAND test_iap2_auth)
endif()
