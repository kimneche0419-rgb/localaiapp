add_executable(aichat_gemini_chat
    main.c
    character.c
    https_client.c
    gemini_client.c
    log_client.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/st7789.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/st7789_text.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/buttons.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/hangul_ime.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/ntp_client.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/wifi_store.c
)

target_include_directories(aichat_gemini_chat PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/../main # for st7789.h, buttons.h, font8x8_basic.h, wifi_config.h
)

target_link_libraries(aichat_gemini_chat
    pico_stdlib
    pico_cyw43_arch_lwip_threadsafe_background
    pico_lwip_mbedtls
    pico_mbedtls
    hardware_spi
    hardware_gpio
    hardware_flash
)

# Ignore warnings from lwip's own TLS glue code (matches the official pico-examples tls_client's
# CMakeLists.txt, which applies this same suppression for the same reason).
set_source_files_properties(
    ${PICO_LWIP_PATH}/src/apps/altcp_tls/altcp_tls_mbedtls.c
    PROPERTIES
    COMPILE_OPTIONS "-Wno-unused-result"
)

# USB serial for logs, no UART.
pico_enable_stdio_usb(aichat_gemini_chat 1)
pico_enable_stdio_uart(aichat_gemini_chat 0)

pico_add_extra_outputs(aichat_gemini_chat)
