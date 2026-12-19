#pragma once
#include <stdint.h>

static constexpr uint8_t TH_MAC[] = {0x14, 0x33, 0x5C, 0x2F, 0x9F, 0xA4};
static constexpr uint8_t SU_MAC[] = {0x1C, 0xDB, 0xD4, 0xD4, 0x9A, 0x50};
static constexpr uint32_t HEARTBEAT_MS = 10000;
static constexpr uint32_t LINK_TIMEOUT_MS = 35000;

enum UNIT_P_ERR : uint8_t {
    UNIT_CK            = 0,
    MANUAL_OVERRIDE    = 1,
    ERR_LEN_INVALID    = 10,
    ERR_DATA_INVALID   = 11,
    ERR_BROWNOUT       = 30,
    ERR_REBOOTED       = 31,
    ERR_WATCHDOG_RESET = 32
};

struct esp_data_send {
    uint8_t execute;
};

struct [[gnu::packed]] esp_data_err_sensor {
    uint8_t UNIT_ERR;
    uint8_t SENSOR_CK;
    float   EXT_TEMP_VAL;
    uint8_t RELAY_ON;
    uint8_t MANUAL_ON;
};

static_assert(sizeof(esp_data_send) == 1, "Unexpected command size");
static_assert(sizeof(esp_data_err_sensor) == 8, "Unexpected status size");
