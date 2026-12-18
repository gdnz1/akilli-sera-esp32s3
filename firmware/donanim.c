#include "donanim.h"

#include <math.h>

#include "driver/ledc.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_err.h"
#include "esp_timer.h"

#define DEBOUNCE_US      20000LL     /* 20 ms ark onleme */
#define UZUN_BASMA_US    1500000LL   /* 1,5 s ve ustu: uzun basma */
#define ADC_ORT_SAYISI   8

#define ADC_CH_POT  ADC_CHANNEL_0    /* GPIO1 */
#define ADC_CH_LDR  ADC_CHANNEL_1    /* GPIO2 */
#define ADC_CH_NTC  ADC_CHANNEL_3    /* GPIO4 */

#ifdef ADC_ATTEN_DB_12
#define ADC_ZAYIFLATMA ADC_ATTEN_DB_12
#else
#define ADC_ZAYIFLATMA ADC_ATTEN_DB_11
#endif

/* Wokwi modulleri: 10 kOhm sabit direnc VCC tarafinda, algilayici GND tarafinda
 * (Hafta 4 notu). Bu yuzden ham = 4095 * R / (R + 10k). */
#define SABIT_DIRENC   10000.0f
#define LDR_RL10       50000.0f   /* 10 lux'te LDR direnci */
#define LDR_GAMMA      0.7f
#define NTC_BETA       3950.0f
#define NTC_R25        10000.0f

typedef struct {
    gpio_num_t pin;
    int basili;
    int64_t basma_us;
} buton_t;

static buton_t s_buton[] = {
    {PIN_BUTON_1, 0, 0},
    {PIN_BUTON_2, 0, 0},
};

static adc_oneshot_unit_handle_t s_adc = NULL;

static unsigned gorev_hesapla(unsigned us)
{
    unsigned periyot_us = 1000000u / SERVO_HZ;
    return us * (1u << SERVO_BIT) / periyot_us;
}

void donanim_baslat(void)
{
    gpio_config_t led_cfg = {
        .pin_bit_mask = (1ULL << PIN_LED_KIRMIZI) | (1ULL << PIN_LED_SARI) | (1ULL << PIN_LED_YESIL),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&led_cfg));
    led_durum(-1);

    gpio_config_t btn_cfg = {
        .pin_bit_mask = (1ULL << PIN_BUTON_1) | (1ULL << PIN_BUTON_2),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&btn_cfg));

    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = ADC_UNIT_1,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit_cfg, &s_adc));
    adc_oneshot_chan_cfg_t ch_cfg = {
        .bitwidth = ADC_BITWIDTH_DEFAULT,
        .atten = ADC_ZAYIFLATMA,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, ADC_CH_POT, &ch_cfg));
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, ADC_CH_LDR, &ch_cfg));
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, ADC_CH_NTC, &ch_cfg));

    ledc_timer_config_t tim = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_14_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = SERVO_HZ,
        .clk_cfg = LEDC_USE_APB_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&tim));
    ledc_channel_config_t ch = {
        .gpio_num = PIN_SERVO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_0,
        .duty = gorev_hesapla(PENCERE_KAPALI_US),
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&ch));
}

static int ortalama_oku(adc_channel_t kanal)
{
    int toplam = 0;
    for (int i = 0; i < ADC_ORT_SAYISI; i++) {
        int ham = 0;
        ESP_ERROR_CHECK(adc_oneshot_read(s_adc, kanal, &ham));
        toplam += ham;
    }
    return (toplam + ADC_ORT_SAYISI / 2) / ADC_ORT_SAYISI;
}

static float ham_to_direnc(int ham)
{
    if (ham < 1) ham = 1;
    if (ham > 4094) ham = 4094;
    return SABIT_DIRENC * (float)ham / (4095.0f - (float)ham);
}

float ham_to_hedef(int ham)
{
    return HEDEF_MIN_C + (HEDEF_MAX_C - HEDEF_MIN_C) * (float)ham / 4095.0f;
}

float ham_to_lux(int ham)
{
    float r = ham_to_direnc(ham);
    return 10.0f * powf(LDR_RL10 / r, 1.0f / LDR_GAMMA);
}

float lux_to_gunes(float lux)
{
    /* 100 lux ve alti: 0, 100 000 lux (acik gun): 1, arasi logaritmik */
    if (lux < 1.0f) lux = 1.0f;
    float g = (log10f(lux) - 2.0f) / 3.0f;
    if (g < 0.0f) g = 0.0f;
    if (g > 1.0f) g = 1.0f;
    return g;
}

float ham_to_dis(int ham)
{
    float r = ham_to_direnc(ham);
    return 1.0f / (logf(r / NTC_R25) / NTC_BETA + 1.0f / 298.15f) - 273.15f;
}

void algilayici_oku(algilayici_t *a)
{
    a->ham_pot = ortalama_oku(ADC_CH_POT);
    a->ham_ldr = ortalama_oku(ADC_CH_LDR);
    a->ham_ntc = ortalama_oku(ADC_CH_NTC);
    a->hedef = ham_to_hedef(a->ham_pot);
    a->lux = ham_to_lux(a->ham_ldr);
    a->gunes = lux_to_gunes(a->lux);
    a->dis = ham_to_dis(a->ham_ntc);
}

buton_olay_t buton_yokla(gpio_num_t pin)
{
    int64_t simdi = esp_timer_get_time();
    for (unsigned i = 0; i < sizeof(s_buton) / sizeof(s_buton[0]); i++) {
        if (s_buton[i].pin != pin) continue;
        if (gpio_get_level(pin) == 0) {          /* basili */
            if (!s_buton[i].basili) {
                s_buton[i].basili = 1;
                s_buton[i].basma_us = simdi;
            }
            return BUTON_YOK;
        }
        if (s_buton[i].basili) {                 /* yeni birakildi */
            s_buton[i].basili = 0;
            int64_t sure = simdi - s_buton[i].basma_us;
            if (sure >= UZUN_BASMA_US) return BUTON_UZUN;
            if (sure >= DEBOUNCE_US) return BUTON_KISA;
        }
        return BUTON_YOK;
    }
    return BUTON_YOK;
}

void led_durum(int durum)
{
    gpio_set_level(PIN_LED_YESIL, durum == 0);
    gpio_set_level(PIN_LED_SARI, durum == 1);
    gpio_set_level(PIN_LED_KIRMIZI, durum == 2);
}

void pencere_yaz(float u)
{
    if (u < 0.0f) u = 0.0f;
    if (u > 1.0f) u = 1.0f;
    unsigned us = (unsigned)((float)PENCERE_KAPALI_US -
                             u * (float)(PENCERE_KAPALI_US - PENCERE_ACIK_US) + 0.5f);
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, gorev_hesapla(us)));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0));
}
