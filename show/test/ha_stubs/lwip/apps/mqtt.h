#pragma once
// Just enough of lwIP's MQTT client for HomeAssistant.cpp, recording what it
// does (see test_home_assistant.cpp).
#include "lwip/ip_addr.h"
typedef struct mqtt_client_s mqtt_client_t;
struct mqtt_connect_client_info_t {
    const char* client_id;
    const char* client_user;
    const char* client_pass;
    u16_t keep_alive;
    const char* will_topic;
    const char* will_msg;
    u8_t will_msg_len;
    u8_t will_qos;
    u8_t will_retain;
};
typedef enum {
    MQTT_CONNECT_ACCEPTED = 0,
    MQTT_CONNECT_REFUSED_PROTOCOL_VERSION = 1,
    MQTT_CONNECT_REFUSED_IDENTIFIER = 2,
    MQTT_CONNECT_REFUSED_SERVER = 3,
    MQTT_CONNECT_REFUSED_USERNAME_PASS = 4,
    MQTT_CONNECT_REFUSED_NOT_AUTHORIZED_ = 5,
    MQTT_CONNECT_DISCONNECTED = 256,
    MQTT_CONNECT_TIMEOUT = 257
} mqtt_connection_status_t;
#define MQTT_DATA_FLAG_LAST 1
typedef void (*mqtt_connection_cb_t)(mqtt_client_t*, void*, mqtt_connection_status_t);
typedef void (*mqtt_incoming_data_cb_t)(void*, const u8_t*, u16_t, u8_t);
typedef void (*mqtt_incoming_publish_cb_t)(void*, const char*, u32_t);
typedef void (*mqtt_request_cb_t)(void*, err_t);
mqtt_client_t* mqtt_client_new(void);
err_t mqtt_client_connect(mqtt_client_t*, const ip_addr_t*, u16_t, mqtt_connection_cb_t, void*,
                          const struct mqtt_connect_client_info_t*);
void mqtt_disconnect(mqtt_client_t*);
u8_t mqtt_client_is_connected(mqtt_client_t*);
void mqtt_set_inpub_callback(mqtt_client_t*, mqtt_incoming_publish_cb_t, mqtt_incoming_data_cb_t, void*);
err_t mqtt_sub_unsub(mqtt_client_t*, const char*, u8_t, mqtt_request_cb_t, void*, u8_t);
#define mqtt_subscribe(client, topic, qos, cb, arg) mqtt_sub_unsub(client, topic, qos, cb, arg, 1)
err_t mqtt_publish(mqtt_client_t*, const char*, const void*, u16_t, u8_t, u8_t, mqtt_request_cb_t, void*);
