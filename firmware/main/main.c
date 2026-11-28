// Firmware: Monitor de Luz
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "driver/ledc.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_http_client.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "nvs_flash.h"

#include "config.h"   // Wi-Fi e backend

#define PIN_BUZZER  25
#define LUZ_CANAL   ADC_CHANNEL_6    // GPIO 34

// Config vinda do backend
static int  luz_minima = 20;
static char som[16]    = "ambulancia";

static adc_oneshot_unit_handle_t adc;

// Sensor de luz

static void sensor_init(void) {
    adc_oneshot_unit_init_cfg_t unidade = { .unit_id = ADC_UNIT_1 };
    adc_oneshot_new_unit(&unidade, &adc);
    adc_oneshot_chan_cfg_t canal = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12 };
    adc_oneshot_config_channel(adc, LUZ_CANAL, &canal);
}

// Luz em % (100 = claro)
static int ler_luz(void) {
    int bruto = 0;
    adc_oneshot_read(adc, LUZ_CANAL, &bruto);
    return 100 - bruto * 100 / 4095;
}

// Buzzer

static void buzzer_init(void) {
    ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0, .freq_hz = 1000, .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&timer);
    ledc_channel_config_t canal = {
        .gpio_num = PIN_BUZZER, .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .duty = 0,
    };
    ledc_channel_config(&canal);
}

// Toca frequência por ms
static void tocar(int freq_hz, int ms) {
    ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0, freq_hz);
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 512);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
    vTaskDelay(pdMS_TO_TICKS(ms));
}

static void silencio(void) {
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

// Sons (~1 s cada)
static void som_ambulancia(void) {
    tocar(1300, 400);
    tocar(1750, 400);
}

static void som_policia(void) {
    for (int f = 1000; f <= 2500; f += 50) tocar(f, 15);
    for (int f = 2500; f >= 1000; f -= 50) tocar(f, 15);
}

static void som_alarme(void) {
    for (int i = 0; i < 4; i++) {
        tocar(2500, 100);
        silencio();
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

static void som_robo(void) {
    for (int i = 0; i < 10; i++) tocar(1000 + esp_random() % 2500, 80);
}

static void tocar_som_escolhido(void) {
    if      (strcmp(som, "policia") == 0) som_policia();
    else if (strcmp(som, "alarme")  == 0) som_alarme();
    else if (strcmp(som, "robo")    == 0) som_robo();
    else                                  som_ambulancia();
    silencio();
}

// Wi-Fi

static EventGroupHandle_t eventos_wifi;
#define WIFI_CONECTADO BIT0

static void ao_evento_wifi(void *arg, esp_event_base_t base, int32_t id, void *dados) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        printf("Wi-Fi caiu, reconectando...\n");
        xEventGroupClearBits(eventos_wifi, WIFI_CONECTADO);
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ip = dados;
        printf("Wi-Fi conectado! IP do ESP32: " IPSTR "\n", IP2STR(&ip->ip_info.ip));
        xEventGroupSetBits(eventos_wifi, WIFI_CONECTADO);
    }
}

static void wifi_conectar(void) {
    nvs_flash_init();
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t padrao = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&padrao);
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, ao_evento_wifi, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, ao_evento_wifi, NULL);

    wifi_config_t config = { 0 };
    strncpy((char *)config.sta.ssid, WIFI_SSID, sizeof(config.sta.ssid));
    strncpy((char *)config.sta.password, WIFI_SENHA, sizeof(config.sta.password));
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &config);
    esp_wifi_start();

    eventos_wifi = xEventGroupCreate();
    printf("Conectando ao Wi-Fi...\n");
    xEventGroupWaitBits(eventos_wifi, WIFI_CONECTADO, false, true, portMAX_DELAY);
}

// Backend (HTTP)

// GET /config
static void buscar_config(void) {
    esp_http_client_config_t cfg = { .url = BACKEND_URL "/config", .timeout_ms = 3000 };
    esp_http_client_handle_t cliente = esp_http_client_init(&cfg);

    char corpo[128] = { 0 };
    if (esp_http_client_open(cliente, 0) == ESP_OK) {
        esp_http_client_fetch_headers(cliente);
        esp_http_client_read(cliente, corpo, sizeof(corpo) - 1);
    }
    esp_http_client_cleanup(cliente);

    // Lê campos do JSON
    char *p = strstr(corpo, "\"luzMinima\":");
    if (p) luz_minima = atoi(p + strlen("\"luzMinima\":"));
    p = strstr(corpo, "\"som\":\"");
    if (p) sscanf(p + strlen("\"som\":\""), "%15[^\"]", som);

    if (corpo[0]) printf("Config: luzMinima=%d%% som=%s\n", luz_minima, som);
    else          printf("Falha ao buscar config (backend ligado?)\n");
}

// POST /leituras
static void enviar_leitura(int luz, bool alarme) {
    char json[64];
    snprintf(json, sizeof(json), "{\"luz\":%d,\"alarme\":%s}", luz, alarme ? "true" : "false");

    esp_http_client_config_t cfg = {
        .url = BACKEND_URL "/leituras", .method = HTTP_METHOD_POST, .timeout_ms = 3000,
    };
    esp_http_client_handle_t cliente = esp_http_client_init(&cfg);
    esp_http_client_set_header(cliente, "Content-Type", "application/json");
    esp_http_client_set_post_field(cliente, json, strlen(json));

    if (esp_http_client_perform(cliente) == ESP_OK)
        printf("Enviado %s -> %d\n", json, esp_http_client_get_status_code(cliente));
    else
        printf("Falha ao enviar leitura (backend ligado?)\n");
    esp_http_client_cleanup(cliente);
}

// Loop principal
static int64_t agora_ms(void) { return esp_timer_get_time() / 1000; }

void app_main(void) {
    buzzer_init();
    sensor_init();
    wifi_conectar();
    tocar(2000, 60); silencio();             // Bip: conectou

    int64_t ultima_config = -100000, ultimo_envio = -100000;

    while (1) {
        int  luz    = ler_luz();
        bool alarme = luz < luz_minima;

        if (agora_ms() - ultima_config >= 5000) {
            buscar_config();
            ultima_config = agora_ms();
        }
        if (agora_ms() - ultimo_envio >= 2000) {
            enviar_leitura(luz, alarme);
            ultimo_envio = agora_ms();
        }

        if (alarme) tocar_som_escolhido();
        else        vTaskDelay(pdMS_TO_TICKS(200));
    }
}
