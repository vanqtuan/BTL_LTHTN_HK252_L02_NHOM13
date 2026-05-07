#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "nvs_flash.h"
#include "esp_http_client.h"

static const char *TAG = "GATEWAY";

// [QUAN TRỌNG 1] ĐIỀN WIFI VÀ PASS
#define ESP_WIFI_SSID      "C03.04"
#define ESP_WIFI_PASS      "toiyeubachkhoa"
#define ESP_MAXIMUM_RETRY  5

// [QUAN TRỌNG 2] ĐIỀN IP LAPTOP
#define LOCAL_SERVER_URL "http://192.168.100.221:5000/api/update"

static EventGroupHandle_t s_wifi_event_group;
#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1
static int s_retry_num = 0;

// [SỬA ĐỔI] CHUYỂN SANG UART2 ĐỂ TRÁNH XUNG ĐỘT VỚI SERIAL MONITOR
#define UART_NUM       UART_NUM_0
#define TXD_PIN        (GPIO_NUM_1) 
#define RXD_PIN        (GPIO_NUM_3) 
#define BUF_SIZE       (1024)
static QueueHandle_t uart_queue;

// --- 1. XỬ LÝ SỰ KIỆN WIFI ---
static void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_retry_num < ESP_MAXIMUM_RETRY) {
            esp_wifi_connect();
            s_retry_num++;
            ESP_LOGI(TAG, "Thử kết nối lại WiFi... %d", s_retry_num);
        } else {
            xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        ESP_LOGI(TAG, "KẾT NỐI WIFI THÀNH CÔNG! IP ESP32: " IPSTR, IP2STR(&event->ip_info.ip));
        s_retry_num = 0;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

void wifi_init_sta(void) {
    s_wifi_event_group = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_instance_t instance_any_id, instance_got_ip;
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, &instance_any_id));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, &instance_got_ip));

    wifi_config_t wifi_config = {
        .sta = { .ssid = ESP_WIFI_SSID, .password = ESP_WIFI_PASS, .threshold.authmode = WIFI_AUTH_WPA2_PSK },
    };
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    
    xEventGroupWaitBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT, pdFALSE, pdFALSE, portMAX_DELAY);
}

// --- 2. TÍNH CRC CRC16 CCITT-FALSE ---
static uint16_t crc16_ccitt(const uint8_t *data, uint8_t len) {
    uint16_t crc = 0xFFFF;
    for (uint8_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (uint8_t j = 0; j < 8; j++) {
            crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

// --- 3. GIẢI MÃ UART VÀ BẮN HTTP POST ---
void process_valid_frame(uint8_t *payload) {
    // payload[0] tương ứng với CMD. Bỏ qua nếu không phải là IAQ_FRAME_DATA (0x02)
    if (payload[0] != 0x02) return; 

    uint8_t id  = payload[1];
    uint16_t cur_raw  = (payload[2] << 8) | payload[3];
    uint16_t pred_raw = (payload[4] << 8) | payload[5];

    float cur_val = 0, pred_val = 0;
    if (id == 0 || id == 2) { 
        cur_val  = cur_raw / 10.0f; pred_val = pred_raw / 10.0f;
    } else if (id == 1 || id == 3) { 
        cur_val  = cur_raw / 1000.0f; pred_val = pred_raw / 1000.0f;
    } else return;

    char json_payload[100];
    if (id == 0) snprintf(json_payload, sizeof(json_payload), "{\"curr_iaq\":%.1f, \"pred_iaq\":%.1f}", cur_val, pred_val);
    else if (id == 1) snprintf(json_payload, sizeof(json_payload), "{\"curr_tvoc\":%.3f, \"pred_tvoc\":%.3f}", cur_val, pred_val);
    else if (id == 2) snprintf(json_payload, sizeof(json_payload), "{\"curr_eco2\":%.1f, \"pred_eco2\":%.1f}", cur_val, pred_val);
    else if (id == 3) snprintf(json_payload, sizeof(json_payload), "{\"curr_etoh\":%.3f, \"pred_etoh\":%.3f}", cur_val, pred_val);

    esp_http_client_config_t config = {
        .url = LOCAL_SERVER_URL,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 2000, 
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, json_payload, strlen(json_payload));
    
    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Đã gửi POST (%d): %s", id, json_payload);
    } else {
        ESP_LOGE(TAG, "Lỗi gửi POST: %s", esp_err_to_name(err));
    }
    esp_http_client_cleanup(client);
}

// --- 4. MÁY TRẠNG THÁI (STATE MACHINE) NHẬN UART ---
void parse_uart_stream(uint8_t *data, int length) {
    typedef enum { WAIT_STX, WAIT_LEN, WAIT_PAYLOAD, WAIT_CRC_H, WAIT_CRC_L, WAIT_ETX } state_t;
    static state_t state = WAIT_STX;
    static uint8_t crc_buf[16], crc_idx = 0, payload_idx = 0;
    static uint16_t recv_crc = 0;

    for (int i = 0; i < length; i++) {
        uint8_t byte = data[i];
        switch (state) {
            case WAIT_STX:
                if (byte == 0xAA) { state = WAIT_LEN; crc_idx = 0; }
                break;
            case WAIT_LEN:
                crc_buf[crc_idx++] = byte; 
                payload_idx = 0;
                // [SỬA ĐỔI] Board Master truyền LEN = 5.
                if (byte == 5) { 
                    state = WAIT_PAYLOAD; 
                } else { 
                    state = WAIT_STX; 
                }
                break;
            case WAIT_PAYLOAD:
                crc_buf[crc_idx++] = byte; 
                payload_idx++;
                // [SỬA ĐỔI] Master thực tế truyền 6 byte payload (CMD, ID, 4 byte Data).
                if (payload_idx == 6) { 
                    state = WAIT_CRC_H; 
                }
                break;
            case WAIT_CRC_H: 
                recv_crc = byte << 8; 
                state = WAIT_CRC_L; 
                break;
            case WAIT_CRC_L: 
                recv_crc |= byte; 
                state = WAIT_ETX; 
                break;
            case WAIT_ETX:
                if (byte == 0x55) {
                    // Truyền 7 byte vào crc bao gồm: LEN, CMD, ID, 4 byte dữ liệu
                    uint16_t calc_crc = crc16_ccitt(crc_buf, crc_idx);
                    if (calc_crc == recv_crc) {
                        process_valid_frame(&crc_buf[1]); // Bắt đầu tính payload từ CMD (bỏ qua LEN)
                    } else { 
                        ESP_LOGE(TAG, "Lỗi CRC! Calc: %04X, Recv: %04X", calc_crc, recv_crc);
                    }
                }
                state = WAIT_STX;
                break;
        }
    }
}

// --- 5. TASK LẮNG NGHE UART LIÊN TỤC ---
void uart_event_task(void *pvParameters) {
    uart_event_t event;
    uint8_t* dtmp = (uint8_t*) malloc(BUF_SIZE);
    for(;;) {
        if(xQueueReceive(uart_queue, (void * )&event, (TickType_t)portMAX_DELAY)) {
            if(event.type == UART_DATA) {
                int len = uart_read_bytes(UART_NUM, dtmp, event.size, portMAX_DELAY);
                if(len > 0) parse_uart_stream(dtmp, len);
            } else {
                uart_flush_input(UART_NUM); xQueueReset(uart_queue);
            }
        }
    }
    free(dtmp); vTaskDelete(NULL);
}

void app_main(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
      ESP_ERROR_CHECK(nvs_flash_erase()); ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_LOGI(TAG, "=======================================");
    ESP_LOGI(TAG, " START LOCAL EDGE GATEWAY");
    ESP_LOGI(TAG, "=======================================");

    wifi_init_sta();

    uart_config_t uart_config = {
        .baud_rate = 115200, .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_APB,
    };
    uart_param_config(UART_NUM, &uart_config);
    uart_set_pin(UART_NUM, TXD_PIN, RXD_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    uart_driver_install(UART_NUM, BUF_SIZE * 2, BUF_SIZE * 2, 20, &uart_queue, 0);

    xTaskCreate(uart_event_task, "uart_event_task", 4096, NULL, 5, NULL);
}