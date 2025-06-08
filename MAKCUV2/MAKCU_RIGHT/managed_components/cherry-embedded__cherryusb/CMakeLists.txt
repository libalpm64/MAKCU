cmake_minimum_required(VERSION 3.15)

if(BL_SDK_BASE)
    # --- Existing BL_SDK_BASE Configuration ---
    set(CONFIG_CHERRYUSB_DEVICE 1)
    set(CONFIG_CHERRYUSB_DEVICE_CDC 1)
    set(CONFIG_CHERRYUSB_DEVICE_HID 1)
    set(CONFIG_CHERRYUSB_DEVICE_MSC 1)
    set(CONFIG_CHERRYUSB_DEVICE_VIDEO 1)
    set(CONFIG_CHERRYUSB_DEVICE_DCD "bl")

    set(CONFIG_CHERRYUSB_HOST 1)
    set(CONFIG_CHERRYUSB_HOST_CDC_ACM 1)
    set(CONFIG_CHERRYUSB_HOST_CDC_ECM 1)
    set(CONFIG_CHERRYUSB_HOST_CDC_NCM 1)
    set(CONFIG_CHERRYUSB_HOST_HID 1)
    set(CONFIG_CHERRYUSB_HOST_MSC 1)
    set(CONFIG_CHERRYUSB_HOST_VIDEO 1)
    set(CONFIG_CHERRYUSB_HOST_AUDIO 1)
    set(CONFIG_CHERRYUSB_HOST_CDC_RNDIS 1)
    set(CONFIG_CHERRYUSB_HOST_BLUETOOTH 1)
    set(CONFIG_CHERRYUSB_HOST_ASIX 1)
    set(CONFIG_CHERRYUSB_HOST_RTL8152 1)
    set(CONFIG_CHERRYUSB_HOST_CH34X 1)
    set(CONFIG_CHERRYUSB_HOST_CP210X 1)
    set(CONFIG_CHERRYUSB_HOST_FTDI 1)
    set(CONFIG_CHERRYUSB_HOST_PL2303 1)
    set(CONFIG_CHERRYUSB_OSAL "freertos")
    set(CONFIG_CHERRYUSB_HOST_HCD "ehci_bouffalo")

    include(${CMAKE_CURRENT_LIST_DIR}/cherryusb.cmake)

    sdk_generate_library(cherryusb)
    sdk_add_include_directories(${cherryusb_incs})
    sdk_library_add_sources(${cherryusb_srcs})
    sdk_library_add_sources(platform/none/usbh_lwip.c)

    # --- Begin PS5 Integration ---
    # Add PS5 specific source files
    sdk_library_add_sources(vendor/ps5/usbh_ps5.c)

    # Add PS5 include directories
    sdk_add_include_directories(vendor/ps5)
    # --- End PS5 Integration ---

elseif(HPM_SDK_BASE)
    # --- Existing HPM_SDK_BASE Configuration ---
    set(CONFIG_CHERRYUSB_HOST 1)
    set(CONFIG_CHERRYUSB_HOST_CDC_ACM 1)
    set(CONFIG_CHERRYUSB_HOST_CDC_ECM 1)
    set(CONFIG_CHERRYUSB_HOST_CDC_NCM 1)
    set(CONFIG_CHERRYUSB_HOST_HID 1)
    set(CONFIG_CHERRYUSB_HOST_MSC 1)
    set(CONFIG_CHERRYUSB_HOST_VIDEO 1)
    set(CONFIG_CHERRYUSB_HOST_AUDIO 1)
    set(CONFIG_CHERRYUSB_HOST_CDC_RNDIS 1)
    set(CONFIG_CHERRYUSB_HOST_ASIX 1)
    set(CONFIG_CHERRYUSB_HOST_RTL8152 1)
    set(CONFIG_CHERRYUSB_HOST_CH34X 1)
    set(CONFIG_CHERRYUSB_HOST_CP210X 1)
    set(CONFIG_CHERRYUSB_HOST_FTDI 1)
    set(CONFIG_CHERRYUSB_HOST_PL2303 1)
    set(CONFIG_CHERRYUSB_HOST_BL616 1)
    set(CONFIG_CHERRYUSB_OSAL "freertos")
    set(CONFIG_CHERRYUSB_HOST_HCD "ehci_hpm")

    include(${CMAKE_CURRENT_LIST_DIR}/cherryusb.cmake)

    sdk_inc(${cherryusb_incs})
    sdk_src(${cherryusb_srcs})
    sdk_src(platform/none/usbh_lwip.c)

    sdk_src(class/vendor/ps5/usbh_ps5.c)

    # Add PS5 include directories
    sdk_inc(class/vendor/ps5)
    # --- End PS5 Integration ---

elseif(ESP_PLATFORM)

    # --- Existing ESP_PLATFORM Configuration ---
    set(CONFIG_CHERRYUSB_DEVICE_DCD "dwc2_esp")
    set(CONFIG_CHERRYUSB_HOST_HCD "dwc2_esp")
    set(CONFIG_CHERRYUSB_OSAL "idf")

    include(${CMAKE_CURRENT_LIST_DIR}/cherryusb.cmake)

    set(ldfragments "osal/idf/linker.lf")

    if(CONFIG_CHERRYUSB_HOST_CDC_ECM OR CONFIG_CHERRYUSB_HOST_CDC_RNDIS OR CONFIG_CHERRYUSB_HOST_CDC_NCM
    OR CONFIG_CHERRYUSB_HOST_ASIX OR CONFIG_CHERRYUSB_HOST_RTL8152 OR CONFIG_CHERRYUSB_HOST_BL616)
        list(APPEND cherryusb_srcs platform/none/usbh_lwip.c)
    endif()

    # --- Begin PS5 Integration ---
    # Add PS5 specific source files
    list(APPEND cherryusb_srcs class/vendor/ps5/usbh_ps5.c)
    # --- End PS5 Integration ---

    idf_component_register(SRCS ${cherryusb_srcs}
        INCLUDE_DIRS ${cherryusb_incs} class/vendor/ps5  # Added vendor/ps5 to include directories
        PRIV_REQUIRES usb
        LDFRAGMENTS  ${ldfragments}
    )

    if(CONFIG_CHERRYUSB_HOST)
        target_linker_script(${COMPONENT_LIB} INTERFACE "osal/idf/usbh_class_info.ld")

        # Force linker to include class info
        if(CONFIG_CHERRYUSB_HOST_CDC_ACM)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u cdc_acm_class_info")
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u cdc_data_class_info")
        endif()
        if(CONFIG_CHERRYUSB_HOST_HID)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u hid_custom_class_info")
        endif()
        if(CONFIG_CHERRYUSB_HOST_MSC)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u msc_class_info")
        endif()
        if(CONFIG_CHERRYUSB_HOST_CDC_ECM)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u cdc_ecm_class_info")
        endif()
        if(CONFIG_CHERRYUSB_HOST_CDC_RNDIS)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u rndis_class_info")
        endif()
        if(CONFIG_CHERRYUSB_HOST_CDC_NCM)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u cdc_ncm_class_info")
        endif()
        if(CONFIG_CHERRYUSB_HOST_VIDEO)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u video_ctrl_class_info")
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u video_streaming_class_info")
        endif()
        if(CONFIG_CHERRYUSB_HOST_AUDIO)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u audio_ctrl_intf_class_info")
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u audio_streaming_intf_class_info")
        endif()
        if(CONFIG_CHERRYUSB_HOST_BLUETOOTH)
            if(CONFIG_USBHOST_BLUETOOTH_HCI_H4)
                target_link_libraries(${COMPONENT_LIB} INTERFACE "-u bluetooth_h4_nrf_class_info")
            else()
                target_link_libraries(${COMPONENT_LIB} INTERFACE "-u bluetooth_class_info")
            endif()
        endif()
        if(CONFIG_CHERRYUSB_HOST_ASIX)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u asix_class_info")
        endif()
        if(CONFIG_CHERRYUSB_HOST_RTL8152)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u rtl8152_class_info")
        endif()
        if(CONFIG_CHERRYUSB_HOST_FTDI)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u ftdi_class_info")
        endif()
        if(CONFIG_CHERRYUSB_HOST_CH34X)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u ch34x_class_info")
        endif()
        if(CONFIG_CHERRYUSB_HOST_CP210X)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u cp210x_class_info")
        endif()
        if(CONFIG_CHERRYUSB_HOST_PL2303)
            target_link_libraries(${COMPONENT_LIB} INTERFACE "-u pl2303_class_info")
        endif()

        # --- Begin PS5 Integration ---
        # Link PS5 class info
        target_link_libraries(${COMPONENT_LIB} INTERFACE "-u ps5_custom_class_info")
        # --- End PS5 Integration ---

        # Add Xbox class driver
        target_link_libraries(${COMPONENT_LIB} INTERFACE "-u xbox_custom_class_info")
    endif()
endif()

if(CONFIG_CHERRYUSB)
    set_source_files_properties("class/audio/usbd_audio.c"
        PROPERTIES COMPILE_FLAGS
        -Wno-maybe-uninitialized)
    
    # --- Begin PS5 Integration for All SDKs ---
    # If there are global settings or additional configurations required for PS5 across all SDKs, add them here.
    # For example, setting compiler flags or defining macros specific to PS5.

    # Example:
    # set_source_files_properties("vendor/ps5/usbh_ps5.c" PROPERTIES COMPILE_FLAGS "-DPS5_CONTROLLER")
    # --- End PS5 Integration ---
endif()

