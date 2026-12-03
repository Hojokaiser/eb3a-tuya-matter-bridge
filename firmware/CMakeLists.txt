cmake_minimum_required(VERSION 3.16.0)
# esp_matter links its "executable component" (default "main"); this Arduino build has no main
# component, and its sources are linked by PlatformIO anyway, so point it at one that always exists.
set(EXECUTABLE_COMPONENT_NAME "freertos")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(firmware)
