#include "ShowRemote.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ShowLog.h"
#include "ShowTime.h"
#include "pico/stdlib.h"

#if SHOW_WIFI
#include "lwip/tcp.h"
#include "pico/critical_section.h"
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
// The web page (setWebPage): one request per connection, one connection at
// a time. GET / is the page; GET /cmd?c=<command> runs a command through the
// same queue as the socket and answers with what it printed.

// Set by core 0, maybe after core 1 is already on the WiFi.
static const char* volatile webPage = nullptr;
static tcp_pcb* webListener = nullptr;
static tcp_pcb* web = nullptr;
static char webIn[512];
static int webInLen = 0;
static uint64_t webSinceUs = 0;
// What's to go out: a header, then a body (the page, or the reply).
static char webHead[160];
static int webHeadLen = 0;
static int webHeadSent = 0;
static const char* webBody = nullptr;
static int webBodyLen = 0;
static int webBodySent = 0;
static bool webSending = false;
// The reply is ours until it's all handed to lwIP (copied).
static bool webOwnsReply = false;
// A command of ours is going round.
static bool webWaiting = false;
static bool webAborted = false;
static constexpr uint64_t kWebTimeoutUs = 15ull * 1000000;

void RemoteCommands::setWebPage(const char* html) { webPage = html; }

static void webDrop(bool abort) {
    if (web == nullptr) {
        return;
    }
    tcp_pcb* pcb = web;
    web = nullptr;
    tcp_arg(pcb, nullptr);
    tcp_recv(pcb, nullptr);
    tcp_sent(pcb, nullptr);
    tcp_err(pcb, nullptr);
    if (abort || tcp_close(pcb) != ERR_OK) {
        tcp_abort(pcb);
        webAborted = true;
    }
    webInLen = 0;
    webSending = false;
    if (webOwnsReply) {
        webOwnsReply = false;
        setStep(Step::IDLE);
    }
}

/// @brief Hands lwIP as much more of the response as it'll take; closes
/// the connection once it's all gone.
static void webPump() {
    if (web == nullptr || !webSending) {
        return;
    }
    while (webHeadSent < webHeadLen) {
        int n = webHeadLen - webHeadSent;
        if (n > (int)tcp_sndbuf(web) ||
            tcp_write(web, webHead + webHeadSent, (u16_t)n,
                      TCP_WRITE_FLAG_COPY) != ERR_OK) {
            tcp_output(web);
            return;
        }
        webHeadSent += n;
    }
    while (webBodySent < webBodyLen) {
        int n = webBodyLen - webBodySent;
        int room = tcp_sndbuf(web);
        n = n > room ? room : n;
        n = n > kChunk ? kChunk : n;
        //
        // The page is a string literal, so lwIP can send it from where it
        // is; the reply gets reused, so it's copied.
        u8_t flags = webOwnsReply ? TCP_WRITE_FLAG_COPY : 0;
        if (n <= 0 || tcp_write(web, webBody + webBodySent, (u16_t)n, flags) !=
                          ERR_OK) {
            tcp_output(web);
            return;
        }
        webBodySent += n;
    }
    tcp_output(web);
    if (webOwnsReply) {
        webOwnsReply = false;
        setStep(Step::IDLE);
    }
    webSending = false;
    webDrop(false);
}

static void webRespond(int code, const char* type, const char* body, int len,
                       bool ownsReply) {
    const char* status = code == 200   ? "OK"
                         : code == 404 ? "Not Found"
                         : code == 503 ? "Service Unavailable"
                                       : "Gateway Timeout";
    webHeadLen = snprintf(webHead, sizeof webHead,
                          "HTTP/1.0 %d %s\r\nContent-Type: %s\r\n"
                          "Content-Length: %d\r\nCache-Control: no-store\r\n"
                          "Connection: close\r\n\r\n",
                          code, status, type, len);
    webHeadSent = 0;
    webBody = body;
    webBodyLen = len;
    webBodySent = 0;
    webOwnsReply = ownsReply;
    webSending = true;
    webPump();
}

static void webText(int code, const char* text) {
    webRespond(code, "text/plain; charset=utf-8", text, (int)strlen(text),
               false);
}

static int hexValue(char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

/// @brief Looks at the request once its first line is in.
static void webRequest() {
    char* eol = (char*)memchr(webIn, '\n', webInLen);
    if (eol == nullptr || webSending || webWaiting) {
        return;
    }
    *eol = 0;
    if (strncmp(webIn, "GET ", 4) != 0) {
        webText(404, "GET only\n");
        return;
    }
    char* path = webIn + 4;
    char* end = strchr(path, ' ');
    if (end != nullptr) {
        *end = 0;
    }
    if (strcmp(path, "/") == 0) {
        webRespond(200, "text/html; charset=utf-8", webPage,
                   (int)strlen(webPage), false);
        return;
    }
    if (strncmp(path, "/cmd?c=", 7) != 0) {
        webText(404, "Not here\n");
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
        webText(404, "No command\n");
        return;
    }
    critical_section_enter_blocking(&lock);
    bool idle = step == Step::IDLE;
    if (idle) {
        snprintf(cmdText, sizeof cmdText, "%s", cmd);
        owner = Owner::WEB;
        step = Step::WAITING;
    }
    critical_section_exit(&lock);
    if (!idle) {
        webText(503, "Busy: a command from the network is running\n");
        return;
    }
    char c = cmd[0];
    if (c != 'S' && c != 's' && c != 'L' && c != 'l' && c != '?') {
        char ip[IPADDR_STRLEN_MAX];
        ipaddr_ntoa_r(&web->remote_ip, ip, sizeof ip);
        showLog("Web: %s says %s", ip, cmd);
    }
    webWaiting = true;
    waitingSinceUs = time_us_64();
}

static err_t webAfter() {
    webAborted = false;
    webRequest();
    return webAborted ? ERR_ABRT : ERR_OK;
}

static err_t webReceived(void*, tcp_pcb* pcb, pbuf* p, err_t err) {
    if (pcb != web) {
        if (p != nullptr) {
            pbuf_free(p);
        }
        return ERR_OK;
    }
    if (p == nullptr) {
        //
        // The browser has said all it will. If nothing's going on, done.
        if (!webSending && !webWaiting) {
            webAborted = false;
            webDrop(false);
            return webAborted ? ERR_ABRT : ERR_OK;
        }
        return ERR_OK;
    }
    if (err == ERR_OK) {
        int room = (int)sizeof webIn - 1 - webInLen;
        int n = p->tot_len < room ? p->tot_len : room;
        pbuf_copy_partial(p, webIn + webInLen, (u16_t)n, 0);
        webInLen += n;
    }
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return webAfter();
}

static err_t webSent(void*, tcp_pcb*, u16_t) {
    webAborted = false;
    webPump();
    return webAborted ? ERR_ABRT : ERR_OK;
}

static void webFailed(void*, err_t) {
    web = nullptr;  // lwIP has freed it.
    webInLen = 0;
    webSending = false;
    if (webOwnsReply) {
        webOwnsReply = false;
        setStep(Step::IDLE);
    }
}

static err_t webAccepted(void*, tcp_pcb* pcb, err_t err) {
    if (err != ERR_OK || pcb == nullptr) {
        return ERR_VAL;
    }
    if (web != nullptr) {
        //
        // One at a time; a browser opening a second tries again.
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    web = pcb;
    webInLen = 0;
    webSending = false;
    webSinceUs = time_us_64();
    tcp_nagle_disable(pcb);
    tcp_recv(pcb, webReceived);
    tcp_sent(pcb, webSent);
    tcp_err(pcb, webFailed);
    return ERR_OK;
}

static void webStart() {
    static bool tried = false;
    if (webPage == nullptr || webListener != nullptr || tried) {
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
    webListener = tcp_listen_with_backlog(pcb, 2);
    if (webListener == nullptr) {
        showLog("Web: can't listen on TCP 80");
        tcp_close(pcb);
        return;
    }
    tcp_accept(webListener, webAccepted);
    showLog("Web: page on http://%s.local/", name());
}

/// @brief Core 1, once a loop: our command's reply, and timeouts.
static void webPoll(uint64_t now) {
    if (webListener == nullptr && webPage != nullptr && listener != nullptr) {
        webStart();  // The page came after the WiFi did.
    }
    if (webWaiting && owner == Owner::WEB) {
        Step s = step;
        if (s == Step::DONE) {
            webWaiting = false;
            setStep(Step::SENDING);
            if (web == nullptr) {
                setStep(Step::IDLE);  // The browser gave up.
            } else {
                webRespond(200, "text/plain; charset=utf-8", reply, replyLen,
                           true);
            }
        } else if (s == Step::WAITING && now - waitingSinceUs > kCore0WaitUs) {
            critical_section_enter_blocking(&lock);
            bool calledOff = step == Step::WAITING;
            if (calledOff) {
                step = Step::IDLE;
            }
            critical_section_exit(&lock);
            if (calledOff) {
                webWaiting = false;
                webText(504, "The lights' core didn't take that in 5 s; is it "
                             "stuck?\n");
            }
        }
    }
    webPump();
    if (web != nullptr && !webWaiting && now - webSinceUs > kWebTimeoutUs) {
        webDrop(true);  // Said nothing useful, or never read its answer.
    }
}

void RemoteCommands::start() {
    webStart();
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

#endif  // SHOW_WIFI

}  // namespace show
