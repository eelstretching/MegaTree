#include "ShowRemote.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ShowLog.h"
#include "ShowTime.h"
#include "pico/stdlib.h"

#if SHOW_WIFI
#include "lwip/igmp.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "pico/critical_section.h"
#include "pico/cyw43_arch.h"
#include "pico/stdio/driver.h"
#endif

namespace show {

#if SHOW_WIFI

//
// A command goes round between the cores like this, under the lock:
//   IDLE     core 1 has a line from the network     -> WAITING
//   WAITING  core 0 takes it (take())               -> RUNNING
//   RUNNING  core 0 runs it, printing into reply    -> DONE (done())
//   DONE     core 1 adds the prompt                 -> SENDING
//   SENDING  core 1 has sent it all                 -> IDLE
// Core 0 only touches reply in RUNNING, core 1 only in DONE and SENDING.
enum class Step : uint8_t { IDLE, WAITING, RUNNING, DONE, SENDING };

static critical_section_t lock;
static volatile Step step = Step::IDLE;
//
// Who the command going round belongs to: the socket, or the web page.
enum class Owner : uint8_t { SOCKET, WEB };
static volatile Owner owner = Owner::SOCKET;
static char cmdText[32];

//
// What the command printed. L (the whole log) is the longest, ~25 KB at
// most; room after kReplyMax for core 1's note and prompt.
static constexpr int kReplyMax = 28 * 1024;
static constexpr int kReplyExtra = 160;
static char reply[kReplyMax + kReplyExtra];
static int replyLen = 0;
static bool replyCut = false;
static volatile bool capturing = false;

static void captureChars(const char* buf, int len) {
    if (!capturing || get_core_num() != 0) {
        return;
    }
    int room = kReplyMax - replyLen;
    if (len > room) {
        len = room;
        replyCut = true;
    }
    memcpy(reply + replyLen, buf, len);
    replyLen += len;
}

static stdio_driver_t captureDriver;

void RemoteCommands::init() {
    critical_section_init(&lock);
    captureDriver.out_chars = captureChars;
    stdio_set_driver_enabled(&captureDriver, true);
#if PICO_STDIO_ENABLE_CRLF_SUPPORT
    //
    // The network gets plain \n, whatever the serial port does.
    stdio_set_translate_crlf(&captureDriver, false);
#endif
}

bool RemoteCommands::take(char* cmd, int size) {
    if (step != Step::WAITING) {
        return false;
    }
    critical_section_enter_blocking(&lock);
    bool got = step == Step::WAITING;
    if (got) {
        snprintf(cmd, size, "%s", cmdText);
        replyLen = 0;
        replyCut = false;
        step = Step::RUNNING;
    }
    critical_section_exit(&lock);
    capturing = got;
    return got;
}

void RemoteCommands::done() {
    capturing = false;
    critical_section_enter_blocking(&lock);
    step = Step::DONE;
    critical_section_exit(&lock);
}

//
// Core 1: the socket. Everything below runs on core 1 only (lwIP calls
// these from cyw43_arch_poll), so it needs no lock except to move step.

static constexpr uint64_t kIdleUs = 10ull * 60 * 1000000;
// Core 0 takes a command within a frame; this long means it's stuck.
static constexpr uint64_t kCore0WaitUs = 5ull * 1000000;
// The most handed to lwIP at once (it copies it).
static constexpr int kChunk = 1024;

static tcp_pcb* listener = nullptr;
static tcp_pcb* client = nullptr;
static char clientIp[IPADDR_STRLEN_MAX];
static char inBuf[256];
static int inLen = 0;
// The other end has finished sending (nc at the end of its input).
static bool clientDone = false;
static uint64_t lastHeardUs = 0;
static uint64_t waitingSinceUs = 0;
static int sentLen = 0;
// dropClient() had to abort the pcb, so an lwIP callback must say ERR_ABRT.
static bool aborted = false;

static void setStep(Step s) {
    critical_section_enter_blocking(&lock);
    step = s;
    critical_section_exit(&lock);
}

static const char* name() {
    const char* n = TimeService::hostName();
    return n[0] ? n : "prop";
}

/// @brief Sends a short message (a greeting, a prompt) straight away. These
/// come when nothing else is waiting to go, so they fit.
static void say(tcp_pcb* pcb, const char* fmt, ...)
    __attribute__((format(printf, 2, 3)));
static void say(tcp_pcb* pcb, const char* fmt, ...) {
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n <= 0) {
        return;
    }
    if (n >= (int)sizeof buf) {
        n = sizeof buf - 1;
    }
    if (tcp_write(pcb, buf, (u16_t)n, TCP_WRITE_FLAG_COPY) == ERR_OK) {
        tcp_output(pcb);
    }
}

static void dropClient(bool abort) {
    if (client == nullptr) {
        return;
    }
    tcp_pcb* pcb = client;
    client = nullptr;
    tcp_arg(pcb, nullptr);
    tcp_recv(pcb, nullptr);
    tcp_sent(pcb, nullptr);
    tcp_err(pcb, nullptr);
    tcp_poll(pcb, nullptr, 0);
    if (abort || tcp_close(pcb) != ERR_OK) {
        tcp_abort(pcb);
        aborted = true;
    }
    inLen = 0;
    clientDone = false;
    //
    // A command core 0 hasn't taken yet is called off; one it's running
    // finishes and its reply is thrown away (in poll()).
    critical_section_enter_blocking(&lock);
    if (owner == Owner::SOCKET &&
        (step == Step::WAITING || step == Step::SENDING)) {
        step = Step::IDLE;
    }
    critical_section_exit(&lock);
}

/// @brief Sends as much more of the reply as lwIP will take.
static void pump() {
    if (client == nullptr || step != Step::SENDING || owner != Owner::SOCKET) {
        return;
    }
    while (sentLen < replyLen) {
        int n = replyLen - sentLen;
        int room = tcp_sndbuf(client);
        if (n > room) {
            n = room;
        }
        if (n > kChunk) {
            n = kChunk;
        }
        if (n <= 0 ||
            tcp_write(client, reply + sentLen, (u16_t)n, TCP_WRITE_FLAG_COPY) !=
                ERR_OK) {
            break;  // Full for now: more when some is acknowledged.
        }
        sentLen += n;
    }
    tcp_output(client);
    if (sentLen >= replyLen) {
        setStep(Step::IDLE);
    }
}

/// @brief Core 1 owns reply: adds a note and the prompt, and starts sending.
static void startSending(const char* note) {
    int extra = 0;
    if (note != nullptr) {
        extra += snprintf(reply + replyLen, kReplyExtra, "%s", note);
    }
    snprintf(reply + replyLen + extra, kReplyExtra - extra, "%s> ", name());
    replyLen += (int)strlen(reply + replyLen);
    sentLen = 0;
    setStep(Step::SENDING);
    pump();
}

/// @brief Hands the next whole line the client sent to core 0, if core 0
/// isn't busy with the last one.
static void nextLine() {
    while (client != nullptr && step == Step::IDLE) {
        char* nl = (char*)memchr(inBuf, '\n', inLen);
        if (nl == nullptr && !(clientDone && inLen > 0)) {
            if (clientDone) {
                dropClient(false);  // Said all it had to, and had its answers.
            }
            return;
        }
        int lineLen = nl != nullptr ? (int)(nl - inBuf) : inLen;
        char line[sizeof cmdText];
        int n = 0;
        for (int i = 0; i < lineLen; i++) {
            char c = inBuf[i];
            if (c >= ' ' && c < 127 && n < (int)sizeof line - 1) {
                line[n++] = c;
            }
        }
        line[n] = 0;
        int used = nl != nullptr ? lineLen + 1 : lineLen;
        memmove(inBuf, inBuf + used, inLen - used);
        inLen -= used;

        const char* cmd = line;
        while (*cmd == ' ') {
            cmd++;
        }
        if (*cmd == 0) {
            say(client, "%s> ", name());
            continue;
        }
        if (strcmp(cmd, "quit") == 0 || strcmp(cmd, "exit") == 0) {
            say(client, "bye\n");
            dropClient(false);
            return;
        }
        //
        // Things that change the show go in the log, so L says why a prop
        // went out of step; S, L and ? would only crowd it.
        char c = cmd[0];
        if (c != 'S' && c != 's' && c != 'L' && c != 'l' && c != '?') {
            showLog("WiFi: %s says %s", clientIp, cmd);
        }
        critical_section_enter_blocking(&lock);
        snprintf(cmdText, sizeof cmdText, "%s", cmd);
        owner = Owner::SOCKET;
        step = Step::WAITING;
        critical_section_exit(&lock);
        waitingSinceUs = time_us_64();
    }
}

/// @brief The end of a callback for the client's pcb: carries on with the
/// next line, and says whether the pcb was aborted on the way.
static err_t afterCallback() {
    aborted = false;
    nextLine();
    return aborted ? ERR_ABRT : ERR_OK;
}

static err_t received(void*, tcp_pcb* pcb, pbuf* p, err_t err) {
    if (pcb != client) {
        if (p != nullptr) {
            pbuf_free(p);
        }
        return ERR_OK;
    }
    if (p == nullptr) {
        clientDone = true;
    } else {
        if (err == ERR_OK) {
            int room = (int)sizeof inBuf - inLen;
            int n = p->tot_len < room ? p->tot_len : room;
            pbuf_copy_partial(p, inBuf + inLen, (u16_t)n, 0);
            inLen += n;
            if (inLen == (int)sizeof inBuf && memchr(inBuf, '\n', inLen) == nullptr) {
                inLen = 0;  // No line in 256 characters: not ours to read.
            }
        }
        tcp_recved(pcb, p->tot_len);
        pbuf_free(p);
    }
    lastHeardUs = time_us_64();
    return afterCallback();
}

static err_t sent(void*, tcp_pcb*, u16_t) {
    pump();
    return afterCallback();
}

static void failed(void*, err_t) {
    //
    // lwIP has already freed the pcb.
    client = nullptr;
    inLen = 0;
    clientDone = false;
    critical_section_enter_blocking(&lock);
    if (owner == Owner::SOCKET &&
        (step == Step::WAITING || step == Step::SENDING)) {
        step = Step::IDLE;
    }
    critical_section_exit(&lock);
}

static err_t accepted(void*, tcp_pcb* pcb, err_t err) {
    if (err != ERR_OK || pcb == nullptr) {
        return ERR_VAL;
    }
    if (client != nullptr) {
        say(pcb, "%s busy: another connection (%s) is using it\n", name(),
            clientIp);
        if (tcp_close(pcb) != ERR_OK) {
            tcp_abort(pcb);
            return ERR_ABRT;
        }
        return ERR_OK;
    }
    client = pcb;
    ipaddr_ntoa_r(&pcb->remote_ip, clientIp, sizeof clientIp);
    inLen = 0;
    clientDone = false;
    lastHeardUs = time_us_64();
    tcp_nagle_disable(pcb);
    tcp_recv(pcb, received);
    tcp_sent(pcb, sent);
    tcp_err(pcb, failed);
    say(pcb, "%s: show commands over WiFi; ? for help, quit to leave\n%s> ",
        name(), name());
    return ERR_OK;
}


//
// The web page (setWebPage) and the Alexa bridge (setAlexa), both on port
// 80: one request per connection, a few connections at once (an Echo opens
// more than one while it looks the bridge over). GET / is the page; GET
// /cmd?c=<command> runs a command through the same queue as the socket and
// answers with what it printed. /description.xml and /api/... are the bits
// of a Philips Hue bridge an Echo uses.

// Set by core 0, maybe after core 1 is already on the WiFi.
static const char* volatile webPage = nullptr;
static const char* volatile alexaName = nullptr;
static tcp_pcb* webListener = nullptr;

struct WebConn {
    tcp_pcb* pcb;
    char in[1024];
    int inLen;
    uint64_t sinceUs;
    // What's to go out: a header, then a body (the page, the reply, or out).
    char head[192];
    int headLen;
    int headSent;
    const char* body;
    int bodyLen;
    int bodySent;
    // The Alexa bridge's answers, made up for this request.
    char out[1024];
    bool sending;
    // The reply is ours until it's all handed to lwIP (copied).
    bool ownsReply;
    // body changes once we're done with it, so lwIP must copy it.
    bool copyBody;
    // A command of ours is going round.
    bool waiting;
    // The request's first line is in the log (Alexa's requests).
    bool noted;
    // We've said "100 Continue" to an Expect: 100-continue.
    bool continued;
};
static constexpr int kWebConns = 3;
static WebConn conns[kWebConns];
static bool webAborted = false;
static constexpr uint64_t kWebTimeoutUs = 15ull * 1000000;

void RemoteCommands::setWebPage(const char* html) { webPage = html; }

static void webDrop(WebConn& w, bool abort) {
    if (w.pcb == nullptr) {
        return;
    }
    tcp_pcb* pcb = w.pcb;
    w.pcb = nullptr;
    tcp_arg(pcb, nullptr);
    tcp_recv(pcb, nullptr);
    tcp_sent(pcb, nullptr);
    tcp_err(pcb, nullptr);
    if (abort || tcp_close(pcb) != ERR_OK) {
        tcp_abort(pcb);
        webAborted = true;
    }
    w.inLen = 0;
    w.sending = false;
    if (w.ownsReply) {
        w.ownsReply = false;
        setStep(Step::IDLE);
    }
}

/// @brief Hands lwIP as much more of the response as it'll take; closes
/// the connection once it's all gone.
static void webPump(WebConn& w) {
    if (w.pcb == nullptr || !w.sending) {
        return;
    }
    while (w.headSent < w.headLen) {
        int n = w.headLen - w.headSent;
        if (n > (int)tcp_sndbuf(w.pcb) ||
            tcp_write(w.pcb, w.head + w.headSent, (u16_t)n,
                      TCP_WRITE_FLAG_COPY) != ERR_OK) {
            tcp_output(w.pcb);
            return;
        }
        w.headSent += n;
    }
    while (w.bodySent < w.bodyLen) {
        int n = w.bodyLen - w.bodySent;
        int room = tcp_sndbuf(w.pcb);
        n = n > room ? room : n;
        n = n > kChunk ? kChunk : n;
        //
        // The page is a string literal (or built once and left alone), so
        // lwIP can send it from where it is; the reply and out get reused,
        // so they're copied.
        u8_t flags = w.copyBody ? TCP_WRITE_FLAG_COPY : 0;
        if (n <= 0 || tcp_write(w.pcb, w.body + w.bodySent, (u16_t)n, flags) !=
                          ERR_OK) {
            tcp_output(w.pcb);
            return;
        }
        w.bodySent += n;
    }
    tcp_output(w.pcb);
    if (w.ownsReply) {
        w.ownsReply = false;
        setStep(Step::IDLE);
    }
    w.sending = false;
    webDrop(w, false);
}

static void webRespond(WebConn& w, int code, const char* type,
                       const char* body, int len, bool ownsReply = false,
                       bool copy = false) {
    const char* status = code == 200   ? "OK"
                         : code == 404 ? "Not Found"
                         : code == 503 ? "Service Unavailable"
                                       : "Gateway Timeout";
    w.headLen = snprintf(w.head, sizeof w.head,
                         "HTTP/1.1 %d %s\r\nContent-Type: %s\r\n"
                         "Content-Length: %d\r\nCache-Control: no-store\r\n"
                         "Connection: close\r\n\r\n",
                         code, status, type, len);
    w.headSent = 0;
    w.body = body;
    w.bodyLen = len;
    w.bodySent = 0;
    w.ownsReply = ownsReply;
    w.copyBody = copy || ownsReply;
    w.sending = true;
    webPump(w);
}

static void webText(WebConn& w, int code, const char* text) {
    webRespond(w, code, "text/plain; charset=utf-8", text, (int)strlen(text));
}

/// @brief Sends w.out, which the caller has filled with n characters.
static void webOut(WebConn& w, const char* type, int n) {
    if (n < 0) {
        n = 0;
    } else if (n >= (int)sizeof w.out) {
        n = sizeof w.out - 1;
    }
    webRespond(w, 200, type, w.out, n, false, true);
}

static int hexValue(char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

//
// The Alexa bridge (setAlexa). An Echo finds Philips Hue bridges by SSDP: it
// multicasts an M-SEARCH to 239.255.255.250:1900, and a bridge answers with
// where its description.xml is. The Echo reads that, asks the bridge's API
// for a user name (any will do), lists its lights, and from then on turns
// ours on and off with PUT /api/<user>/lights/<id>/state {"on":false}. The
// HTTP answers below are the ones current WLED's Espalexa (MIT, 2.7.1)
// gives, so they're the ones Echos are known to take; the SSDP side is
// diyHue's (Apache 2.0, ideas only): three answers to any search, and an
// "I'm here" NOTIFY every minute. Every ask is logged (alexaNote),
// so L shows how far a discovery got.
//
// Core 1 keeps what it last told the Echo (on, brightness); core 0 says how
// things really are (alexaState) and takes what the Echo asked for
// (alexaTake). While an ask is waiting for core 0, core 1's own word stands,
// so an Echo reading the light straight after setting it sees what it set.

static constexpr uint16_t kSsdpPort = 1900;
static udp_pcb* ssdp = nullptr;
static bool alexaOn = true;
static uint8_t alexaBri = 128;  // Hue's 1-254
static volatile bool alexaPending = false;
static int8_t askOn = -1;
static int16_t askBrightness = -1;

/// @brief Logs who asked the bridge what (L shows it), so a discovery that
/// fails shows how far the Echo got. The same ask from the same address is
/// logged once in holdS seconds, so an Echo checking on the light every few
/// seconds, or a TV searching for its own things, doesn't fill the log.
static void alexaNote(const ip_addr_t* from, uint32_t holdS, const char* fmt,
                      ...) __attribute__((format(printf, 3, 4)));
static void alexaNote(const ip_addr_t* from, uint32_t holdS, const char* fmt,
                      ...) {
    char what[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(what, sizeof what, fmt, ap);
    va_end(ap);
    struct Seen {
        uint32_t ip;
        uint32_t hash;
        uint64_t atUs;
    };
    static Seen seen[12];
    static int nextSeen = 0;
    uint32_t ip = ip4_addr_get_u32(ip_2_ip4(from));
    uint32_t hash = 2166136261u;
    for (const char* c = what; *c; c++) {
        hash = (hash ^ (uint8_t)*c) * 16777619u;
    }
    uint64_t now = time_us_64();
    for (Seen& e : seen) {
        if (e.atUs != 0 && e.ip == ip && e.hash == hash &&
            now - e.atUs < (uint64_t)holdS * 1000000) {
            return;
        }
    }
    seen[nextSeen] = {ip, hash, now};
    nextSeen = (nextSeen + 1) % (int)(sizeof seen / sizeof seen[0]);
    char ipText[IPADDR_STRLEN_MAX];
    ipaddr_ntoa_r(from, ipText, sizeof ipText);
    showLog("Alexa: %s %s", ipText, what);
}

/// @brief The board's MAC, which Hue answers are built from.
static const uint8_t* mac() {
    return cyw43_state.netif[CYW43_ITF_STA].hwaddr;
}

static const char* myIp() {
    return ip4addr_ntoa(netif_ip4_addr(&cyw43_state.netif[CYW43_ITF_STA]));
}

/// @brief The MAC as 12 lowercase hex digits, for the bridge's ids.
static void macHex(char* buf, int size) {
    const uint8_t* m = mac();
    snprintf(buf, size, "%02x%02x%02x%02x%02x%02x", m[0], m[1], m[2], m[3],
             m[4], m[5]);
}

/// @brief The light's number in the API. Echos mix up lights with the same
/// number on different bridges, so it's made from the MAC (as Espalexa
/// does), and two props never share one.
static uint32_t lightKey() {
    const uint8_t* m = mac();
    return (((uint32_t)m[3] << 16 | (uint32_t)m[4] << 8 | m[5]) << 7) | 1;
}

/// @brief Brightness 1-255 as Hue's 1-254, and back.
static uint8_t toHue(int b) { return b < 1 ? 1 : (b > 254 ? 254 : b); }
static int fromHue(int bri) { return bri >= 254 ? 255 : (bri < 1 ? 1 : bri); }

/// @brief Our one light, as Hue JSON, at buf; returns its length.
static int lightJson(char* buf, int size) {
    const uint8_t* m = mac();
    critical_section_enter_blocking(&lock);
    bool on = alexaOn;
    uint8_t bri = alexaBri;
    critical_section_exit(&lock);
    return snprintf(
        buf, size,
        "{\"state\":{\"on\":%s,\"bri\":%u,\"alert\":\"none\","
        "\"mode\":\"homeautomation\",\"reachable\":true},"
        "\"type\":\"Dimmable light\",\"name\":\"%s\",\"modelid\":\"LWB010\","
        "\"manufacturername\":\"Philips\",\"productname\":\"E1\","
        "\"uniqueid\":\"01:%02X:%02X:%02X:%02X:%02X:%02X:AB-01\","
        "\"swversion\":\"show-1.0\"}",
        on ? "true" : "false", (unsigned)bri, alexaName, m[0], m[1], m[2],
        m[3], m[4], m[5]);
}

static void serveDescription(WebConn& w) {
    char id[13];
    macHex(id, sizeof id);
    const char* ip = myIp();
    int n = snprintf(
        w.out, sizeof w.out,
        "<?xml version=\"1.0\" ?>"
        "<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
        "<specVersion><major>1</major><minor>0</minor></specVersion>"
        "<URLBase>http://%s:80/</URLBase>"
        "<device>"
        "<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
        "<friendlyName>%s (%s:80)</friendlyName>"
        "<manufacturer>Royal Philips Electronics</manufacturer>"
        "<manufacturerURL>http://www.philips.com</manufacturerURL>"
        "<modelDescription>Philips hue Personal Wireless Lighting"
        "</modelDescription>"
        "<modelName>Philips hue bridge 2012</modelName>"
        "<modelNumber>929000226503</modelNumber>"
        "<modelURL>http://www.meethue.com</modelURL>"
        "<serialNumber>%s</serialNumber>"
        "<UDN>uuid:2f402f80-da50-11e1-9b23-%s</UDN>"
        "<presentationURL>index.html</presentationURL>"
        "</device></root>",
        ip, name(), ip, id, id);
    webOut(w, "text/xml", n);
}

/// @brief The value after "key": in a little JSON body, or null.
static const char* jsonValue(const char* body, const char* key) {
    const char* p = strstr(body, key);
    if (p == nullptr) {
        return nullptr;
    }
    p += strlen(key);
    while (*p == ' ' || *p == ':' || *p == '\t') {
        p++;
    }
    return p;
}

/// @brief PUT .../lights/<id>/state: what the Echo wants the light to be.
static void alexaSet(WebConn& w, const char* body, unsigned long id) {
    const char* on = jsonValue(body, "\"on\"");
    const char* bri = jsonValue(body, "\"bri\"");
    int8_t wantOn = on == nullptr ? -1 : (*on == 't' ? 1 : *on == 'f' ? 0 : -1);
    int wantBri = bri != nullptr && *bri >= '0' && *bri <= '9' ? atoi(bri) : -1;
    critical_section_enter_blocking(&lock);
    if (wantOn >= 0) {
        askOn = wantOn;
        alexaOn = wantOn == 1;
    }
    if (wantBri >= 0) {
        askBrightness = (int16_t)fromHue(wantBri);
        alexaBri = toHue(wantBri);
        if (wantOn < 0) {
            askOn = 1;  // Setting a brightness turns a Hue light on.
            alexaOn = true;
        }
    }
    if (wantOn >= 0 || wantBri >= 0) {
        alexaPending = true;
    }
    critical_section_exit(&lock);
    char ip[IPADDR_STRLEN_MAX];
    ipaddr_ntoa_r(&w.pcb->remote_ip, ip, sizeof ip);
    if (wantBri >= 0) {
        showLog("Alexa: %s says %s, brightness %d", ip,
                wantOn == 0 ? "off" : "on", fromHue(wantBri));
    } else if (wantOn >= 0) {
        showLog("Alexa: %s says %s", ip, wantOn ? "on" : "off");
    }
    int n = snprintf(w.out, sizeof w.out,
                     "[{\"success\":{\"/lights/%lu/state/\": true}}]", id);
    webOut(w, "application/json", n);
}

/// @brief The bridge's config, as a Hue bridge gives it to anyone who asks
/// (GET /api/config): what kind of bridge it is and which API it speaks.
static int configJson(char* buf, int size) {
    const uint8_t* m = mac();
    return snprintf(
        buf, size,
        "{\"name\":\"Philips hue\",\"datastoreversion\":\"126\","
        "\"swversion\":\"1958077010\",\"apiversion\":\"1.67.0\","
        "\"mac\":\"%02x:%02x:%02x:%02x:%02x:%02x\","
        "\"bridgeid\":\"%02X%02X%02XFFFE%02X%02X%02X\","
        "\"factorynew\":false,\"replacesbridgeid\":null,"
        "\"modelid\":\"BSB002\",\"starterkitid\":\"\"}",
        m[0], m[1], m[2], m[3], m[4], m[5], m[0], m[1], m[2], m[3], m[4],
        m[5]);
}

/// @brief Everything under /api.
static void alexaApi(WebConn& w, bool put, bool post, const char* path,
                     const char* body) {
    if (post && (strstr(body, "devicetype") != nullptr ||
                 strcmp(path, "/api") == 0 || strcmp(path, "/api/") == 0)) {
        //
        // The Echo wants a user name; there's no button to press, and any
        // name does.
        int n = snprintf(w.out, sizeof w.out, "%s",
                         "[{\"success\":{\"username\":"
                         "\"2BLEDHardQrI3WHYTHoMcXHgEspsM8ZZRpSKtBGr\"}}]");
        webOut(w, "application/json", n);
        return;
    }
    const char* lights = strstr(path, "/lights");
    if (lights == nullptr) {
        const char* user = path[4] == '/' ? path + 5 : path + 4;
        const char* slash = strchr(user, '/');
        int n;
        if (strstr(path, "/config") != nullptr) {
            n = configJson(w.out, sizeof w.out);
        } else if (*user != 0 && (slash == nullptr || slash[1] == 0)) {
            //
            // GET /api/<user>: everything, which for us is the light and the
            // config.
            n = snprintf(w.out, sizeof w.out, "{\"lights\":{\"%lu\":",
                         (unsigned long)lightKey());
            n += lightJson(w.out + n, sizeof w.out - n - 2);
            n += snprintf(w.out + n, sizeof w.out - n, "},\"config\":");
            n += configJson(w.out + n, sizeof w.out - n - 2);
            n += snprintf(w.out + n, sizeof w.out - n, "}");
        } else {
            n = snprintf(w.out, sizeof w.out, "{}");
        }
        webOut(w, "application/json", n);
        return;
    }
    const char* rest = lights + 7;
    if (*rest == '/') {
        rest++;
    }
    if (*rest == 0) {
        //
        // All our lights: just the one.
        int n = snprintf(w.out, sizeof w.out, "{\"%lu\":",
                         (unsigned long)lightKey());
        n += lightJson(w.out + n, sizeof w.out - n - 2);
        n += snprintf(w.out + n, sizeof w.out - n, "}");
        webOut(w, "application/json", n);
        return;
    }
    //
    // Whatever number it asks for, it gets our one light (as WLED does).
    char* end;
    unsigned long id = strtoul(rest, &end, 10);
    if (put && strncmp(end, "/state", 6) == 0) {
        alexaSet(w, body, id);
        return;
    }
    webOut(w, "application/json", lightJson(w.out, sizeof w.out));
}

/// @brief Finds a header (name lower case, with its colon) in [p, end).
static const char* findHeader(const char* p, const char* end,
                              const char* name) {
    int len = (int)strlen(name);
    for (; p + len <= end; p++) {
        int i = 0;
        while (i < len && (p[i] | 0x20) == name[i]) {
            i++;
        }
        if (i == len) {
            return p + len;
        }
    }
    return nullptr;
}

/// @brief Looks at the request once enough of it is in: its first line for
/// a GET, all of it (headers and body) for a PUT or POST.
static void webRequest(WebConn& w) {
    if (w.sending || w.waiting || w.pcb == nullptr) {
        return;
    }
    w.in[w.inLen] = 0;
    bool full = w.inLen >= (int)sizeof w.in - 1;
    char* eol = strchr(w.in, '\n');
    if (eol == nullptr) {
        if (full) {
            webText(w, 404, "Not here\n");
        }
        return;
    }
    bool get = strncmp(w.in, "GET ", 4) == 0;
    bool put = strncmp(w.in, "PUT ", 4) == 0;
    bool post = strncmp(w.in, "POST ", 5) == 0;
    if (alexaName != nullptr && !w.noted) {
        //
        // Log every request that isn't the phone page's, as soon as its first
        // line is in, so one that never finishes shows up too. The user name
        // in /api/<user>/... is long and always the same.
        w.noted = true;
        char first[64];
        int k = 0;
        for (const char* q = w.in; q < eol && *q != '\r' && k < (int)sizeof first - 1; q++) {
            first[k++] = *q;
        }
        first[k] = 0;
        char* sp = strchr(first, ' ');
        const char* p = sp != nullptr ? sp + 1 : first;
        if (strncmp(p, "/cmd?", 5) != 0 && strncmp(p, "/ ", 2) != 0) {
            char* http = strstr(first, " HTTP/");
            if (http != nullptr) {
                *http = 0;
            }
            char* user = strstr(first, "/api/");
            if (user != nullptr) {
                char* after = strchr(user + 5, '/');
                char tail[40];
                snprintf(tail, sizeof tail, "%s", after != nullptr ? after : "");
                snprintf(user, first + sizeof first - user, "/api/~%s", tail);
            }
            alexaNote(&w.pcb->remote_ip, 60, "%s", first);
        }
    }
    if (!get && !put && !post) {
        webText(w, 404, "GET only\n");
        return;
    }
    const char* body = "";
    if (!get) {
        //
        // Wait for the headers and Content-Length's worth of body.
        char* headEnd = strstr(w.in, "\r\n\r\n");
        int sep = 4;
        if (headEnd == nullptr) {
            headEnd = strstr(w.in, "\n\n");
            sep = 2;
        }
        if (headEnd == nullptr) {
            if (full) {
                webText(w, 404, "Too long\n");
            }
            return;
        }
        char* b = headEnd + sep;
        int have = (int)(w.in + w.inLen - b);
        const char* expect = findHeader(w.in, headEnd, "expect:");
        if (expect != nullptr && !w.continued && have == 0) {
            //
            // Expect: 100-continue: it waits to hear it may send the body.
            w.continued = true;
            static const char kContinue[] = "HTTP/1.1 100 Continue\r\n\r\n";
            if (tcp_write(w.pcb, kContinue, sizeof kContinue - 1, 0) == ERR_OK) {
                tcp_output(w.pcb);
            }
            return;
        }
        const char* cl = findHeader(w.in, headEnd, "content-length:");
        const char* te = findHeader(w.in, headEnd, "transfer-encoding:");
        if (cl != nullptr) {
            if (have < atoi(cl) && !full) {
                return;
            }
        } else if (te != nullptr && strstr(te, "chunked") != nullptr) {
            //
            // A chunked body ends with a zero-length chunk.
            if (strstr(b, "0\r\n\r\n") == nullptr && !full) {
                return;
            }
        }
        body = b;
    }
    *eol = 0;
    char* path = w.in + (post ? 5 : 4);
    char* end = strchr(path, ' ');
    if (end != nullptr) {
        *end = 0;
    }
    if (alexaName != nullptr) {
        if (get && strcmp(path, "/description.xml") == 0) {
            serveDescription(w);
            return;
        }
        if (strncmp(path, "/api", 4) == 0) {
            alexaApi(w, put, post, path, body);
            return;
        }
    }
    if (!get || webPage == nullptr) {
        webText(w, 404, "Not here\n");
        return;
    }
    if (strcmp(path, "/") == 0) {
        webRespond(w, 200, "text/html; charset=utf-8", webPage,
                   (int)strlen(webPage));
        return;
    }
    if (strncmp(path, "/cmd?c=", 7) != 0) {
        webText(w, 404, "Not here\n");
        return;
    }
    //
    // Decode the command: %xx and + for a space, printable ASCII only.
    char cmd[sizeof cmdText];
    int n = 0;
    for (const char* q = path + 7; *q && *q != '&' && n < (int)sizeof cmd - 1;
         q++) {
        char c = *q;
        if (c == '+') {
            c = ' ';
        } else if (c == '%' && hexValue(q[1]) >= 0 && hexValue(q[2]) >= 0) {
            c = (char)(hexValue(q[1]) * 16 + hexValue(q[2]));
            q += 2;
        }
        if (c >= ' ' && c < 127) {
            cmd[n++] = c;
        }
    }
    cmd[n] = 0;
    if (n == 0) {
        webText(w, 404, "No command\n");
        return;
    }
    //
    // One command round at a time, whoever sends it (the queue has room for
    // one); another web page waiting counts as busy too.
    bool mine = true;
    for (WebConn& o : conns) {
        if (o.waiting) {
            mine = false;
        }
    }
    critical_section_enter_blocking(&lock);
    bool idle = mine && step == Step::IDLE;
    if (idle) {
        snprintf(cmdText, sizeof cmdText, "%s", cmd);
        owner = Owner::WEB;
        step = Step::WAITING;
    }
    critical_section_exit(&lock);
    if (!idle) {
        webText(w, 503, "Busy: a command from the network is running\n");
        return;
    }
    char c = cmd[0];
    if (c != 'S' && c != 's' && c != 'L' && c != 'l' && c != '?') {
        char ip[IPADDR_STRLEN_MAX];
        ipaddr_ntoa_r(&w.pcb->remote_ip, ip, sizeof ip);
        showLog("Web: %s says %s", ip, cmd);
    }
    w.waiting = true;
    waitingSinceUs = time_us_64();
}

/// @brief The end of a callback for a connection's pcb: says whether the
/// pcb was aborted on the way.
static err_t webAfter(WebConn* w) {
    webAborted = false;
    webRequest(*w);
    return webAborted ? ERR_ABRT : ERR_OK;
}

static err_t webReceived(void* arg, tcp_pcb* pcb, pbuf* p, err_t err) {
    WebConn* w = (WebConn*)arg;
    if (w == nullptr || pcb != w->pcb) {
        if (p != nullptr) {
            tcp_recved(pcb, p->tot_len);
            pbuf_free(p);
        }
        return ERR_OK;
    }
    if (p == nullptr) {
        //
        // The other end has said all it will. If nothing's going on, done.
        if (!w->sending && !w->waiting) {
            webAborted = false;
            webRequest(*w);  // A body without a Content-Length, say.
            if (w->pcb != nullptr && !w->sending && !w->waiting) {
                webDrop(*w, false);
            }
            return webAborted ? ERR_ABRT : ERR_OK;
        }
        return ERR_OK;
    }
    if (err == ERR_OK) {
        int room = (int)sizeof w->in - 1 - w->inLen;
        int n = p->tot_len < room ? p->tot_len : room;
        pbuf_copy_partial(p, w->in + w->inLen, (u16_t)n, 0);
        w->inLen += n;
    }
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return webAfter(w);
}

static err_t webSent(void* arg, tcp_pcb*, u16_t) {
    WebConn* w = (WebConn*)arg;
    if (w == nullptr) {
        return ERR_OK;
    }
    webAborted = false;
    webPump(*w);
    return webAborted ? ERR_ABRT : ERR_OK;
}

static void webFailed(void* arg, err_t) {
    WebConn* w = (WebConn*)arg;
    if (w == nullptr) {
        return;
    }
    w->pcb = nullptr;  // lwIP has freed it.
    w->inLen = 0;
    w->sending = false;
    if (w->ownsReply) {
        w->ownsReply = false;
        setStep(Step::IDLE);
    }
}

static err_t webAccepted(void*, tcp_pcb* pcb, err_t err) {
    if (err != ERR_OK || pcb == nullptr) {
        return ERR_VAL;
    }
    WebConn* w = nullptr;
    for (WebConn& c : conns) {
        if (c.pcb == nullptr && !c.waiting) {
            w = &c;
            break;
        }
    }
    if (w == nullptr) {
        //
        // All in use; whoever it is tries again.
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    w->pcb = pcb;
    w->inLen = 0;
    w->sending = false;
    w->ownsReply = false;
    w->noted = false;
    w->continued = false;
    w->sinceUs = time_us_64();
    tcp_arg(pcb, w);
    tcp_nagle_disable(pcb);
    tcp_recv(pcb, webReceived);
    tcp_sent(pcb, webSent);
    tcp_err(pcb, webFailed);
    return ERR_OK;
}

/// @brief One SSDP message about the bridge: an answer to a search (to
/// addr:port) or, with notify, an "I'm here" to the whole network. kind
/// picks which of the three things a Hue bridge says it is: 0 a basic
/// device (what WLED answers with), 1 a root device, 2 its uuid.
static void ssdpSend(const ip_addr_t* addr, u16_t port, bool notify, int kind) {
    char id[13];
    macHex(id, sizeof id);
    //
    // The bridge id is the MAC as an EUI-64 (FFFE in the middle), upper case.
    char bridge[17];
    const uint8_t* m = mac();
    snprintf(bridge, sizeof bridge, "%02X%02X%02XFFFE%02X%02X%02X", m[0], m[1],
             m[2], m[3], m[4], m[5]);
    char type[64];
    char usn[96];
    if (kind == 0) {
        snprintf(type, sizeof type, "urn:schemas-upnp-org:device:Basic:1");
        snprintf(usn, sizeof usn,
                 "uuid:2f402f80-da50-11e1-9b23-%s::"
                 "urn:schemas-upnp-org:device:Basic:1",
                 id);
    } else if (kind == 1) {
        snprintf(type, sizeof type, "upnp:rootdevice");
        snprintf(usn, sizeof usn,
                 "uuid:2f402f80-da50-11e1-9b23-%s::upnp:rootdevice", id);
    } else {
        snprintf(type, sizeof type, "uuid:2f402f80-da50-11e1-9b23-%s", id);
        snprintf(usn, sizeof usn, "uuid:2f402f80-da50-11e1-9b23-%s", id);
    }
    char out[480];
    int len = snprintf(out, sizeof out,
                       "%s\r\n"
                       "HOST: 239.255.255.250:1900\r\n"
                       "EXT:\r\n"
                       "CACHE-CONTROL: max-age=86400\r\n"
                       "LOCATION: http://%s:80/description.xml\r\n"
                       "SERVER: FreeRTOS/6.0.5, UPnP/1.0, IpBridge/1.17.0\r\n"
                       "%s"
                       "hue-bridgeid: %s\r\n"
                       "%s: %s\r\n"
                       "USN: %s\r\n\r\n",
                       notify ? "NOTIFY * HTTP/1.1" : "HTTP/1.1 200 OK", myIp(),
                       notify ? "NTS: ssdp:alive\r\n" : "", bridge,
                       notify ? "NT" : "ST", type, usn);
    if (len <= 0 || len >= (int)sizeof out) {
        return;
    }
    pbuf* q = pbuf_alloc(PBUF_TRANSPORT, (u16_t)len, PBUF_RAM);
    if (q == nullptr) {
        return;
    }
    memcpy(q->payload, out, len);
    udp_sendto(ssdp, q, addr, port);
    pbuf_free(q);
}

static void ssdpReceived(void*, udp_pcb*, pbuf* p, const ip_addr_t* addr,
                         u16_t port) {
    char buf[512];
    int n = p->tot_len < (int)sizeof buf - 1 ? p->tot_len : sizeof buf - 1;
    pbuf_copy_partial(p, buf, (u16_t)n, 0);
    buf[n] = 0;
    pbuf_free(p);
    if (alexaName == nullptr || strstr(buf, "M-SEARCH") == nullptr) {
        return;
    }
    //
    // What it's searching for (the ST line), for the log.
    char st[40] = "?";
    const char* stLine = strstr(buf, "\nST:");
    if (stLine == nullptr) {
        stLine = strstr(buf, "\nst:");
    }
    if (stLine != nullptr) {
        stLine += 4;
        while (*stLine == ' ') {
            stLine++;
        }
        int k = 0;
        while (stLine[k] && stLine[k] != '\r' && stLine[k] != '\n' &&
               k < (int)sizeof st - 1) {
            st[k] = stLine[k];
            k++;
        }
        st[k] = 0;
    }
    //
    // Only searches a bridge belongs in: everything, root devices, basic
    // devices (what WLED answers), or this bridge's uuid. Answering a TV's
    // DIAL search or a Wemo search only has those come and read us.
    if (strstr(buf, "ssdp:disc") == nullptr ||
        (strstr(buf, "upnp:rootd") == nullptr &&
         strstr(buf, "ssdp:all") == nullptr &&
         strstr(buf, "asic:1") == nullptr &&
         strstr(buf, "2f402f80-da50-11e1-9b23") == nullptr)) {
        alexaNote(addr, 600, "searched for %s (not a bridge; no answer)", st);
        return;
    }
    //
    // Like diyHue (a Hue bridge emulator Echos are happy with): say all
    // three things a Hue bridge is.
    alexaNote(addr, 60, "searched for %s: answered", st);
    for (int kind = 0; kind < 3; kind++) {
        ssdpSend(addr, port, false, kind);
    }
}

//
// Every so often, and when the WiFi comes up, the bridge says it's here
// (SSDP NOTIFY to 239.255.255.250), as diyHue and real Hue bridges do, for
// Echos that listen rather than search.
static constexpr uint64_t kNotifyEveryUs = 60ull * 1000000;
static uint64_t lastNotifyUs = 0;
static bool notifyNow = false;

static void ssdpNotify(uint64_t now) {
    if (ssdp == nullptr || alexaName == nullptr ||
        (!notifyNow && lastNotifyUs != 0 && now - lastNotifyUs < kNotifyEveryUs)) {
        return;
    }
    if (ip4_addr_isany_val(*netif_ip4_addr(&cyw43_state.netif[CYW43_ITF_STA]))) {
        return;  // No address yet.
    }
    notifyNow = false;
    lastNotifyUs = now;
    ip_addr_t group;
    IP_ADDR4(&group, 239, 255, 255, 250);
    for (int kind = 0; kind < 3; kind++) {
        ssdpSend(&group, kSsdpPort, true, kind);
    }
}

/// @brief Listens for Echos looking for bridges. The group is joined again
/// each time the WiFi comes up, since a re-join can lose the radio's
/// multicast filter.
static void ssdpStart() {
    if (alexaName == nullptr) {
        return;
    }
    netif* nif = &cyw43_state.netif[CYW43_ITF_STA];
    ip4_addr_t group;
    IP4_ADDR(&group, 239, 255, 255, 250);
    if (ssdp != nullptr) {
        igmp_leavegroup_netif(nif, &group);
    }
    if (igmp_joingroup_netif(nif, &group) != ERR_OK) {
        showLog("Alexa: can't join the SSDP group");
    }
    notifyNow = true;
    if (ssdp != nullptr) {
        return;
    }
    ssdp = udp_new_ip_type(IPADDR_TYPE_V4);
    if (ssdp == nullptr) {
        showLog("Alexa: no UDP pcb for SSDP");
        return;
    }
    if (udp_bind(ssdp, IP_ANY_TYPE, kSsdpPort) != ERR_OK) {
        showLog("Alexa: can't listen on UDP %u", (unsigned)kSsdpPort);
        udp_remove(ssdp);
        ssdp = nullptr;
        return;
    }
    udp_recv(ssdp, ssdpReceived, nullptr);
    showLog("Alexa: answering as \"%s\" (a Hue bridge)", alexaName);
}

void RemoteCommands::setAlexa(const char* deviceName) {
    alexaName = deviceName;
}

bool RemoteCommands::alexaTake(AlexaAsk& ask) {
    if (!alexaPending) {
        return false;
    }
    critical_section_enter_blocking(&lock);
    ask.on = askOn;
    ask.brightness = askBrightness;
    askOn = -1;
    askBrightness = -1;
    alexaPending = false;
    critical_section_exit(&lock);
    return ask.on >= 0 || ask.brightness >= 0;
}

void RemoteCommands::alexaState(bool on, uint8_t brightness) {
    critical_section_enter_blocking(&lock);
    if (!alexaPending) {
        alexaOn = on;
        alexaBri = toHue(brightness);
    }
    critical_section_exit(&lock);
}

static void webStart() {
    static bool tried = false;
    if ((webPage == nullptr && alexaName == nullptr) ||
        webListener != nullptr || tried) {
        return;
    }
    tried = true;
    tcp_pcb* pcb = tcp_new_ip_type(IPADDR_TYPE_ANY);
    if (pcb == nullptr) {
        showLog("Web: no TCP pcb for the page");
        return;
    }
    if (tcp_bind(pcb, IP_ANY_TYPE, 80) != ERR_OK) {
        showLog("Web: can't listen on TCP 80");
        tcp_close(pcb);
        return;
    }
    webListener = tcp_listen_with_backlog(pcb, kWebConns);
    if (webListener == nullptr) {
        showLog("Web: can't listen on TCP 80");
        tcp_close(pcb);
        return;
    }
    tcp_accept(webListener, webAccepted);
    if (webPage != nullptr) {
        showLog("Web: page on http://%s.local/", name());
    }
}

/// @brief Core 1, once a loop: a waiting command's reply, and timeouts.
static void webPoll(uint64_t now) {
    if (webListener == nullptr && (webPage != nullptr || alexaName != nullptr) &&
        listener != nullptr) {
        webStart();  // The page came after the WiFi did.
    }
    if (ssdp == nullptr && alexaName != nullptr && listener != nullptr) {
        ssdpStart();
    }
    ssdpNotify(now);
    for (WebConn& w : conns) {
        if (w.waiting && owner == Owner::WEB) {
            Step s = step;
            if (s == Step::DONE) {
                w.waiting = false;
                setStep(Step::SENDING);
                if (w.pcb == nullptr) {
                    setStep(Step::IDLE);  // The browser gave up.
                } else {
                    webRespond(w, 200, "text/plain; charset=utf-8", reply,
                               replyLen, true);
                }
            } else if (s == Step::WAITING &&
                       now - waitingSinceUs > kCore0WaitUs) {
                critical_section_enter_blocking(&lock);
                bool calledOff = step == Step::WAITING;
                if (calledOff) {
                    step = Step::IDLE;
                }
                critical_section_exit(&lock);
                if (calledOff) {
                    w.waiting = false;
                    if (w.pcb != nullptr) {
                        webText(w, 504,
                                "The lights' core didn't take that in 5 s; is "
                                "it stuck?\n");
                    }
                }
            }
        }
        webPump(w);
        if (w.pcb != nullptr && !w.waiting && now - w.sinceUs > kWebTimeoutUs) {
            webDrop(w, true);  // Said nothing useful, or never read its answer.
        }
    }
}

void RemoteCommands::start() {
    webStart();
    ssdpStart();
    if (listener != nullptr) {
        return;
    }
    tcp_pcb* pcb = tcp_new_ip_type(IPADDR_TYPE_ANY);
    if (pcb == nullptr) {
        showLog("WiFi: no TCP pcb for commands");
        return;
    }
    if (tcp_bind(pcb, IP_ANY_TYPE, kPort) != ERR_OK) {
        showLog("WiFi: can't listen for commands on TCP %u", (unsigned)kPort);
        tcp_close(pcb);
        return;
    }
    listener = tcp_listen_with_backlog(pcb, 1);
    if (listener == nullptr) {
        showLog("WiFi: can't listen for commands on TCP %u", (unsigned)kPort);
        tcp_close(pcb);
        return;
    }
    tcp_accept(listener, accepted);
    showLog("WiFi: commands on TCP %u (show/cmd.py, or nc %s.local %u)",
            (unsigned)kPort, name(), (unsigned)kPort);
}

void RemoteCommands::poll() {
    uint64_t now = time_us_64();
    webPoll(now);
    Step s = step;
    if (owner != Owner::SOCKET) {
        s = Step::IDLE;  // The web page's command; webPoll looks after it.
    }
    if (s == Step::DONE) {
        if (client == nullptr) {
            setStep(Step::IDLE);  // Whoever asked has gone.
        } else {
            startSending(replyCut ? "\n(cut short: that was too long to send)\n"
                                  : nullptr);
        }
    } else if (s == Step::WAITING && now - waitingSinceUs > kCore0WaitUs) {
        //
        // Call it off, unless core 0 took it just now.
        critical_section_enter_blocking(&lock);
        bool calledOff = step == Step::WAITING;
        if (calledOff) {
            step = Step::DONE;
        }
        critical_section_exit(&lock);
        if (calledOff) {
            replyLen = 0;
            startSending("The lights' core didn't take that command in 5 s; "
                         "is it stuck?\n");
        }
    }
    pump();
    nextLine();
    if (client != nullptr && step == Step::IDLE && now - lastHeardUs > kIdleUs) {
        say(client, "\nbye (nothing for 10 minutes)\n");
        dropClient(false);
    }
}

#else  // SHOW_WIFI

void RemoteCommands::init() {}
void RemoteCommands::start() {}
void RemoteCommands::poll() {}
bool RemoteCommands::take(char*, int) { return false; }
void RemoteCommands::done() {}
void RemoteCommands::setWebPage(const char*) {}
void RemoteCommands::setAlexa(const char*) {}
bool RemoteCommands::alexaTake(AlexaAsk&) { return false; }
void RemoteCommands::alexaState(bool, uint8_t) {}

#endif  // SHOW_WIFI

}  // namespace show
