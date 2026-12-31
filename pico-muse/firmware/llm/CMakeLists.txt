add_executable(aichat_llm_demo
    main.c
    llm.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/st7789.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/st7789_text.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/buttons.c
)

target_include_directories(aichat_llm_demo PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/../main
)

target_link_libraries(aichat_llm_demo
    pico_stdlib
    pico_rand
    hardware_spi
    hardware_gpio
    m
)

# USB serial for logs, no UART.
pico_enable_stdio_usb(aichat_llm_demo 1)
pico_enable_stdio_uart(aichat_llm_demo 0)

pico_add_extra_outputs(aichat_llm_demo)
