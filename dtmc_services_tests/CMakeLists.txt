if(NOT DEFINED CMAKE_SCRIPT_MODE_FILE AND NOT DEFINED CMAKE_FIND_PACKAGE_NAME)
    file(GLOB MY_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/test_*.c)
else()
    file(GLOB MY_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/test_*.c)
endif()

# ---- Zephyr -------------------------------------------------
if (ZEPHYR_BASE OR DEFINED Zephyr_FOUND)
    zephyr_library_named(dtmc_services_tests)
    zephyr_library_sources(${MY_SOURCES})
    zephyr_library_include_directories(
        ${DTMC_SERVICES_DIR}/dtmc_services_tests/include
        ${DTMC_SERVICES_DIR}/dtmc_services_library/include
        ${DTMC_BASE_DIR}/dtmc_base_library/include
        ${DTCORE_DIR}/dtcore_library/include
    )
    zephyr_library_link_libraries(dtmc_services_library)

# ---- ESP-IDF -------------------------------------------------
elseif(DEFINED ENV{IDF_PATH})
    idf_component_register(
        SRCS ${MY_SOURCES}
        INCLUDE_DIRS include
        REQUIRES dtmc_services_library
    )

# ---- Linux -------------------------------------------------
else()
    add_library(dtmc_services_tests STATIC ${MY_SOURCES})
    target_include_directories(dtmc_services_tests PUBLIC ${DTMC_SERVICES_DIR}/dtmc_services_tests/include)
    target_link_libraries(dtmc_services_tests PUBLIC dtmc_services_library)

endif()
