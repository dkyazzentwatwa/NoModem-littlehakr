# hakr: LittleHakr, the cell scanner with a full-screen UI (Cardputer LCD and ANSI terminal), in two images:
#   default            the scan image: receive only, no transmit code linked (checked after the link).
#   LITTLEHAKR_TX=1    the lab image: signs in to your lab cell with a SoftSIM and TRANSMITS. Cabled, shielded
#                      lab, a test cell you are authorized to use, permission to transmit on its frequencies.
# They are two images because the any-cell scanner decoders and the sign-in decoders cannot share one (lte_phy:
# LTE_PHY_ANY_CELL). Both keep the board's crystal value in NVS, so one scan calibrates the lab image too.
# Use a separate build directory per image (./hakr does).
cmake_minimum_required(VERSION 3.22)

set(ENV{IDF_COMPONENT_MANAGER} 0)
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components")
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/../../components/lte_netif/sdkconfig.lte"
                       "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults")
if(DEFINED ENV{LITTLEHAKR_TX})
  list(APPEND SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.tx")
  # Your lab cell (private/lab_cell/sdkconfig.cell); without it the build uses the example cell.
  set(lab_cell "${CMAKE_CURRENT_LIST_DIR}/../../private/lab_cell/sdkconfig.cell")
  if(EXISTS "${lab_cell}")
    list(APPEND SDKCONFIG_DEFAULTS "${lab_cell}")
  else()
    message(WARNING "LITTLEHAKR_TX: no ${lab_cell}: building for the example cell (docs/getting-started.md, \"Your cell\")")
  endif()
else()
  list(APPEND SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.scan")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
get_filename_component(repo "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
foreach(map "$ENV{HOME}=~" "$ENV{IDF_PATH}=/IDF" "${repo}=.")
  if(NOT map MATCHES "^=")
    idf_build_set_property(COMPILE_OPTIONS "-ffile-prefix-map=${map}" APPEND)
  endif()
endforeach()
project(hakr)

if(NOT DEFINED ENV{LITTLEHAKR_TX})
  add_custom_command(TARGET ${CMAKE_PROJECT_NAME}.elf POST_BUILD
    COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DELF=$<TARGET_FILE:${CMAKE_PROJECT_NAME}.elf>
            -P ${CMAKE_CURRENT_LIST_DIR}/../cell_scan/no_tx.cmake)
endif()
