idf_component_register(SRCS "RGB.c"
                       INCLUDE_DIRS "." "../../" "../../main"
                       REQUIRES driver led_strip freertos esp_common)