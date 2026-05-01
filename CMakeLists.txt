cmake_minimum_required(VERSION 3.13)

include(pico_sdk_import.cmake)
project(pico_gb_printer)
#set(PICO_CXX_ENABLE_EXCEPTIONS 1)
pico_sdk_init()

add_executable(${PROJECT_NAME}
    src/pico_gb_printer.c
    src/linkcable.c
    src/remote.c
    src/gb_printer.c
    src/datablocks.c
    src/usb_serial_transport.c
    src/usb_descriptors.c
)

pico_generate_pio_header(${PROJECT_NAME} ${CMAKE_CURRENT_LIST_DIR}/src/linkcable.pio)

pico_enable_stdio_usb(${PROJECT_NAME} 0)
pico_enable_stdio_uart(${PROJECT_NAME} 0)
target_include_directories(${PROJECT_NAME} PRIVATE include)
target_link_libraries(${PROJECT_NAME} pico_stdlib hardware_pio pico_unique_id tinyusb_device hardware_clocks)
pico_add_extra_outputs(${PROJECT_NAME})
target_compile_definitions(${PROJECT_NAME} PRIVATE PICO_ENTER_USB_BOOT_ON_EXIT=1)
