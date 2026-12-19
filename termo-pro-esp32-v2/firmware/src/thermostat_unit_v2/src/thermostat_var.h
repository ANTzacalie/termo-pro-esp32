#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include <string>
// -------------------- Button GPIO pins --------------------
static constexpr gpio_num_t BUTTON_UP_PIN   = GPIO_NUM_27;
static constexpr gpio_num_t BUTTON_DOWN_PIN = GPIO_NUM_26;
static constexpr gpio_num_t BUTTON_MENU_PIN = GPIO_NUM_25;
static constexpr gpio_num_t BUTTON_SAVE_PIN = GPIO_NUM_23;

// -------------------- Photoresistor (ADC) --------------------
// ADC1 channel 6 = GPIO34 on WROOM-32 (input-only pin, no pull)
static constexpr gpio_num_t LDR_PIN = GPIO_NUM_34;

// -------------------- LCD backlight PWM (LEDC) --------------------
static constexpr gpio_num_t PWM_PIN_DISPLAY  = GPIO_NUM_22;
static constexpr uint32_t   LEDC_FREQ_HZ     = 5000;
#define LEDC_CH_DISPLAY     LEDC_CHANNEL_0
#define LEDC_SPEED_DISPLAY  LEDC_LOW_SPEED_MODE
#define LEDC_TIMER_DISPLAY  LEDC_TIMER_0
#define LEDC_RESOLUTION     LEDC_TIMER_8_BIT   // 0-255

extern bool last_command;
extern float ext_temp;
