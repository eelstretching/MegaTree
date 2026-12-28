#include "HomeAssistant.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ShowLog.h"
#include "ShowTime.h"
#include "pico/critical_section.h"
#include "pico/stdlib.h"
#include "show_version.h"

#if SHOW_WIFI && SHOW_MQTT
#include "lwip/apps/mqtt.h"
#include "lwip/dns.h"
#include "lwip/ip_addr.h"
#include "pico/cyw43_arch.h"
#include "wifi_secrets.h"
#endif

namespace show {

#if SHOW_WIFI && SHOW_MQTT

//
// What the two cores share, under the lock: the light's name and effects
// (core 0 sets them, with a count that goes up each time so core 1 knows to
// announce again), how the lights are (core 0), and what Home Assistant
// asked for (core 1) until core 0 takes it.
static critical_section_t lock;
static const char* lightName = nullptr;
static const char* const* effects = nullptr;
static int effectCount = 0;
static volatile uint32_t lightVersion = 0;
static LightState current;
static volatile bool haveState = false;
static LightAsk pending;
static volatile bool askPending = false;
//
// Core 1's word on the connection, for printStatus().
static volatile bool connectedNow = false;
static volatile uint32_t connects = 0;
static volatile uint32_t asksTaken = 0;
static char lastProblem[48] = "";

void HomeAssistant::init() { critical_section_init(&lock); }

bool HomeAssistant::enabled() { return true; }

void HomeAssistant::setLight(const char* name, const char* const* list,
                             int count) {
    critical_section_enter_blocking(&lock);
    lightName = name;
    effects = list;
    effectCount = count;
    lightVersion = lightVersion + 1;
    critical_section_exit(&lock);
}

bool HomeAssistant::take(LightAsk& ask) {
    if (!askPending) {
        return false;
    }
    critical_section_enter_blocking(&lock);
    ask = pending;
    pending = LightAsk();
    askPending = false;
    critical_section_exit(&lock);
    return true;
}

void HomeAssistant::state(const LightState& s) {
    if (haveState && s == current) {
        return;  // Nothing new (most frames): no lock.
    }
    critical_section_enter_blocking(&lock);
    current = s;
    haveState = true;
    critical_section_exit(&lock);
}

void HomeAssistant::printStatus() {
    printf("      Home Assistant: MQTT %s %s:%u%s%s (connected %lu time%s, %lu "
           "ask%s)\n",
           connectedNow ? "connected to" : "NOT connected to", SHOW_MQTT_HOST,
           (unsigned)SHOW_MQTT_PORT, lastProblem[0] && !connectedNow ? ": " : "",
           connectedNow ? "" : lastProblem, (unsigned long)connects,
           connects == 1 ? "" : "s", (unsigned long)asksTaken,
           asksTaken == 1 ? "" : "s");
}

//
// Core 1: the MQTT client.

static constexpr uint16_t kKeepAliveS = 30;
// Waits between tries to connect, after each failure in a row (then the
// last, for good).
static constexpr uint8_t kRetryS[] = {2, 4, 8, 16, 30, 60};
// A connect that hasn't been answered in this long is given up on.
static constexpr uint64_t kConnectTimeoutUs = 15ull * 1000000;

enum class Conn : uint8_t { IDLE, RESOLVING, CONNECTING, CONNECTED };
static Conn conn = Conn::IDLE;
static mqtt_client_t* client = nullptr;
static uint64_t nextTryUs = 0;
static uint64_t triedAtUs = 0;
static uint32_t failures = 0;
static ip_addr_t brokerIp;
static volatile bool resolved = false;
static volatile bool resolveFailed = false;

// What's due to be sent: each stays set until mqtt_publish takes it (it says
// ERR_MEM while its buffers are full, and we try again next loop).
static bool sendOnline = false;
static bool sendConfig = false;
static bool sendState = false;
static bool subscribeSet = false;
static bool subscribeHa = false;
static uint32_t announcedVersion = 0;
static LightState published;
static bool havePublished = false;

static char node[40];           // the prop's network name: showtree
static char topicConfig[80];    // homeassistant/light/showtree/config
static char topicState[64];     // picoleds/showtree/state
static char topicSet[64];       // picoleds/showtree/set
static char topicStatus[64];    // picoleds/showtree/status
static char uniqueId[56];       // picoleds_showtree
static constexpr char kHaStatus[] = "homeassistant/status";

// An incoming message: which topic, and its payload so far.
enum class Inbox : uint8_t { NONE, SET, HA_STATUS };
static Inbox inbox = Inbox::NONE;
static char inBuf[512];
static int inLen = 0;
static bool inTooLong = false;

static void problem(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void problem(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(lastProblem, sizeof lastProblem, fmt, ap);
    va_end(ap);
    showLog("MQTT: %s", lastProblem);
}

/// @brief Topics and ids, from the network name (showtree), once.
static void makeNames() {
    if (node[0]) {
        return;
    }
    const char* host = TimeService::hostName();
    if (host[0]) {
        snprintf(node, sizeof node, "%s", host);
    } else {
        const uint8_t* m = cyw43_state.netif[CYW43_ITF_STA].hwaddr;
        snprintf(node, sizeof node, "picoleds-%02x%02x%02x", m[3], m[4], m[5]);
    }
    //
    // Topics and ids use letters, digits, - and _ only.
    for (char* p = node; *p; p++) {
        char c = *p;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ok) {
            *p = '_';
        }
    }
    snprintf(topicConfig, sizeof topicConfig, "homeassistant/light/%s/config",
             node);
    snprintf(topicState, sizeof topicState, "picoleds/%s/state", node);
    snprintf(topicSet, sizeof topicSet, "picoleds/%s/set", node);
    snprintf(topicStatus, sizeof topicStatus, "picoleds/%s/status", node);
    snprintf(uniqueId, sizeof uniqueId, "picoleds_%s", node);
}

/// @brief Appends to a buffer, never past its end.
struct Out {
    char* buf;
    int size;
    int len = 0;
    bool full = false;
    void add(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
        if (full) {
            return;
        }
        va_list ap;
        va_start(ap, fmt);
        int n = vsnprintf(buf + len, size - len, fmt, ap);
        va_end(ap);
        if (n < 0 || n >= size - len) {
            full = true;
            buf[len] = 0;
            return;
        }
        len += n;
    }
    /// @brief A JSON string, quoted and escaped.
    void str(const char* s) {
        add("\"");
        for (; *s && !full; s++) {
            unsigned char c = (unsigned char)*s;
            if (c == '"' || c == '\\') {
                add("\\%c", c);
            } else if (c < 0x20) {
                add("\\u%04x", c);
            } else {
                add("%c", c);
            }
        }
        add("\"");
    }
};

#if defined(LED_PROCESSOR_BOARD)
static constexpr char kModel[] = "LED processor board (RP2350B)";
#elif defined(LED_BUDGET_BOARD)
static constexpr char kModel[] = "LED budget board (Pico 2 W)";
#else
static constexpr char kModel[] = "Pico 2 W";
#endif

static char configBuf[3072];
static char stateBuf[256];

/// @brief The discovery config: a JSON-schema light with brightness, RGB and
/// the effects, the availability topic, and the device it belongs to.
static int buildConfig(uint32_t& version) {
    critical_section_enter_blocking(&lock);
    const char* name = lightName;
    const char* const* list = effects;
    int count = effectCount;
    version = lightVersion;
    critical_section_exit(&lock);

    const uint8_t* m = cyw43_state.netif[CYW43_ITF_STA].hwaddr;
    Out o{configBuf, sizeof configBuf};
    o.add("{\"name\":null,\"unique_id\":");
    o.str(uniqueId);
    //
    // The entity id Home Assistant gives it at first, light.showtree (only
    // letters, digits and _ there). (object_id did this until HA 2026.4.)
    char entity[48];
    snprintf(entity, sizeof entity, "light.%s", node);
    for (char* p = entity + 6; *p; p++) {
        *p = (*p >= 'A' && *p <= 'Z') ? (char)(*p - 'A' + 'a')
             : ((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9')) ? *p
                                                                     : '_';
    }
    o.add(",\"default_entity_id\":");
    o.str(entity);
    o.add(",\"schema\":\"json\",\"command_topic\":");
    o.str(topicSet);
    o.add(",\"state_topic\":");
    o.str(topicState);
    o.add(",\"availability_topic\":");
    o.str(topicStatus);
    o.add(",\"brightness\":true,\"supported_color_modes\":[\"rgb\"]");
    if (count > 0) {
        o.add(",\"effect\":true,\"effect_list\":[");
        for (int i = 0; i < count; i++) {
            if (i > 0) {
                o.add(",");
            }
            o.str(list[i]);
        }
        o.add("]");
    }
    o.add(",\"device\":{\"identifiers\":[");
    o.str(uniqueId);
    o.add("],\"connections\":[[\"mac\",\"%02x:%02x:%02x:%02x:%02x:%02x\"]],",
          m[0], m[1], m[2], m[3], m[4], m[5]);
    o.add("\"name\":");
    o.str(name != nullptr ? name : node);
    o.add(",\"manufacturer\":\"PicoLEDs\",\"model\":");
    o.str(kModel);
    o.add(",\"sw_version\":");
    o.str(SHOW_BUILD_VERSION);
    o.add(",\"configuration_url\":\"http://%s.local/\"}", node);
    o.add(",\"origin\":{\"name\":\"MegaTree show firmware\"}}");
    if (o.full) {
        problem("discovery config too long for its buffer");
        return -1;
    }
    return o.len;
}

static int buildState(const LightState& s) {
    critical_section_enter_blocking(&lock);
    const char* const* list = effects;
    int count = effectCount;
    critical_section_exit(&lock);
    Out o{stateBuf, sizeof stateBuf};
    o.add("{\"state\":\"%s\",\"brightness\":%u,\"color_mode\":\"rgb\","
          "\"color\":{\"r\":%u,\"g\":%u,\"b\":%u}",
          s.on ? "ON" : "OFF", (unsigned)s.brightness, (unsigned)s.r,
          (unsigned)s.g, (unsigned)s.b);
    if (s.effect >= 0 && s.effect < count) {
        o.add(",\"effect\":");
        o.str(list[s.effect]);
    }
    o.add("}");
    return o.full ? -1 : o.len;
}

//
// Reading Home Assistant's commands: small, flat JSON like
//   {"state":"ON","brightness":120,"color":{"r":255,"g":0,"b":0},
//    "effect":"Candy cane","transition":2}
// so it's enough to find each key and read what follows it.

/// @brief Where key's value starts in json (after the colon), or nullptr.
static const char* jsonValue(const char* json, const char* key) {
    char quoted[24];
    snprintf(quoted, sizeof quoted, "\"%s\"", key);
    const char* p = strstr(json, quoted);
    if (p == nullptr) {
        return nullptr;
    }
    p += strlen(quoted);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    if (*p != ':') {
        return nullptr;
    }
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    return p;
}

/// @brief Reads a JSON string value into out; false if it isn't one.
static bool jsonString(const char* p, char* out, int size) {
    if (p == nullptr || *p != '"') {
        return false;
    }
    p++;
    int n = 0;
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\' && *p) {
            c = *p++;
            if (c == 'u') {
                //
                // \u00XX for the ASCII we send; anything else won't match an
                // effect anyway.
                char hex[5] = {};
                for (int i = 0; i < 4 && *p; i++) {
                    hex[i] = *p++;
                }
                c = (char)strtol(hex, nullptr, 16);
            } else if (c == 'n') {
                c = '\n';
            } else if (c == 't') {
                c = '\t';
            }
        }
        if (n < size - 1) {
            out[n++] = c;
        }
    }
    out[n] = 0;
    return *p == '"';
}

static bool jsonInt(const char* p, int& v) {
    if (p == nullptr || !((*p >= '0' && *p <= '9') || *p == '-')) {
        return false;
    }
    v = atoi(p);
    return true;
}

static uint8_t clamp255(int v) {
    return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

/// @brief A command from Home Assistant, merged into whatever core 0 hasn't
/// taken yet.
static void handleSet(const char* json) {
    LightAsk ask;
    char text[48];
    if (jsonString(jsonValue(json, "state"), text, sizeof text)) {
        if (strcmp(text, "ON") == 0) {
            ask.on = 1;
        } else if (strcmp(text, "OFF") == 0) {
            ask.on = 0;
        }
    }
    int v;
    if (jsonInt(jsonValue(json, "brightness"), v)) {
        if (v <= 0) {
            ask.on = 0;
        } else {
            ask.brightness = clamp255(v);
        }
    }
    const char* color = jsonValue(json, "color");
    if (color != nullptr && *color == '{') {
        int r, g, b;
        if (jsonInt(jsonValue(color, "r"), r) &&
            jsonInt(jsonValue(color, "g"), g) &&
            jsonInt(jsonValue(color, "b"), b)) {
            ask.hasColor = true;
            ask.r = clamp255(r);
            ask.g = clamp255(g);
            ask.b = clamp255(b);
        }
    }
    bool unknownEffect = false;
    if (jsonString(jsonValue(json, "effect"), text, sizeof text)) {
        critical_section_enter_blocking(&lock);
        for (int i = 0; i < effectCount; i++) {
            if (strcmp(effects[i], text) == 0) {
                ask.effect = (int16_t)i;
                break;
            }
        }
        critical_section_exit(&lock);
        unknownEffect = ask.effect < 0;
    }
    if (unknownEffect) {
        showLog("MQTT: no effect called \"%s\"", text);
    }
    if (ask.on < 0 && ask.brightness < 0 && !ask.hasColor && ask.effect < 0) {
        return;
    }
    critical_section_enter_blocking(&lock);
    if (ask.on >= 0) {
        pending.on = ask.on;
    }
    if (ask.brightness >= 0) {
        pending.brightness = ask.brightness;
    }
    if (ask.hasColor) {
        pending.hasColor = true;
        pending.r = ask.r;
        pending.g = ask.g;
        pending.b = ask.b;
    }
    if (ask.effect >= 0) {
        pending.effect = ask.effect;
    }
    askPending = true;
    critical_section_exit(&lock);
    asksTaken = asksTaken + 1;
}

static void incomingPublish(void*, const char* topic, u32_t totalLen) {
    inLen = 0;
    inTooLong = totalLen >= sizeof inBuf;
    inbox = strcmp(topic, topicSet) == 0      ? Inbox::SET
            : strcmp(topic, kHaStatus) == 0   ? Inbox::HA_STATUS
                                              : Inbox::NONE;
}

static void incomingData(void*, const u8_t* data, u16_t len, u8_t flags) {
    if (inbox != Inbox::NONE && !inTooLong) {
        int room = (int)sizeof inBuf - 1 - inLen;
        int n = len < room ? len : room;
        memcpy(inBuf + inLen, data, n);
        inLen += n;
    }
    if (!(flags & MQTT_DATA_FLAG_LAST)) {
        return;
    }
    inBuf[inLen] = 0;
    if (inTooLong) {
        showLog("MQTT: ignored a message too long to read");
    } else if (inbox == Inbox::SET) {
        handleSet(inBuf);
    } else if (inbox == Inbox::HA_STATUS && strcmp(inBuf, "online") == 0) {
        //
        // Home Assistant has (re)started and forgotten us: announce again.
        sendConfig = true;
        sendState = true;
        sendOnline = true;
    }
    inbox = Inbox::NONE;
    inLen = 0;
}

static void retryLater() {
    uint32_t i = failures < count_of(kRetryS) ? failures : count_of(kRetryS) - 1;
    failures++;
    nextTryUs = time_us_64() + kRetryS[i] * 1000000ull;
}

static void connectionChanged(mqtt_client_t*, void*,
                              mqtt_connection_status_t status) {
    if (status == MQTT_CONNECT_ACCEPTED) {
        conn = Conn::CONNECTED;
        connectedNow = true;
        connects = connects + 1;
        failures = 0;
        sendOnline = sendConfig = sendState = true;
        subscribeSet = subscribeHa = true;
        lastProblem[0] = 0;
        showLog("MQTT: connected to %s as %s", SHOW_MQTT_HOST, node);
        return;
    }
    bool was = conn == Conn::CONNECTED;
    conn = Conn::IDLE;
    connectedNow = false;
    switch (status) {
        case MQTT_CONNECT_REFUSED_USERNAME_PASS:
        case MQTT_CONNECT_REFUSED_NOT_AUTHORIZED_:
            problem("broker refused the user name or password");
            break;
        case MQTT_CONNECT_TIMEOUT:
            problem("%s timed out", was ? "connection" : "connect");
            break;
        case MQTT_CONNECT_DISCONNECTED:
            problem("%s", was ? "disconnected" : "couldn't connect");
            break;
        default:
            problem("broker refused (%d)", (int)status);
            break;
    }
    retryLater();
}

static void dnsDone(const char*, const ip_addr_t* ip, void*) {
    if (ip != nullptr) {
        brokerIp = *ip;
        resolved = true;
    } else {
        resolveFailed = true;
    }
}

static void startConnect() {
    if (client == nullptr) {
        client = mqtt_client_new();
        if (client == nullptr) {
            problem("no memory for the client");
            retryLater();
            return;
        }
        mqtt_set_inpub_callback(client, incomingPublish, incomingData, nullptr);
    }
    static mqtt_connect_client_info_t info;
    info = {};
    info.client_id = node;
    info.client_user = SHOW_MQTT_USER[0] ? SHOW_MQTT_USER : nullptr;
    info.client_pass = SHOW_MQTT_PASSWORD[0] ? SHOW_MQTT_PASSWORD : nullptr;
    info.keep_alive = kKeepAliveS;
    info.will_topic = topicStatus;
    info.will_msg = "offline";
    info.will_qos = 1;
    info.will_retain = 1;
    triedAtUs = time_us_64();
    err_t err = mqtt_client_connect(client, &brokerIp, SHOW_MQTT_PORT,
                                    connectionChanged, nullptr, &info);
    if (err != ERR_OK) {
        problem("connect failed at once (%d)", (int)err);
        retryLater();
        return;
    }
    conn = Conn::CONNECTING;
}

static void subscribed(void*, err_t err) {
    if (err != ERR_OK) {
        showLog("MQTT: a subscribe failed (%d)", (int)err);
    }
}

/// @brief Sends what's due, in order, as far as the client's buffers allow.
static void sendDue() {
    if (subscribeSet) {
        if (mqtt_subscribe(client, topicSet, 1, subscribed, nullptr) != ERR_OK) {
            return;
        }
        subscribeSet = false;
    }
    if (sendOnline) {
        if (mqtt_publish(client, topicStatus, "online", 6, 1, 1, nullptr,
                         nullptr) != ERR_OK) {
            return;
        }
        sendOnline = false;
    }
    uint32_t version = lightVersion;
    if (version != announcedVersion) {
        sendConfig = true;
    }
    if (sendConfig) {
        if (lightName == nullptr) {
            sendConfig = false;  // Not a light (yet): nothing to announce.
        } else {
            int n = buildConfig(version);
            if (n < 0) {
                sendConfig = false;
            } else if (mqtt_publish(client, topicConfig, configBuf, (u16_t)n, 1,
                                    1, nullptr, nullptr) != ERR_OK) {
                return;
            } else {
                sendConfig = false;
                announcedVersion = version;
                sendState = true;  // Effects may have moved: say it again.
                showLog("MQTT: announced %s to Home Assistant (%d bytes)",
                        uniqueId, n);
            }
        }
    }
    if (haveState) {
        critical_section_enter_blocking(&lock);
        LightState s = current;
        critical_section_exit(&lock);
        if (sendState || !havePublished || s != published) {
            int n = buildState(s);
            if (n > 0) {
                if (mqtt_publish(client, topicState, stateBuf, (u16_t)n, 0, 1,
                                 nullptr, nullptr) != ERR_OK) {
                    return;
                }
                published = s;
                havePublished = true;
            }
            sendState = false;
        }
    }
    if (subscribeHa) {
        if (mqtt_subscribe(client, kHaStatus, 1, subscribed, nullptr) != ERR_OK) {
            return;
        }
        subscribeHa = false;
    }
}

void HomeAssistant::poll(bool wifiUp) {
    uint64_t now = time_us_64();
    if (!wifiUp) {
        if (conn == Conn::CONNECTED || conn == Conn::CONNECTING) {
            mqtt_disconnect(client);  // (says nothing to connectionChanged)
            problem("WiFi went down");
            failures = 0;
        }
        conn = Conn::IDLE;
        connectedNow = false;
        nextTryUs = 0;
        return;
    }
    switch (conn) {
        case Conn::IDLE:
            if (now < nextTryUs) {
                return;
            }
            makeNames();
            resolved = resolveFailed = false;
            if (ipaddr_aton(SHOW_MQTT_HOST, &brokerIp)) {
                startConnect();
                return;
            }
            {
                err_t err = dns_gethostbyname(SHOW_MQTT_HOST, &brokerIp, dnsDone,
                                              nullptr);
                if (err == ERR_OK) {
                    startConnect();
                } else if (err == ERR_INPROGRESS) {
                    triedAtUs = now;
                    conn = Conn::RESOLVING;
                } else {
                    problem("can't look up %s (%d)", SHOW_MQTT_HOST, (int)err);
                    retryLater();
                }
            }
            return;
        case Conn::RESOLVING:
            if (resolved) {
                startConnect();
            } else if (resolveFailed || now - triedAtUs > kConnectTimeoutUs) {
                problem("can't find %s (use its IP address: .local names "
                        "don't resolve here)", SHOW_MQTT_HOST);
                conn = Conn::IDLE;
                retryLater();
            }
            return;
        case Conn::CONNECTING:
            if (now - triedAtUs > kConnectTimeoutUs) {
                mqtt_disconnect(client);
                problem("no answer from %s:%u", SHOW_MQTT_HOST,
                        (unsigned)SHOW_MQTT_PORT);
                conn = Conn::IDLE;
                retryLater();
            }
            return;
        case Conn::CONNECTED:
            if (!mqtt_client_is_connected(client)) {
                return;  // connectionChanged will say why.
            }
            sendDue();
            return;
    }
}

#else  // No WiFi or no broker: nothing to do.

void HomeAssistant::init() {}
bool HomeAssistant::enabled() { return false; }
void HomeAssistant::setLight(const char*, const char* const*, int) {}
bool HomeAssistant::take(LightAsk&) { return false; }
void HomeAssistant::state(const LightState&) {}
void HomeAssistant::poll(bool) {}
void HomeAssistant::printStatus() {}

#endif

}  // namespace show
