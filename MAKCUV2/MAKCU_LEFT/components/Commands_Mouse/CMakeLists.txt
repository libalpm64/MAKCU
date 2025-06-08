idf_component_register(SRCS "Commands_Mouse.c"
                       INCLUDE_DIRS "." "../../"  # Add root directory for access to types.h
                       REQUIRES main)             # Specify dependencies if needed