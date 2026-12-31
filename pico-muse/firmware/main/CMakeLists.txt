add_executable(aichat_gadget
    main.c
    st7789.c
    buttons.c
    http_client.c
)

target_include_directories(aichat_gadget PRIVATE ${CMAKE_CURRENT_LIST_DIR})

target_link_libraries(aichat_gadget
    pico_stdlib
    pico_cyw43_arch_lwip_threadsafe_background
    hardware_spi
    hardware_gpio
)

# USB serial for logs, no UART (keeps the UART pins free for future
# peripherals -- mic/speaker/display).
pico_enable_stdio_usb(aichat_gadget 1)
pico_enable_stdio_uart(aichat_gadget 0)

pico_add_extra_outputs(aichat_gadget)
