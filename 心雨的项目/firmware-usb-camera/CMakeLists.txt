# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(LOCK)

# Keep the imported archive path on the ASCII build drive used by Build-Camera.ps1.
if(TARGET __idf_espressif__esp_new_jpeg AND CMAKE_HOST_WIN32)
    set(jpeg_archive "${CMAKE_SOURCE_DIR}/managed_components/espressif__esp_new_jpeg/lib/${IDF_TARGET}/libesp_new_jpeg.a")
    if(EXISTS "${jpeg_archive}")
        get_target_property(jpeg_links __idf_espressif__esp_new_jpeg INTERFACE_LINK_LIBRARIES)
        list(TRANSFORM jpeg_links REPLACE "^esp_new_jpeg$" "${jpeg_archive}")
        set_property(TARGET __idf_espressif__esp_new_jpeg PROPERTY INTERFACE_LINK_LIBRARIES "${jpeg_links}")
    endif()
endif()

if(TARGET __idf_espressif__esp-dl AND CMAKE_HOST_WIN32)
    set(dl_archive "${CMAKE_SOURCE_DIR}/managed_components/espressif__esp-dl/fbs_loader/lib/${IDF_TARGET}/libfbs_model.a")
    if(EXISTS "${dl_archive}")
        get_target_property(dl_links __idf_espressif__esp-dl INTERFACE_LINK_LIBRARIES)
        string(REPLACE "$<LINK_ONLY:fbs_model>" "$<LINK_ONLY:${dl_archive}>" dl_links "${dl_links}")
        set_property(TARGET __idf_espressif__esp-dl PROPERTY INTERFACE_LINK_LIBRARIES "${dl_links}")
    endif()
endif()
