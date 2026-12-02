cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(lcd169_app)

# janet/ becomes the SPIFFS "storage" partition (mounted at /spiffs) and is written by `idf.py flash`
spiffs_create_partition_image(storage janet FLASH_IN_PROJECT)
