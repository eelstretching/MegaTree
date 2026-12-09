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
    if (step == Step::WAITING || step == Step::SENDING) {
        step = Step::IDLE;
    }
    critical_section_exit(&lock);
}

/// @brief Sends as much more of the reply as lwIP will take.
static void pump() {
    if (client == nullptr || step != Step::SENDING) {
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
    if (step == Step::WAITING || step == Step::SENDING) {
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

void RemoteCommands::start() {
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
    Step s = step;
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

#endif  // SHOW_WIFI

}  // namespace show
