if(CONFIG_ZMK_BATTERY_LIION_CURVE)
  zephyr_library()
  zephyr_library_sources(src/battery_liion_curve.c)
endif()
