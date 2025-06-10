#include "e_fuse.h"
#include "esp_efuse.h"
#include "esp_efuse_table.h"
#include "esp_log.h"
#include "esp_system.h"


static const char *EFUSE_TAG = "EFUSE_BURN";

/**
 * @brief Burns the USB_PHY_SEL efuse if it hasn't been burned already.
 */
void burn_usb_phy_sel_efuse()
{
    bool already_burned = esp_efuse_read_field_bit(ESP_EFUSE_USB_PHY_SEL);

    if (already_burned)
    {
       // ESP_LOGI(EFUSE_TAG, "USB_PHY_SEL efuse already burned.");
        return;
    }

    esp_err_t err = esp_efuse_write_field_bit(ESP_EFUSE_USB_PHY_SEL);

    if (err == ESP_OK)
    {
        ESP_LOGI(EFUSE_TAG, "USB_PHY_SEL efuse burned successfully.");
        esp_restart();
    }
    else if (err == ESP_ERR_NOT_SUPPORTED)
    {
        ESP_LOGI(EFUSE_TAG, "Burning USB_PHY_SEL efuse is not supported.");
    }
    else
    {
        ESP_LOGE(EFUSE_TAG, "Failed to burn USB_PHY_SEL efuse. Error: %s", esp_err_to_name(err));
    }
}

/**
 * @brief Burns the UART_PRINT_CONTROL efuse to disable UART printing if not already disabled.
 */
void burn_uart_print_control_efuse()
{
    uint8_t uart_print_control_value = 0;

    esp_err_t err = esp_efuse_read_field_blob(ESP_EFUSE_UART_PRINT_CONTROL, &uart_print_control_value, 2);

    if (err != ESP_OK)
    {
        ESP_LOGE(EFUSE_TAG, "Failed to read UART_PRINT_CONTROL efuse. Error: %s", esp_err_to_name(err));
        return;
    }

    if (uart_print_control_value == 3)
    {
     //   ESP_LOGI(EFUSE_TAG, "UART_PRINT_CONTROL efuse already burned with value 3 (disabled).");
        return;
    }

    const uint8_t value_to_burn = 3;
    err = esp_efuse_write_field_blob(ESP_EFUSE_UART_PRINT_CONTROL, &value_to_burn, 2);

    if (err == ESP_OK)
    {
        ESP_LOGI(EFUSE_TAG, "UART_PRINT_CONTROL efuse burned successfully.");
        esp_restart();
    }
    else if (err == ESP_ERR_NOT_SUPPORTED)
    {
        ESP_LOGI(EFUSE_TAG, "Burning UART_PRINT_CONTROL efuse is not supported.");
    }
    else
    {
        ESP_LOGE(EFUSE_TAG, "Failed to burn UART_PRINT_CONTROL efuse. Error: %s", esp_err_to_name(err));
    }
}

/**
 * @brief Burns all necessary eFuses.
 */
void burnEfuses()
{
    burn_usb_phy_sel_efuse();
    burn_uart_print_control_efuse();
}
