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
#include "esp_websocket_client.h"
#include "mdns.h"
#include "cJSON.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "nvs_flash.h"

#include "config.h"   // Wi-Fi e backend

#define PIN_BUZZER  25
#define LUZ_CANAL   ADC_CHANNEL_6    // GPIO 34

static const char *SONS[] = { "ambulancia", "policia", "alarme", "robo" };

// Config vinda do backend
static volatile int  luz_minima = 20;
static volatile int  som = 0;
static volatile bool alarme = false;

static adc_oneshot_unit_handle_t adc;
static esp_websocket_client_handle_t ws;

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

static void ligar(int freq_hz) {
    ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0, freq_hz);
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 512);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static void silencio(void) {
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

// Espera ms; para se o alarme desligar ou o som mudar
static bool esperar(int ms, int s) {
    while (ms > 0) {
        if (!alarme || som != s) return false;
        int passo = ms < 20 ? ms : 20;
        vTaskDelay(pdMS_TO_TICKS(passo));
        ms -= passo;
    }
    return true;
}

static bool tocar(int freq_hz, int ms, int s) {
    ligar(freq_hz);
    return esperar(ms, s);
}

// Sons (~1 s cada)
static void som_ambulancia(int s) {
    if (tocar(1300, 400, s)) tocar(1750, 400, s);
}

static void som_policia(int s) {
    for (int f = 1000; f <= 2500; f += 50) if (!tocar(f, 15, s)) return;
    for (int f = 2500; f >= 1000; f -= 50) if (!tocar(f, 15, s)) return;
}

static void som_alarme(int s) {
    for (int i = 0; i < 4; i++) {
        if (!tocar(2500, 100, s)) return;
        silencio();
        if (!esperar(100, s)) return;
    }
}

static void som_robo(int s) {
    for (int i = 0; i < 10; i++) if (!tocar(1000 + esp_random() % 2500, 80, s)) return;
}

// Task do buzzer
static void tarefa_buzzer(void *arg) {
    while (1) {
        int s = som;
        if (alarme) {
            if      (s == 1) som_policia(s);
            else if (s == 2) som_alarme(s);
            else if (s == 3) som_robo(s);
            else             som_ambulancia(s);
            silencio();
        } else {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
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

// Backend (WebSocket)

// Recebe config: {"luzMinima":20,"som":"ambulancia"}
static void receber_config(const char *texto, size_t tamanho) {
    cJSON *raiz = cJSON_ParseWithLength(texto, tamanho);
    if (raiz == NULL) return;   // JSON inválido: mantém a config atual

    cJSON *luz = cJSON_GetObjectItem(raiz, "luzMinima");
    if (cJSON_IsNumber(luz)) luz_minima = luz->valueint;

    cJSON *nome = cJSON_GetObjectItem(raiz, "som");
    if (cJSON_IsString(nome)) {
        for (int i = 0; i < 4; i++) {
            if (strcmp(nome->valuestring, SONS[i]) == 0) som = i;
        }
    }

    cJSON_Delete(raiz);   // libera a memória do parse
    printf("Config: luzMinima=%d%% som=%s\n", luz_minima, SONS[som]);
}

static void ao_evento_ws(void *arg, esp_event_base_t base, int32_t id, void *evento) {
    esp_websocket_event_data_t *dados = evento;
    if (id == WEBSOCKET_EVENT_CONNECTED) {
        printf("WebSocket conectado\n");
    } else if (id == WEBSOCKET_EVENT_DATA && dados->op_code == 0x01) {   // 0x01 = texto
        receber_config(dados->data_ptr, dados->data_len);
    }
}

// Acha o IP do PC via mDNS e monta a URI
static void resolver_uri(char *uri, size_t tam) {
    esp_ip4_addr_t ip;
    mdns_init();
    while (mdns_query_a(BACKEND_HOST, 2000, &ip) != ESP_OK) {
        printf("Procurando %s.local...\n", BACKEND_HOST);
    }
    snprintf(uri, tam, "ws://" IPSTR ":5000/ws/esp", IP2STR(&ip));
    printf("Backend: %s\n", uri);
}

static void ws_conectar(void) {
    static char uri[128];
    resolver_uri(uri, sizeof(uri));
    esp_websocket_client_config_t cfg = { .uri = uri, .reconnect_timeout_ms = 2000 };
    ws = esp_websocket_client_init(&cfg);
    esp_websocket_register_events(ws, WEBSOCKET_EVENT_ANY, ao_evento_ws, NULL);
    esp_websocket_client_start(ws);
}

// Envia leitura: {"luz":75,"alarme":false}
static bool enviar_leitura(int luz, bool tocando) {
    if (!esp_websocket_client_is_connected(ws)) return false;
    char json[64];
    int n = snprintf(json, sizeof(json), "{\"luz\":%d,\"alarme\":%s}", luz, tocando ? "true" : "false");
    return esp_websocket_client_send_text(ws, json, n, pdMS_TO_TICKS(500)) >= 0;
}


static int64_t agora_ms(void) { return esp_timer_get_time() / 1000; }

void app_main(void) {
    buzzer_init();
    sensor_init();
    wifi_conectar();
    ligar(2000); vTaskDelay(pdMS_TO_TICKS(60)); silencio();   // Bip: conectou
    ws_conectar();
    xTaskCreate(tarefa_buzzer, "buzzer", 3072, NULL, 5, NULL);

    int64_t ultimo_envio = -100000;
    int ultima_luz = -100;
    bool ultimo_alarme = false;

    while (1) {
        int luz = ler_luz();
        alarme = luz < luz_minima;

        int64_t desde_envio = agora_ms() - ultimo_envio;
        bool mudou_alarme = alarme != ultimo_alarme;
        bool mudou_luz = abs(luz - ultima_luz) >= 5 && desde_envio >= 500;

        // Envia se mudou ou a cada 2 s
        if (mudou_alarme || mudou_luz || desde_envio >= 2000) {
            if (enviar_leitura(luz, alarme)) {
                ultima_luz = luz;
                ultimo_alarme = alarme;
                ultimo_envio = agora_ms();
            }
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
