// Checks the Home Assistant MQTT client (show/src/HomeAssistant.cpp) on a
// computer, with a pretend broker: it connects with a last will, subscribes,
// announces the light and its state (retained), re-announces when Home
// Assistant says "online", reads Home Assistant's commands into asks for
// core 0, sends state changes, and backs off and reconnects when the broker
// goes away or the WiFi drops. Build and run from the repo root:
//
//   c++ -std=c++17 -Wall -Wextra -DSHOW_WIFI=1 -DSHOW_MQTT=1
//       -Ishow/include -Ishow/test/ha_stubs show/test/test_home_assistant.cpp
//       show/src/HomeAssistant.cpp -o /tmp/test_home_assistant
//   /tmp/test_home_assistant [config.json]
//
// With a file name it also writes the discovery config there (to check it
// with python3 -m json.tool, say).

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "HomeAssistant.h"
#include "ShowLog.h"
#include "ShowTime.h"
#include "lwip/apps/mqtt.h"
#include "lwip/dns.h"
#include "pico/cyw43_arch.h"

using namespace show;

//
// What HomeAssistant.cpp needs from the rest of the show.

uint64_t fakeNowUs = 1000000;
fake_cyw43 cyw43_state = {{{{0x28, 0xcd, 0xc1, 0x0a, 0x0b, 0x0c}}}};

void show::showLog(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    printf("  log: ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}

const char* TimeService::hostName() { return "showtree"; }

//
// The pretend broker.

struct Message {
    std::string topic;
    std::string payload;
    int qos;
    bool retain;
};

struct mqtt_client_s {
    bool connected = false;
    mqtt_connection_cb_t connCb = nullptr;
    mqtt_incoming_publish_cb_t pubCb = nullptr;
    mqtt_incoming_data_cb_t dataCb = nullptr;
    mqtt_connect_client_info_t info = {};
    std::string clientId, user, pass, willTopic, willMsg;
};

static mqtt_client_s theClient;
static int connectCalls = 0;
static std::vector<Message> sent;
static std::vector<std::string> subscriptions;
static int publishRoom = 1000;  // ERR_MEM after this many

mqtt_client_t* mqtt_client_new() { return &theClient; }

err_t mqtt_client_connect(mqtt_client_t* c, const ip_addr_t*, u16_t,
                          mqtt_connection_cb_t cb, void*,
                          const mqtt_connect_client_info_t* info) {
    connectCalls++;
    c->connCb = cb;
    c->info = *info;
    c->clientId = info->client_id;
    c->user = info->client_user ? info->client_user : "";
    c->pass = info->client_pass ? info->client_pass : "";
    c->willTopic = info->will_topic ? info->will_topic : "";
    c->willMsg = info->will_msg ? info->will_msg : "";
    return ERR_OK;
}

void mqtt_disconnect(mqtt_client_t* c) { c->connected = false; }
u8_t mqtt_client_is_connected(mqtt_client_t* c) { return c->connected; }

void mqtt_set_inpub_callback(mqtt_client_t* c, mqtt_incoming_publish_cb_t p,
                             mqtt_incoming_data_cb_t d, void*) {
    c->pubCb = p;
    c->dataCb = d;
}

err_t mqtt_sub_unsub(mqtt_client_t*, const char* topic, u8_t, mqtt_request_cb_t,
                     void*, u8_t) {
    if (publishRoom <= 0) {
        return ERR_MEM;
    }
    publishRoom--;
    subscriptions.push_back(topic);
    return ERR_OK;
}

err_t mqtt_publish(mqtt_client_t*, const char* topic, const void* payload,
                   u16_t len, u8_t qos, u8_t retain, mqtt_request_cb_t, void*) {
    if (publishRoom <= 0) {
        return ERR_MEM;
    }
    publishRoom--;
    sent.push_back({topic, std::string((const char*)payload, len), qos,
                    retain != 0});
    return ERR_OK;
}

err_t dns_gethostbyname(const char*, ip_addr_t*, dns_found_callback, void*) {
    return ERR_ARG;  // Not used: the broker is an IP address here.
}

static void accept() {
    theClient.connected = true;
    theClient.connCb(&theClient, nullptr, MQTT_CONNECT_ACCEPTED);
}

static void drop(mqtt_connection_status_t why) {
    theClient.connected = false;
    theClient.connCb(&theClient, nullptr, why);
}

/// @brief The broker hands the client a message, in pieces of up to chunk.
static void deliver(const char* topic, const char* payload, int chunk = 1000) {
    int len = (int)strlen(payload);
    theClient.pubCb(nullptr, topic, (u32_t)len);
    int at = 0;
    do {
        int n = len - at < chunk ? len - at : chunk;
        theClient.dataCb(nullptr, (const u8_t*)payload + at, (u16_t)n,
                         at + n >= len ? MQTT_DATA_FLAG_LAST : 0);
        at += n;
    } while (at < len);
}

static const Message* lastOn(const char* topic) {
    for (int i = (int)sent.size() - 1; i >= 0; i--) {
        if (sent[i].topic == topic) {
            return &sent[i];
        }
    }
    return nullptr;
}

static int countOn(const char* topic) {
    int n = 0;
    for (const Message& m : sent) {
        n += m.topic == topic;
    }
    return n;
}

static int failures = 0;

static void check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) {
        failures++;
    }
}

static bool has(const std::string& s, const char* part) {
    return s.find(part) != std::string::npos;
}

static void pollFor(double seconds, bool wifi = true) {
    for (double t = 0; t < seconds; t += 0.05) {
        fakeNowUs += 50000;
        HomeAssistant::poll(wifi);
    }
}

static const char* const kEffects[] = {"Show", "Hearth", "Season's \"best\"",
                                       "Solid color"};

int main(int argc, char** argv) {
    HomeAssistant::init();
    check(HomeAssistant::enabled(), "enabled in a build with a broker");
    HomeAssistant::setLight("MegaTree", kEffects, 4);
    LightState st;
    st.on = true;
    st.brightness = 128;
    st.effect = 0;
    HomeAssistant::state(st);

    printf("Connecting\n");
    pollFor(0.1);
    check(connectCalls == 1, "connects once the WiFi is up");
    check(theClient.clientId == "showtree", "client id is the network name");
    check(theClient.user == "picoleds" && theClient.pass == "secret",
          "logs in with the user and password");
    check(theClient.willTopic == "picoleds/showtree/status" &&
              theClient.willMsg == "offline" && theClient.info.will_retain,
          "last will: offline, retained, on the status topic");
    pollFor(1);
    check(connectCalls == 1, "doesn't connect again while waiting");

    //
    // The first sends find the buffers nearly full: what's left is sent on
    // the next polls.
    publishRoom = 2;
    accept();
    pollFor(0.05);
    check(sent.size() + subscriptions.size() == 2, "sends what fits");
    publishRoom = 1000;
    pollFor(0.2);
    const Message* status = lastOn("picoleds/showtree/status");
    check(status && status->payload == "online" && status->retain,
          "says online, retained");
    const Message* config = lastOn("homeassistant/light/showtree/config");
    check(config != nullptr && config->retain, "announces, retained");
    if (config) {
        const std::string& c = config->payload;
        printf("  config (%d bytes): %s\n", (int)c.size(), c.c_str());
        check(has(c, "\"unique_id\":\"picoleds_showtree\""), "unique_id");
        check(has(c, "\"default_entity_id\":\"light.showtree\""),
              "default entity id");
        check(has(c, "\"schema\":\"json\""), "JSON schema");
        check(has(c, "\"command_topic\":\"picoleds/showtree/set\""),
              "command topic");
        check(has(c, "\"state_topic\":\"picoleds/showtree/state\""),
              "state topic");
        check(has(c, "\"availability_topic\":\"picoleds/showtree/status\""),
              "availability topic");
        check(has(c, "\"brightness\":true"), "brightness");
        check(has(c, "\"supported_color_modes\":[\"rgb\"]"), "rgb");
        check(has(c, "\"effect_list\":[\"Show\",\"Hearth\",\"Season's "
                     "\\\"best\\\"\",\"Solid color\"]"),
              "effect list, escaped");
        check(has(c, "\"identifiers\":[\"picoleds_showtree\"]") &&
                  has(c, "\"name\":\"MegaTree\"") &&
                  has(c, "28:cd:c1:0a:0b:0c"),
              "device: id, name, MAC");
        if (argc > 1) {
            FILE* f = fopen(argv[1], "w");
            fputs(c.c_str(), f);
            fclose(f);
        }
    }
    const Message* state = lastOn("picoleds/showtree/state");
    check(state && state->retain &&
              state->payload ==
                  "{\"state\":\"ON\",\"brightness\":128,\"color_mode\":\"rgb\","
                  "\"color\":{\"r\":255,\"g\":255,\"b\":255},\"effect\":\"Show\"}",
          "state, retained");
    if (state) {
        printf("  state: %s\n", state->payload.c_str());
    }
    bool subSet = false, subHa = false;
    for (auto& s : subscriptions) {
        subSet |= s == "picoleds/showtree/set";
        subHa |= s == "homeassistant/status";
    }
    check(subSet && subHa, "subscribes to its set topic and homeassistant/status");

    printf("State changes\n");
    size_t before = sent.size();
    pollFor(1);
    check(sent.size() == before, "nothing new, nothing sent");
    st.on = false;
    HomeAssistant::state(st);
    pollFor(0.1);
    state = lastOn("picoleds/showtree/state");
    check(state && has(state->payload, "\"state\":\"OFF\""),
          "a change at the prop is sent");

    printf("Commands\n");
    LightAsk ask;
    check(!HomeAssistant::take(ask), "no ask yet");
    deliver("picoleds/showtree/set", "{\"state\":\"ON\"}");
    check(HomeAssistant::take(ask) && ask.on == 1 && ask.brightness < 0 &&
              !ask.hasColor && ask.effect < 0,
          "on");
    check(!HomeAssistant::take(ask), "taken once");
    deliver("picoleds/showtree/set",
            "{\"state\": \"ON\", \"brightness\": 77, \"color\": {\"r\": 255, "
            "\"g\": 10, \"b\": 0}, \"transition\": 2}",
            7);
    check(HomeAssistant::take(ask) && ask.on == 1 && ask.brightness == 77 &&
              ask.hasColor && ask.r == 255 && ask.g == 10 && ask.b == 0,
          "brightness and color, in pieces");
    deliver("picoleds/showtree/set",
            "{\"state\":\"ON\",\"effect\":\"Season's \\\"best\\\"\"}");
    check(HomeAssistant::take(ask) && ask.effect == 2, "effect by name");
    deliver("picoleds/showtree/set", "{\"state\":\"ON\",\"effect\":\"Disco\"}");
    check(HomeAssistant::take(ask) && ask.on == 1 && ask.effect < 0,
          "unknown effect ignored");
    deliver("picoleds/showtree/set", "{\"state\":\"OFF\"}");
    deliver("picoleds/showtree/set", "{\"brightness\":200}");
    check(HomeAssistant::take(ask) && ask.on == 0 && ask.brightness == 200,
          "two asks between frames merge");
    deliver("picoleds/other/set", "{\"state\":\"OFF\"}");
    check(!HomeAssistant::take(ask), "another prop's command ignored");

    printf("Home Assistant restarts\n");
    int configs = countOn("homeassistant/light/showtree/config");
    deliver("homeassistant/status", "offline");
    pollFor(0.1);
    check(countOn("homeassistant/light/showtree/config") == configs,
          "offline: nothing");
    deliver("homeassistant/status", "online");
    pollFor(0.1);
    check(countOn("homeassistant/light/showtree/config") == configs + 1,
          "online: announces again");

    printf("A new effect list\n");
    HomeAssistant::setLight("MegaTree", kEffects, 3);
    pollFor(0.1);
    check(countOn("homeassistant/light/showtree/config") == configs + 2,
          "announces again");

    printf("The broker goes away\n");
    drop(MQTT_CONNECT_DISCONNECTED);
    int calls = connectCalls;
    pollFor(1.5);
    check(connectCalls == calls, "waits before trying again");
    pollFor(1);
    check(connectCalls == calls + 1, "tries again after 2 s");
    pollFor(16);  // No answer in 15 s: gives up on it,
    pollFor(2);
    check(connectCalls == calls + 1, "gives up on a connect with no answer, "
                                     "then waits 4 s");
    pollFor(1);
    check(connectCalls == calls + 2, "and tries again");
    accept();
    int onlines = countOn("picoleds/showtree/status");
    pollFor(0.1);
    check(countOn("picoleds/showtree/status") == onlines + 1,
          "online again after reconnecting");

    printf("The WiFi drops\n");
    pollFor(5, false);
    check(!theClient.connected, "disconnects");
    calls = connectCalls;
    pollFor(0.1);
    check(connectCalls == calls + 1, "connects as soon as the WiFi is back");
    drop(MQTT_CONNECT_REFUSED_USERNAME_PASS);
    pollFor(0.1);
    check(connectCalls == calls + 1, "a refused login waits too");

    printf("%s\n", failures ? "FAILED" : "All good");
    return failures ? 1 : 0;
}
