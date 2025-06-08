//// Firmware.c
//#include "Firmware.h"
//#include "esp_log.h"
//#include "esp_err.h"
//#include "spi_flash.h"
//#include <string.h>
//#include <stdint.h>
//
//// Constants and Definitions
//#define TAG "FirmwareUpdate"
//
//// Initialize global variables
//uint8_t GOOO = 0x99;
//uint8_t FLASH_EN = 0x01; 
//bool Firmware_Ready = false;
//
//// Initialize flash address variables
//uint32_t FIRMWARE_ADD = FIRMWARE_START_ADDR; // Starting address in flash
//uint32_t FIRMWARE_END = 0x0;                // Ending address in flash (to be set in Load_Flash_Params)
//
///**
// * @brief Initializes the firmware update process by copying initial data and signaling readiness.
// *
// * @param data Pointer to the initial data (e.g., firmware size).
// * @param size Pointer to the size of the initial data.
// */
//void Init_FirmwareUpdate(uint8_t *data, uint16_t *size) {
//    if (data == NULL || size == NULL || *size == 0) {
//        ESP_LOGE(TAG, "Invalid data or size provided for firmware update.");
//        return;
//    }
//
//    // Copy the initial data into FIRMWARE_ADD
//    memcpy((void *)FIRMWARE_ADD, data, *size);
//
//    // Send FLASH_EN flag to indicate that flash writing can begin
//    sendMessage0(&FLASH_EN, sizeof(FLASH_EN));
//}
//
///**
// * @brief Loads flash parameters, erases the designated flash region, sends a status flag, and marks firmware as ready.
// *
// * @param data Pointer to the incoming data containing firmware size (expects 4 bytes for uint32_t).
// * @param size Size of the incoming data in bytes.
// */
//void Load_Flash_Params(uint8_t *data, uint16_t size) {
//    // Validate input
//    if (data == NULL || size != sizeof(uint32_t)) {
//        ESP_LOGE(TAG, "Invalid data or size for loading flash parameters.");
//        return;
//    }
//
//    // Extract firmware size from incoming data
//    uint32_t firmware_size;
//    memcpy(&firmware_size, data, sizeof(uint32_t));
//
//    // Calculate the ending address
//    FIRMWARE_END = FIRMWARE_ADD + firmware_size;
//
//    // Ensure that FIRMWARE_END does not exceed flash memory limits
//    // Replace 'SPI_FLASH_SIZE' with the actual size of your flash memory
//    // For ESP32-S3, typical flash sizes are 4MB, 8MB, etc.
//    // You can retrieve flash size using spi_flash_get_chip_size()
//    uint32_t flash_size = spi_flash_get_chip_size();
//    if (FIRMWARE_END > flash_size) {
//        ESP_LOGE(TAG, "Firmware end address exceeds flash size.");
//        return;
//    }
//
//    // Calculate the number of sectors to erase
//    uint32_t aligned_start = FIRMWARE_ADD & ~(SECTOR_SIZE - 1);
//    uint32_t erase_size = FIRMWARE_END - aligned_start;
//    erase_size = (erase_size + SECTOR_SIZE - 1) & ~(SECTOR_SIZE - 1); // Align to sector size
//
//    // Erase the required flash sectors
//    esp_err_t err = spi_flash_erase_range(aligned_start, erase_size);
//    if (err != ESP_OK) {
//        ESP_LOGE(TAG, "Failed to erase flash: %s", esp_err_to_name(err));
//        return;
//    }
//
//    ESP_LOGI(TAG, "Flash erased from 0x%08X to 0x%08X", aligned_start, aligned_start + erase_size);
//
//    // Send FLASH_EN flag to indicate flash is ready for writing
//    sendMessage0(&FLASH_EN, sizeof(FLASH_EN));
//
//    // Send GOOO flag to indicate readiness (optional)
//    sendMessage0(&GOOO, sizeof(GOOO));
//
//    // Mark firmware as ready
//    Firmware_Ready = true;
//}
//
///**
// * @brief Writes a chunk of firmware data directly to SPI flash.
// *
// * @param data Pointer to the firmware data chunk to write.
// * @param size Size of the firmware data chunk in bytes.
// */
//void Write_Firmware_Data(uint8_t *data, uint16_t size) {
//    // Check if firmware is ready for writing
//    if (!Firmware_Ready) {
//        ESP_LOGE(TAG, "Firmware not ready. Call Load_Flash_Params first.");
//        return;
//    }
//
//    // Static variable to keep track of the current write address
//    static uint32_t current_write_addr = 0;
//
//    // Initialize current_write_addr on first call
//    if (current_write_addr == 0) {
//        current_write_addr = FIRMWARE_ADD;
//    }
//
//    // Ensure that writing does not exceed the designated firmware region
//    if (current_write_addr + size > FIRMWARE_END) {
//        ESP_LOGE(TAG, "Attempt to write beyond the firmware flash region.");
//        return;
//    }
//
//    // Write data to flash
//    esp_err_t err = spi_flash_write(current_write_addr, data, size);
//    if (err != ESP_OK) {
//        ESP_LOGE(TAG, "Failed to write to flash at 0x%08X: %s", current_write_addr, esp_err_to_name(err));
//        return;
//    }
//
//    ESP_LOGI(TAG, "Written %d bytes to flash at address 0x%08X", size, current_write_addr);
//
//    // Update the current write address
//    current_write_addr += size;
//
//    // Optionally, send a status message after successful write
//    sendMessage0(&FLASH_EN, sizeof(FLASH_EN));
//}
