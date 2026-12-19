
/*
 * starting-module-c3.cpp
 * ESP32-C3-SuperMini  —  ESP-IDF >= 5.x and curve calibration
 *
 * GPIO MAP
 * --------
 * GPIO0  → NTC thermistor (ADC input only, 10 k pull-down on board)
 * GPIO1  → unconnected
 * GPIO2  → unconnected
 * GPIO3  → resistor → 12 mm LED-button (+)  [auxiliary, output only here]
 * GPIO4  → manual switch to ground
 * GPIO5  → resistor → green LED
 * GPIO6  → resistor → red   LED
 * GPIO7  → resistor → PN2222A base  (relay switch)
 * 3.3 V  → NTC sensor VCC
 * 5 V    → board VIN
 */
#include "relay.h"
#include "../../pair_key.local.h"
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_idf_version.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_now.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "driver/gpio.h"
#include <math.h>
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"

// ### TAG ####################################################################
static const char* TAG = "LOG[SU]";

// ### PIN DEFINITIONS ########################################################
static constexpr gpio_num_t PIN_TEMP_SENSE = GPIO_NUM_0;   // ADC input  (NTC);
static constexpr gpio_num_t M_PIN_BTN_LED  = GPIO_NUM_3;   // manual_start_button LED control pin;
static constexpr gpio_num_t M_PIN_BTN      = GPIO_NUM_4;   // manual_start_button logic input;
static constexpr gpio_num_t PIN_LED_GREEN  = GPIO_NUM_5;   // ON LED;
static constexpr gpio_num_t PIN_LED_RED    = GPIO_NUM_6;   // OFF LED;
static constexpr gpio_num_t PIN_TRANSISTOR = GPIO_NUM_7;   // PN2222A base -> RELAY;

// Only link_worker owns the relay, manual state, heartbeat and status sender.
enum su_event_type : uint8_t {
    SU_COMMAND, SU_RX_INVALID, SU_TX_SUCCESS, SU_TX_FAILURE, SU_SAMPLE
};
struct su_event {
    su_event_type type;
    uint8_t value;
    float temperature;
};
static QueueHandle_t su_event_queue = nullptr;

static uint32_t time_ms() {
    return static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
}

static void on_receive(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
    if (!info || !info->src_addr || memcmp(info->src_addr, TH_MAC, sizeof(TH_MAC))) return;
    su_event event = {SU_RX_INVALID, ERR_LEN_INVALID, 0};
    if (data && len == sizeof(esp_data_send)) {
        event = data[0] <= 1 ? su_event{SU_COMMAND, data[0], 0}
                             : su_event{SU_RX_INVALID, ERR_DATA_INVALID, 0};
    }
    xQueueSend(su_event_queue, &event, 0);
}

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
static void on_sent(const esp_now_send_info_t*, esp_now_send_status_t status) {
#else
static void on_sent(const uint8_t*, esp_now_send_status_t status) {
#endif
    su_event event = {status == ESP_NOW_SEND_SUCCESS ? SU_TX_SUCCESS : SU_TX_FAILURE, 0, 0};
    xQueueSend(su_event_queue, &event, 0);
}

static uint8_t report_boot_status();

static void link_worker(void*) {
    Relay relay(time_ms());
    esp_data_err_sensor packet = {};
    uint8_t pending_error = report_boot_status();
    bool pending = true, busy = false;
    uint32_t sent_at = 0, due = time_ms();
    int retries = 0;

    for (;;) {
        su_event event = {};
        bool received = xQueueReceive(su_event_queue, &event, pdMS_TO_TICKS(20)) == pdTRUE;
        const uint32_t now = time_ms();
        bool changed_state = false;
        if (received) {
            switch (event.type) {
                case SU_COMMAND:
                    relay.request(event.value != 0, now);
                    changed_state = true;
                    break;
                case SU_RX_INVALID:
                    pending_error = event.value;
                    changed_state = true;
                    break;
                case SU_SAMPLE:
                    packet.SENSOR_CK = event.value;
                    packet.EXT_TEMP_VAL = event.temperature;
                    changed_state = true;
                    break;
                case SU_TX_SUCCESS:
                    busy = false;
                    retries = 0;
                    if (packet.UNIT_ERR == pending_error) pending_error = UNIT_CK;
                    break;
                case SU_TX_FAILURE:
                    busy = false;
                    if (!pending && retries++ < 5) {
                        pending = true;
                        due = now + 400;
                    }
                    break;
            }
        }

        if (relay.button(gpio_get_level(M_PIN_BTN) == 0, now)) changed_state = true;
        if (relay.expire(now)) {
            changed_state = true;
            ESP_LOGW(TAG, "Heartbeat lost, automatic demand OFF");
        }

        if (changed_state) {
            const bool on = relay.output();
            gpio_set_level(PIN_TRANSISTOR, on);
            gpio_set_level(PIN_LED_GREEN, on);
            gpio_set_level(PIN_LED_RED, !on);
            gpio_set_level(M_PIN_BTN_LED, relay.manual);
            pending = true;
            retries = 0;
            due = now;
        }
        if (busy && now - sent_at >= 1500) {
            busy = false;
            if (retries++ < 5) pending = true;
        }
        if (!busy && pending && static_cast<int32_t>(now - due) >= 0) {
            packet.UNIT_ERR = pending_error != UNIT_CK ? pending_error :
                              static_cast<uint8_t>(relay.manual ? MANUAL_OVERRIDE : UNIT_CK);
            packet.MANUAL_ON = relay.manual;
            packet.RELAY_ON = gpio_get_level(PIN_TRANSISTOR);
            ESP_LOGI(TAG, "request=%d GPIO7=%d manual=%d NTC=%d", relay.demand,
                     packet.RELAY_ON, relay.manual, packet.SENSOR_CK);
            esp_err_t err = esp_now_send(TH_MAC, reinterpret_cast<const uint8_t*>(&packet), sizeof(packet));
            busy = err == ESP_OK;
            sent_at = now;
            pending = !busy && retries++ < 5;
            due = now + 400;
        }
    }
}

// ### BOOT STATUS #############################################################
static uint8_t report_boot_status()
{
    switch (esp_reset_reason()) 
    {
        case ESP_RST_BROWNOUT:
            return ERR_BROWNOUT;

        case ESP_RST_WDT:
        case ESP_RST_TASK_WDT:
            return ERR_WATCHDOG_RESET;

        case ESP_RST_POWERON:
            return UNIT_CK;

        default:                
            return ERR_REBOOTED;
    }
}

// ### GPIO INIT ###############################################################
static void gpio_init_all()
{

    // inputs: 12mm button
    gpio_set_direction(M_PIN_BTN, GPIO_MODE_INPUT);
    gpio_set_pull_mode(M_PIN_BTN, GPIO_PULLUP_ONLY);

    // outputs: transistor, LEDs, button-LED
    gpio_config_t out_cfg = {

        .pin_bit_mask = (1ULL << PIN_TRANSISTOR) |
                        (1ULL << PIN_LED_GREEN)  |
                        (1ULL << PIN_LED_RED)    |
                        (1ULL << M_PIN_BTN_LED),
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,

    };

    ESP_ERROR_CHECK(gpio_config(&out_cfg));
    // GPIO readback is disabled in output-only mode.
    ESP_ERROR_CHECK(gpio_set_direction(PIN_TRANSISTOR, GPIO_MODE_INPUT_OUTPUT));
    gpio_set_level(M_PIN_BTN_LED, 0);

    // safe defaults
    gpio_set_level(PIN_TRANSISTOR, 0);
    gpio_set_level(PIN_LED_GREEN,  0);
    gpio_set_level(PIN_LED_RED,    1);   // RED on at rest (load off)

}

// ### WIFI / ESP-NOW INIT #####################################################
static void wifi_espnow_init()
{

    // NVS required by Wi-Fi driver
    ESP_ERROR_CHECK(nvs_flash_init());

    // Minimal Wi-Fi init (ESP-NOW needs the radio)
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_ERROR_CHECK(esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE));
    // Limit C3 transmit power to 14 dBm (quarter-dBm units).
    ESP_ERROR_CHECK(esp_wifi_set_max_tx_power(56));

    // ESP-NOW
    if (esp_now_init() != ESP_OK) {

        ESP_LOGE(TAG, "ESP_NOW_WIFI failed — restarting");
        esp_restart();

    }

    ESP_ERROR_CHECK(esp_now_register_recv_cb(on_receive));
    ESP_ERROR_CHECK(esp_now_register_send_cb(on_sent));

    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, TH_MAC, 6);
    peer.channel = 0;
    peer.ifidx = WIFI_IF_STA;
    peer.encrypt = true; // AES128 encryption
    memcpy(peer.lmk, ESP_NOW_LMK, sizeof(peer.lmk));
    ESP_ERROR_CHECK(esp_now_add_peer(&peer));

}

// Applies the termistor ecuations and calibration;
/* T_EQ: T_C = 1 / (1/298,15 + 1/3950*ln(Rntc/10000)) - 273,15 */
void external_sensor(void *p)
{
    (void)p;

    constexpr float VCC_MV = 3300.0f; // 3.3V voltage supply to the termistor
    constexpr float R_FIXED = 10000.0f; // R2 from the divider
    constexpr float R_NTC_25 = 10000.0f; // 10k NTC
    constexpr float BETA = 3950.0f; // from the termistor caract.
    constexpr float T25_K = 298.15f; // 25 celsius in kelvin

    constexpr int SAMPLES = 32; // 32 samples
    constexpr adc_atten_t ATTEN = ADC_ATTEN_DB_12;
    const TickType_t period = pdMS_TO_TICKS(60000);

    // ADC CALBRATION //
    adc_unit_t unit;
    adc_channel_t channel;
    adc_oneshot_unit_handle_t adc = nullptr;
    adc_cali_handle_t calibration = nullptr;

    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(
        static_cast<int>(PIN_TEMP_SENSE), &unit, &channel
    ));

    adc_oneshot_unit_init_cfg_t adc_cfg = {};
    adc_cfg.unit_id = unit;

    ESP_ERROR_CHECK(adc_oneshot_new_unit(&adc_cfg, &adc));

    adc_oneshot_chan_cfg_t channel_cfg = {};
    channel_cfg.atten = ATTEN;
    channel_cfg.bitwidth = ADC_BITWIDTH_12;

    ESP_ERROR_CHECK(adc_oneshot_config_channel(
        adc, channel, &channel_cfg
    ));

    adc_cali_curve_fitting_config_t calibration_cfg = {};
    calibration_cfg.unit_id = unit;
    calibration_cfg.atten = ATTEN;
    calibration_cfg.bitwidth = ADC_BITWIDTH_12;

    ESP_ERROR_CHECK(adc_cali_create_scheme_curve_fitting(
        &calibration_cfg, &calibration
    ));

    // ADC CALBRATION //

    TickType_t last_wake = xTaskGetTickCount();
    while (true) {
        float sum_mv = 0.0f;
        bool read_ok = true;
        bool saturated = false;

        float sensor_temp = NAN;

        for (int i = 0; i < SAMPLES; ++i) { // dose the 32 samples
            int raw = 0;
            int mv = 0;

            if (adc_oneshot_read(adc, channel, &raw) != ESP_OK) {
                read_ok = false;
                break;
            }

            if (raw >= 4090) {
                saturated = true;
                break;
            }

            if (adc_cali_raw_to_voltage(calibration, raw, &mv) != ESP_OK) {
                read_ok = false;
                break;
            }

            sum_mv += static_cast<float>(mv);
            vTaskDelay(1);
        }

        uint8_t sensor_ck = 9;

        if (!read_ok) {
            // Sensor configured, failed reading: sends NAN to termostat
            ESP_LOGW("EXT_SENSOR", "ADC read failed");

        } else if (saturated) {
            sensor_ck = 9;
            ESP_LOGW("EXT_SENSOR", "ADC saturated");

        } else {

            const float voltage_mv = sum_mv / SAMPLES;
            if (voltage_mv < 100.0f || voltage_mv > 2450.0f) {

                sensor_ck = 9;
                ESP_LOGW("EXT_SENSOR", "Voltage outside range: %.0f mV",voltage_mv);
                
            } else {
                const float resistance = R_FIXED * (VCC_MV / voltage_mv - 1.0f);

                const float inverse_kelvin = 1.0f / T25_K + logf(resistance / R_NTC_25) / BETA;

                if (isfinite(inverse_kelvin) && inverse_kelvin > 0.0f) {
                    sensor_temp = 1.0f / inverse_kelvin - 273.15f;
                }

                if (!isfinite(sensor_temp)) {
                    sensor_temp = NAN;
                    sensor_ck = 9;
                } else {
                    sensor_ck = 1;
                    ESP_LOGI("EXT_SENSOR", "%.2f C", sensor_temp);
                }
            }
        }

        su_event sample = {SU_SAMPLE, sensor_ck, sensor_temp};
        xQueueSend(su_event_queue, &sample, portMAX_DELAY);
        vTaskDelayUntil(&last_wake, period);
    }
}

// ### APP MAIN ################################################################
extern "C" void app_main()
{

    gpio_init_all();

    // wifi
    su_event_queue = xQueueCreate(16, sizeof(su_event));
    if (!su_event_queue) {
        ESP_LOGE(TAG, "ESP-NOW event queue creation failed");
        esp_restart();
    }
    wifi_espnow_init();
    if (xTaskCreate(link_worker, "SU_LINK", 4096, nullptr, 12, nullptr) != pdPASS ||
        xTaskCreate(external_sensor, "EXT_SENSOR", 4096, nullptr, 10, nullptr) != pdPASS) {
        esp_restart();
    }
}
