set(repo ${CMAKE_CURRENT_LIST_DIR}/../../..)
set(scan ${CMAKE_CURRENT_LIST_DIR}/../../cell_scan/main)

set(ui "app_main.c" "hakr_model.c" "hakr_screen.c" "hakr_term.c" "hakr_lcd.c" "hakr_sd.c" "hakr_audio.c" "../../lab_shell.c")
set(drivers esp_driver_spi esp_driver_i2c esp_driver_gpio esp_driver_sdspi sdmmc fatfs vfs esp_driver_i2s)

if(DEFINED ENV{LITTLEHAKR_TX})
  # Lab image: the sign-in path (lte_netif); no scanner.
  idf_component_register(SRCS ${ui} "hakr_lab.c"
                         INCLUDE_DIRS "." "${scan}" "../.."
                         REQUIRES esp_sdr sdr_os lte_netif lte_ue esp_netif esp_event board_xtal esp_timer ${drivers})
else()
  # Scan image: the scan is apps/cell_scan's (shared, not copied); the UI is this folder's.
  idf_component_register(SRCS ${ui} "hakr_core.c" "hakr_sweep.c"
                              "${scan}/scan.c" "${scan}/pss.c" "${scan}/sss.c" "${scan}/synth.c" "${scan}/sib1.c"
                         INCLUDE_DIRS "." "${scan}" "../.."
                         REQUIRES esp_sdr sdr_os lte_phy board_xtal esp_timer ${drivers})
  target_include_directories(${COMPONENT_LIB} PRIVATE ${repo}/components/lte_phy)
  set_source_files_properties("${scan}/pss.c" "${scan}/sss.c" "${scan}/synth.c" PROPERTIES COMPILE_OPTIONS "-O2;-ffast-math")
endif()

set(stamp_h ${CMAKE_BINARY_DIR}/build_stamp/build_stamp.h)
add_custom_target(lte_build_stamp
  COMMAND ${CMAKE_COMMAND} -DSRC_DIR=${repo} -DOUT=${stamp_h}
          -P ${repo}/apps/build_stamp.cmake
  BYPRODUCTS ${stamp_h}
  COMMENT "Refreshing the build stamp")
add_dependencies(${COMPONENT_LIB} lte_build_stamp)
set_source_files_properties(app_main.c PROPERTIES COMPILE_OPTIONS "-include;${stamp_h}"
                                                  OBJECT_DEPENDS ${stamp_h})
