idf_component_register(SRCS "main.c"
                    "components/Storage/storage.c"
                    "components/uart_protocol/uart_protocol.c"
                    "components/uart_protocol/protocol_handler.c"
                    "components/uart_protocol/command_handler.c"
                    "components/usb/usb_host.c"
                    "components/RGB/RGB.c"
                    INCLUDE_DIRS
                    "."
                    "components/Storage"
                    "components/uart_protocol"
                    "components/usb"
                    "components/RGB"
                    WHOLE_ARCHIVE ON
                    REQUIRES 
                    driver
                    nvs_flash
                    )
