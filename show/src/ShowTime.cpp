#include "ShowTime.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HomeAssistant.h"
#include "ShowLog.h"
#include "ShowRemote.h"
#include "ShowSchedule.h"
#include "ds3231.hpp"
#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "hardware/irq.h"
#include "hardware/timer.h"
#include "hardware/structs/scb.h"
#include "hardware/watchdog.h"
#include "pico/critical_section.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

#if SHOW_WIFI
#include "lwip/dns.h"
#include "lwip/pbuf.h"
#include "lwip/udp.h"
#include "pico/cyw43_arch.h"
#include "wifi_secrets.h"
#endif

#ifndef SHOW_OTA
#define SHOW_OTA 0
#endif
//
// A network name (name.local, mDNS) without over-the-air updates: WiFi builds
// for boards without the OTA flash layout, like the budget board's Pico 2 W.
#ifndef SHOW_MDNS
#define SHOW_MDNS 0
#endif
#define SHOW_NAMED (SHOW_OTA || SHOW_MDNS)
#if SHOW_NAMED
#include "lwip/apps/mdns.h"
#include "lwip/netif.h"
#endif
#if SHOW_OTA
#include "ota.hpp"
#include "hardware/structs/watchdog.h"
#include "pico/bootrom.h"
#include "pico/flash.h"
#endif

//
// Where the DS3231 is. The LED processor board's is on its default I2C
// (I2C0, GPIO32/33); Steve's Pico 2 W perfboard has an MH mini DS3231 module
// on I2C1, GPIO26/27.
#ifndef SHOW_RTC_I2C
#ifdef LED_PROCESSOR_BOARD
#define SHOW_RTC_I2C PICO_DEFAULT_I2C
#define SHOW_RTC_SDA_PIN PICO_DEFAULT_I2C_SDA_PIN
#define SHOW_RTC_SCL_PIN PICO_DEFAULT_I2C_SCL_PIN
#else
#define SHOW_RTC_I2C 1
#define SHOW_RTC_SDA_PIN 26
#define SHOW_RTC_SCL_PIN 27
#endif
#endif

namespace show {

//
// How often to do things, in microseconds.
static constexpr uint64_t kRtcReadEveryUs = 10ull * 60 * 1000000;
static constexpr uint64_t kNtpEveryUs = 4ull * 3600 * 1000000;
// With no RTC to carry the time between syncs, sync more often.
static constexpr uint64_t kNtpEveryNoRtcUs = 30ull * 60 * 1000000;
static constexpr uint64_t kNtpRetryUs = 5ull * 60 * 1000000;
static constexpr uint64_t kWifiRetryUs = 60ull * 1000000;
static constexpr uint8_t kQuickRetryS[] = {1, 2, 4, 8};

static constexpr uint32_t kReady = 0x5157AB1E;

const char* sourceName(TimeSource s) {
    switch (s) {
        case TimeSource::RTC:
            return "RTC";
        case TimeSource::NTP:
            return "NTP";
        default:
            return "none";
    }
}

static critical_section_t lock;
static TimeStatus shared;
static volatile bool ntpWanted = false;
// Frames core 0 has drawn (ShowDirector::update calls noteFrame()).
static volatile uint32_t framesDrawn = 0;

//
// Core 1's health, for S. Core 1 writes these without a lock (a word each),
// core 0 only reads them.
static volatile uint64_t core1BeatUs = 0;
static const char* volatile core1Where = "starting";
static volatile uint32_t core1Beats = 0;

static inline void at(const char* where) {
    core1Where = where;
    core1BeatUs = time_us_64();
}

//
// Core 1 never prints itself: during an update it pauses core 0 for every
// flash write, and a print from core 1 while core 0 holds the USB serial
// lock could wedge it. Everything core 1 says goes through the show log
// (ShowLog.h), which core 0 prints between frames.
#define tlog showLog

//
// Core 0 watches core 1's heartbeat. If core 1 stops for this long, it's
// hung (no WiFi, no clock, no updates) and nothing on core 1 can fix that,
// so core 0 reboots the board: a plain reboot has always brought it back.
// Nothing core 1 does legitimately takes this long without a beat (a WiFi
// join and an NTP sync both beat as they go).
static constexpr uint64_t kCore1StuckUs = 30ull * 1000000;
//
// The reboots are counted in a watchdog scratch register (it survives a
// reboot), so a board that hangs every time doesn't reboot for ever: after
// this many in a row it gives up and just keeps the lights going. Ten
// healthy minutes clears the count.
static constexpr uint32_t kMaxStuckReboots = 5;
static constexpr uint32_t kStuckMagic = 0x57c10000u;
static constexpr uint64_t kHealthyUs = 10ull * 60 * 1000000;
static uint32_t stuckReboots = 0;

static bool trialPending();

static void watchCore1() {
    uint64_t beat = core1BeatUs;
    uint64_t now = time_us_64();
    if (stuckReboots > 0 && now > kHealthyUs && now - beat < kCore1StuckUs) {
        stuckReboots = 0;
    }
    //
    // A trial that hasn't committed is the bootrom's to roll back.
    if (beat == 0 || now - beat < kCore1StuckUs || trialPending()) {
        return;
    }
    static bool gaveUp = false;
    if (stuckReboots >= kMaxStuckReboots) {
        if (!gaveUp) {
            showLog("Show: core 1 is stuck again (%s), after %lu reboots in a "
                   "row; leaving it, the lights go on",
                   core1Where, (unsigned long)stuckReboots);
            gaveUp = true;
        }
        return;
    }
    showLog("Show: core 1 has been stuck for %llu s (%s); rebooting",
           (unsigned long long)((now - beat) / 1000000), core1Where);
    watchdog_hw->scratch[1] = kStuckMagic | (stuckReboots + 1);
    ShowLog::drain(16);  // If anyone's listening; the log keeps it anyway.
    watchdog_reboot(0, 0, 0);
}

void TimeService::noteFrame() {
    framesDrawn = framesDrawn + 1;
    ShowLog::drain(4);
    watchCore1();
}

#if SHOW_NAMED
// Each show firmware gets its own name and label, from show_ota() in
// show/CMakeLists.txt.
extern const char kOtaName[];
extern const char kOtaLabelTag[];
#endif

const char* TimeService::hostName() {
#if SHOW_NAMED
    return kOtaName;
#else
    return "";
#endif
}

TimeStatus TimeService::status() {
    critical_section_enter_blocking(&lock);
    TimeStatus s = shared;
    critical_section_exit(&lock);
    return s;
}

void TimeService::requestNtp() { ntpWanted = true; }

//
// The showcase reel's cue from show/reel.py. Core 1 sets it (under the
// lock) when one arrives; core 0 takes it. reelCueSeq only moves when the cue
// changes, so the repeats reel.py sends (in case one goes astray) don't
// start the reel over.
static int64_t reelCueUs = 0;
static uint32_t reelCueSeq = 0;

bool TimeService::takeReelCue(int64_t& startUs) {
    static uint32_t taken = 0;
    critical_section_enter_blocking(&lock);
    bool fresh = reelCueSeq != taken;
    taken = reelCueSeq;
    startUs = reelCueUs;
    critical_section_exit(&lock);
    return fresh;
}

//
// The ruler's cue from show/ruler.py, the same way: core 1 sets it and core
// 0 takes it.
static int rulerCuePx = 0;
static uint32_t rulerCueSeq = 0;

bool TimeService::takeRulerCue(int& pixels) {
    static uint32_t taken = 0;
    critical_section_enter_blocking(&lock);
    bool fresh = rulerCueSeq != taken;
    taken = rulerCueSeq;
    pixels = rulerCuePx;
    critical_section_exit(&lock);
    return fresh;
}

/// @brief Changes the shared status under the lock.
template <typename F>
static void update(F f) {
    critical_section_enter_blocking(&lock);
    f(shared);
    critical_section_exit(&lock);
}

/// @brief Sets the time: the time since 1970 is time_us_64() plus offsetUs.
/// Returns how far that moved it.
static int64_t publish(int64_t offsetUs, TimeSource source) {
    int64_t step = 0;
    update([&](TimeStatus& s) {
        step = s.source == TimeSource::NONE ? 0 : offsetUs - s.offsetUs;
        s.offsetUs = offsetUs;
        s.source = source;
        s.syncedAtUs = time_us_64();
    });
    return step;
}

static int64_t currentOffset() {
    int64_t o;
    update([&](TimeStatus& s) { o = s.offsetUs; });
    return o;
}

//
// The RTC.

static Ds3231* rtc = nullptr;

/// @brief Frees an I2C bus that a DS3231 is holding. If we reset in the
/// middle of reading it, the DS3231 (which runs on, on its battery) can be
/// left half way through sending a byte, holding SDA low and waiting for
/// clocks that never come, and it then ignores us until it loses power. Up
/// to nine clocks on SCL let it finish the byte, and a stop condition ends
/// the transfer.
/// @return false if the bus is still stuck (SDA or SCL held low)
static bool rtcBusRecover() {
    gpio_init(SHOW_RTC_SDA_PIN);
    gpio_init(SHOW_RTC_SCL_PIN);
    gpio_pull_up(SHOW_RTC_SDA_PIN);
    gpio_pull_up(SHOW_RTC_SCL_PIN);
    // Open drain by hand: drive low by switching the pin to an output (its
    // output value is 0), let it float high by switching it back to an input.
    gpio_put(SHOW_RTC_SDA_PIN, 0);
    gpio_put(SHOW_RTC_SCL_PIN, 0);
    gpio_set_dir(SHOW_RTC_SDA_PIN, GPIO_IN);
    gpio_set_dir(SHOW_RTC_SCL_PIN, GPIO_IN);
    sleep_us(10);
    if (!gpio_get(SHOW_RTC_SCL_PIN)) {
        //
        // Nothing we can clock our way out of: something is holding SCL low.
        tlog("Time: the DS3231's I2C clock line (GPIO%d) is stuck low; "
               "going without the RTC\n",
               SHOW_RTC_SCL_PIN);
        return false;
    }
    if (gpio_get(SHOW_RTC_SDA_PIN)) {
        return true;  // The bus is free.
    }
    int clocks = 0;
    while (!gpio_get(SHOW_RTC_SDA_PIN) && clocks < 9) {
        gpio_set_dir(SHOW_RTC_SCL_PIN, GPIO_OUT);
        sleep_us(5);
        gpio_set_dir(SHOW_RTC_SCL_PIN, GPIO_IN);
        sleep_us(5);
        clocks++;
    }
    // A stop: SDA low to high while SCL is high.
    gpio_set_dir(SHOW_RTC_SDA_PIN, GPIO_OUT);
    sleep_us(5);
    gpio_set_dir(SHOW_RTC_SCL_PIN, GPIO_IN);
    sleep_us(5);
    gpio_set_dir(SHOW_RTC_SDA_PIN, GPIO_IN);
    sleep_us(5);
    bool freed = gpio_get(SHOW_RTC_SDA_PIN) && gpio_get(SHOW_RTC_SCL_PIN);
    tlog("Time: the DS3231 was holding the I2C bus; %d clocks %s it\n",
           clocks, freed ? "freed" : "did NOT free");
    return freed;
}

static bool rtcStart() {
#if SHOW_NO_RTC
    tlog("Time: built with SHOW_RTC=OFF, so no DS3231; the time comes from "
           "NTP\n");
    return false;
#endif
    tlog("Time: looking for the DS3231 on I2C%d (GPIO%d/%d)\n", SHOW_RTC_I2C,
           SHOW_RTC_SDA_PIN, SHOW_RTC_SCL_PIN);
    if (!rtcBusRecover()) {
        return false;
    }
    i2c_init(I2C_INSTANCE(SHOW_RTC_I2C), 100 * 1000);
    gpio_set_function(SHOW_RTC_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(SHOW_RTC_SCL_PIN, GPIO_FUNC_I2C);
    gpio_pull_up(SHOW_RTC_SDA_PIN);
    gpio_pull_up(SHOW_RTC_SCL_PIN);
    //
    // The driver's reads and writes wait for as long as the bus takes, so
    // first ask for one byte with a timeout: a DS3231 that won't answer
    // properly must not hang this core, which also runs the WiFi and NTP.
    uint8_t reg = 0, sec = 0;
    if (i2c_write_timeout_us(I2C_INSTANCE(SHOW_RTC_I2C), 0x68, &reg, 1, true,
                             20000) != 1 ||
        i2c_read_timeout_us(I2C_INSTANCE(SHOW_RTC_I2C), 0x68, &sec, 1, false,
                            20000) != 1) {
        tlog("Time: no answer from a DS3231 on I2C%d (GPIO%d/%d)\n",
               SHOW_RTC_I2C, SHOW_RTC_SDA_PIN, SHOW_RTC_SCL_PIN);
        return false;
    }
    static Ds3231 chip(I2C_INSTANCE(SHOW_RTC_I2C));
    if (!chip.init()) {
        tlog("Time: no DS3231 on I2C%d (GPIO%d/%d)\n", SHOW_RTC_I2C,
               SHOW_RTC_SDA_PIN, SHOW_RTC_SCL_PIN);
        return false;
    }
    rtc = &chip;
    if (rtc->lostPower()) {
        tlog("Time: the DS3231 lost power, so its time can't be trusted "
               "until NTP sets it\n");
        return false;
    }
    return true;
}

static int64_t unixSeconds(const datetime_t& dt) {
    return toUnixSeconds(dt.year, dt.month, dt.day, dt.hour, dt.min, dt.sec);
}

/// @brief Reads the RTC right as its seconds tick over, so we know the time
/// to about a millisecond rather than to the second. Takes up to a second.
/// @param offsetUs set to the time since 1970 minus time_us_64()
static bool rtcRead(int64_t& offsetUs) {
    if (rtc == nullptr) {
        return false;
    }
    auto first = rtc->getDatetime();
    if (!first) {
        return false;
    }
    //
    // The DS3231 copies its counters into the registers we read at the start
    // of each read, so the tick came between the start of the last read that
    // showed the old second and the start of the first that shows the new
    // one. Reads back to back are under a millisecond apart.
    uint64_t prevStart = time_us_64();
    uint64_t deadline = prevStart + 1200000;
    while (time_us_64() < deadline) {
        uint64_t start = time_us_64();
        auto dt = rtc->getDatetime();
        if (!dt) {
            return false;
        }
        if (dt->sec != first->sec) {
            uint64_t tick = (prevStart + start) / 2;
            offsetUs = unixSeconds(*dt) * kUsPerSecond - (int64_t)tick;
            return true;
        }
        prevStart = start;
    }
    tlog("Time: the DS3231's seconds aren't ticking\n");
    return false;
}
#if SHOW_WIFI
// Only NTP sets the RTC, so this is only built with WiFi.
/// @brief Sets the RTC from our time. Waits for the start of the next second
/// and writes it then: writing the seconds restarts the DS3231's count
/// within the second, so it ticks in step with us from then on.
static bool rtcWrite(int64_t offsetUs) {
    if (rtc == nullptr) {
        return false;
    }
    int64_t now = (int64_t)time_us_64() + offsetUs;
    int64_t next = (now / kUsPerSecond + 1) * kUsPerSecond;
    while ((int64_t)time_us_64() + offsetUs < next) {
        tight_loop_contents();
    }
    int y, mo, d, h, mi, s;
    localTime(next, 0, y, mo, d, h, mi, s);
    datetime_t dt = {};
    dt.year = y;
    dt.month = mo;
    dt.day = d;
    dt.hour = h;
    dt.min = mi;
    dt.sec = s;
    dt.dotw = 0;
    return rtc->setDatetime(dt);
}
#endif  // SHOW_WIFI

//
// NTP and the WiFi.

#if SHOW_WIFI

static constexpr char kNtpServer[] = "pool.ntp.org";
static constexpr uint16_t kNtpPort = 123;
static constexpr uint32_t kNtpDelta = 2208988800u;
static constexpr int kNtpTries = 4;
static constexpr int64_t kNtpMaxRttUs = 300000;

struct NtpReply {
    volatile bool got;
    uint64_t at;
    uint8_t msg[48];
};

static void ntpRecv(void* arg, udp_pcb*, pbuf* p, const ip_addr_t*,
                    u16_t port) {
    uint64_t at = time_us_64();
    NtpReply* r = (NtpReply*)arg;
    if (!r->got && port == kNtpPort && p->tot_len >= 48) {
        pbuf_copy_partial(p, r->msg, 48, 0);
        r->at = at;
        r->got = true;
    }
    pbuf_free(p);
}

struct DnsResult {
    volatile bool done;
    volatile bool ok;
    ip_addr_t addr;
};

static void dnsFound(const char*, const ip_addr_t* ip, void* arg) {
    DnsResult* r = (DnsResult*)arg;
    if (ip != nullptr) {
        r->addr = *ip;
        r->ok = true;
    }
    r->done = true;
}

/// @brief Polls the radio until done is true or timeoutUs passes.
static bool pollUntil(volatile bool& done, uint64_t timeoutUs) {
    uint64_t deadline = time_us_64() + timeoutUs;
    while (!done && time_us_64() < deadline) {
        core1BeatUs = time_us_64();
        cyw43_arch_poll();
        tight_loop_contents();
    }
    return done;
}

static int64_t ntpTimeUs(const uint8_t* b) {
    uint32_t sec = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 |
                   (uint32_t)b[2] << 8 | b[3];
    uint32_t frac = (uint32_t)b[4] << 24 | (uint32_t)b[5] << 16 |
                    (uint32_t)b[6] << 8 | b[7];
    return ((int64_t)sec - kNtpDelta) * kUsPerSecond +
           (int64_t)(((uint64_t)frac * 1000000) >> 32);
}

/// @brief Asks the time server a few times and keeps the answer with the
/// shortest round trip, which is the one we can trust most.
static bool ntpSync(int64_t& offsetUs, int64_t& rttUs) {
    DnsResult dns = {};
    cyw43_arch_lwip_begin();
    err_t err = dns_gethostbyname(kNtpServer, &dns.addr, dnsFound, &dns);
    cyw43_arch_lwip_end();
    if (err == ERR_OK) {
        dns.ok = dns.done = true;
    } else if (err != ERR_INPROGRESS || !pollUntil(dns.done, 5000000) ||
               !dns.ok) {
        tlog("Time: couldn't look up %s\n", kNtpServer);
        return false;
    }

    udp_pcb* pcb = udp_new_ip_type(IPADDR_TYPE_ANY);
    if (pcb == nullptr) {
        return false;
    }
    NtpReply reply;
    udp_recv(pcb, ntpRecv, &reply);
    bool good = false;
    rttUs = INT64_MAX;
    for (int i = 0; i < kNtpTries; i++) {
        reply.got = false;
        pbuf* p = pbuf_alloc(PBUF_TRANSPORT, 48, PBUF_RAM);
        if (p == nullptr) {
            break;
        }
        uint8_t* req = (uint8_t*)p->payload;
        memset(req, 0, 48);
        req[0] = 0x23;  // No leap warning, version 4, client.
        cyw43_arch_lwip_begin();
        uint64_t sent = time_us_64();
        udp_sendto(pcb, p, &dns.addr, kNtpPort);
        cyw43_arch_lwip_end();
        pbuf_free(p);
        if (!pollUntil(reply.got, 1000000)) {
            continue;
        }
        const uint8_t* m = reply.msg;
        if ((m[0] & 0x07) != 4 || m[1] == 0) {
            continue;  // Not a server reply, or a kiss-of-death.
        }
        int64_t serverRx = ntpTimeUs(m + 32);
        int64_t serverTx = ntpTimeUs(m + 40);
        int64_t rtt = (int64_t)(reply.at - sent) - (serverTx - serverRx);
        if (rtt < 0 || rtt > kNtpMaxRttUs || rtt >= rttUs) {
            continue;
        }
        //
        // The usual NTP sum: assume the trip out took as long as the trip
        // back.
        rttUs = rtt;
        offsetUs = ((serverRx - (int64_t)sent) + (serverTx - (int64_t)reply.at)) / 2;
        good = true;
        sleep_ms(50);
    }
    udp_remove(pcb);
    if (good && offsetUs + (int64_t)time_us_64() <
                    toUnixSeconds(2026, 1, 1, 0, 0, 0) * kUsPerSecond) {
        tlog("Time: NTP gave a time before 2026; ignoring it\n");
        good = false;
    }
    return good;
}

static bool wifiUp() {
    return cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) ==
           CYW43_LINK_UP;
}

//
// The home network takes a processor board about 10 s to let on (the show
// router about 3), and 20 s wasn't always enough; the uber test's 30 s is.
static constexpr uint32_t kJoinTimeoutMs = 30000;

static const char* linkName(int link) {
    switch (link) {
        case CYW43_LINK_DOWN: return "down";
        case CYW43_LINK_JOIN: return "joining";
        case CYW43_LINK_NOIP: return "joined, waiting for an IP address (DHCP)";
        case CYW43_LINK_UP: return "up";
        case CYW43_LINK_FAIL: return "join failed";
        case CYW43_LINK_NONET: return "network not seen";
        case CYW43_LINK_BADAUTH: return "password turned down";
        default: return "?";
    }
}

static void trialJoined();

/// @brief One join, like cyw43_arch_wifi_connect_timeout_ms, but saying how
/// far it gets and when, and counting the scans that didn't see the network
/// (the SDK's version quietly starts those over, so a network the radio
/// never sees just looks like "still joining").
static int join(uint32_t auth) {
    int err = cyw43_arch_wifi_connect_async(SHOW_WIFI_SSID, SHOW_WIFI_PASSWORD,
                                            auth);
    if (err != 0) {
        return err;
    }
    uint64_t start = time_us_64();
    uint64_t until = start + (uint64_t)kJoinTimeoutMs * 1000;
    int last = CYW43_LINK_DOWN;
    int unseen = 0;
    while (true) {
        int link = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
        if (link == CYW43_LINK_NONET) {
            unseen++;
            err = cyw43_arch_wifi_connect_async(SHOW_WIFI_SSID,
                                                SHOW_WIFI_PASSWORD, auth);
            if (err != 0) {
                return err;
            }
            link = CYW43_LINK_JOIN;
        }
        if (link != last && link != CYW43_LINK_JOIN) {
            tlog("Time: WiFi %s after %.1f s\n", linkName(link),
                   (time_us_64() - start) / 1e6);
        }
        if (link == CYW43_LINK_NOIP && last != CYW43_LINK_NOIP) {
            trialJoined();
        }
        last = link;
        if (link == CYW43_LINK_UP) {
            return 0;
        }
        if (link == CYW43_LINK_BADAUTH) {
            return PICO_ERROR_BADAUTH;
        }
        if (link == CYW43_LINK_FAIL) {
            return PICO_ERROR_CONNECT_FAILED;
        }
        if (time_us_64() >= until) {
            tlog("Time: WiFi gave up after %u s: %s; %d scans didn't see %s\n",
                   (unsigned)(kJoinTimeoutMs / 1000), linkName(link), unseen,
                   SHOW_WIFI_SSID);
            return PICO_ERROR_TIMEOUT;
        }
        at("joining WiFi");
        cyw43_arch_poll();
        cyw43_arch_wait_for_work_until(make_timeout_time_ms(50));
    }
}

static bool wifiConnect() {
    //
    // The password's length (never the password) shows whether it made it
    // through the build intact.
    tlog("Time: joining WiFi %s (password %u characters)\n", SHOW_WIFI_SSID,
           (unsigned)strlen(SHOW_WIFI_PASSWORD));
    int r = join(CYW43_AUTH_WPA2_AES_PSK);
    if (r == PICO_ERROR_BADAUTH) {
        //
        // A router in WPA2/WPA3 mode can turn down a WPA2-only join.
        tlog("Time: WPA2 join turned down (%d); trying WPA2/WPA3\n", r);
        r = join(CYW43_AUTH_WPA3_WPA2_AES_PSK);
    }
    if (r != 0) {
        tlog("Time: not on WiFi yet (%d)\n", r);
        return false;
    }
    return true;
}

//
// show/reel.py starts and stops the showcase reel on every prop at once with
// one small UDP message each: "REEL <start, ms since 1970 UTC>" or "REEL
// OFF". The prop answers with its name, what it took, and its own clock, so
// reel.py can show that they all agree on the time. show/ruler.py uses the
// same port: "RULER <pixels>" or "RULER OFF".
static constexpr uint16_t kCuePort = 4243;
static udp_pcb* cuePcb = nullptr;

static void setReelCue(int64_t startUs) {
    critical_section_enter_blocking(&lock);
    if (reelCueUs != startUs) {
        reelCueUs = startUs;
        reelCueSeq++;
    }
    critical_section_exit(&lock);
}

static void setRulerCue(int pixels) {
    //
    // Every cue counts, even a repeat, so the same ruler sent again after it
    // timed out comes back on (the director ignores repeats while it's on).
    critical_section_enter_blocking(&lock);
    rulerCuePx = pixels;
    rulerCueSeq++;
    critical_section_exit(&lock);
}

static void cueReceived(void*, udp_pcb* pcb, pbuf* p, const ip_addr_t* addr,
                        u16_t port) {
    char msg[40];
    u16_t n = pbuf_copy_partial(p, msg, sizeof msg - 1, 0);
    msg[n] = 0;
    pbuf_free(p);
    const char* name = TimeService::hostName()[0] ? TimeService::hostName()
                                                  : "prop";
    TimeStatus st = TimeService::status();
    long long clockMs =
        st.source == TimeSource::NONE
            ? 0
            : (long long)(((int64_t)time_us_64() + st.offsetUs) / 1000);
    char reply[96];
    if (strncmp(msg, "RULER OFF", 9) == 0) {
        setRulerCue(0);
        snprintf(reply, sizeof reply, "OK %s ruler off", name);
    } else if (strncmp(msg, "RULER ", 6) == 0) {
        char* end;
        long px = strtol(msg + 6, &end, 10);
        if (px <= 0 || px > 1000 || end == msg + 6) {
            snprintf(reply, sizeof reply, "BAD %s %s", name, msg);
        } else {
            setRulerCue((int)px);
            snprintf(reply, sizeof reply, "OK %s ruler %ld", name, px);
        }
    } else if (strncmp(msg, "REEL OFF", 8) == 0) {
        setReelCue(0);
        snprintf(reply, sizeof reply, "OK %s off clock %lld", name, clockMs);
    } else if (strncmp(msg, "REEL ", 5) == 0) {
        char* end;
        long long ms = strtoll(msg + 5, &end, 10);
        if (ms <= 0 || end == msg + 5) {
            snprintf(reply, sizeof reply, "BAD %s %s", name, msg);
        } else {
            setReelCue((int64_t)ms * 1000);
            snprintf(reply, sizeof reply, "OK %s reel %lld clock %lld", name,
                     ms, clockMs);
        }
    } else {
        snprintf(reply, sizeof reply, "BAD %s", name);
    }
    u16_t len = (u16_t)strlen(reply);
    pbuf* r = pbuf_alloc(PBUF_TRANSPORT, len, PBUF_RAM);
    if (r != nullptr) {
        memcpy(r->payload, reply, len);
        udp_sendto(pcb, r, addr, port);
        pbuf_free(r);
    }
}

/// @brief Starts listening for reel cues (once; it lasts across re-joins).
static void cueStart() {
    if (cuePcb != nullptr) {
        return;
    }
    cuePcb = udp_new_ip_type(IPADDR_TYPE_ANY);
    if (cuePcb == nullptr) {
        tlog("Reel: no UDP pcb for cues\n");
        return;
    }
    if (udp_bind(cuePcb, IP_ANY_TYPE, kCuePort) != ERR_OK) {
        tlog("Reel: can't listen on UDP %u\n", (unsigned)kCuePort);
        udp_remove(cuePcb);
        cuePcb = nullptr;
        return;
    }
    udp_recv(cuePcb, cueReceived, nullptr);
}

/// @brief Called once each time the WiFi comes up, however long it took.
static void wifiCameUp() {
    //
    // Power saving makes the radio slow to answer, which spoils NTP's round
    // trip times. Turned off once we're on, not before: the uber test, which
    // joins this network in 10 s, leaves it alone while it joins.
    cyw43_wifi_pm(&cyw43_state, CYW43_NONE_PM);
    tlog("Time: on WiFi\n");
    cueStart();
    RemoteCommands::start();
#if SHOW_MDNS
    //
    // Answer to name.local (OTA builds do this with their update server).
    // Once is enough: the responder follows the link across re-joins.
    static bool mdnsStarted = false;
    if (!mdnsStarted) {
        mdns_resp_init();
        mdns_resp_add_netif(&cyw43_state.netif[CYW43_ITF_STA], kOtaName);
        mdnsStarted = true;
        tlog("Time: answering to %s.local\n", kOtaName);
    }
#endif
}

//
// A join that has got as far as DHCP is left to finish: starting it over
// every minute also starts DHCP over, and a router that's slow to answer
// DHCP then never gets the chance. Only after this long is it started over.
static constexpr uint64_t kJoinGiveUpUs = 3ull * 60 * 1000000;

//
// A link that says it's up can still pass no traffic: after a quick re-join
// (a pushed update's boot, a rollback) the access point can be holding this
// board's old session, and lets the new one take an address and then drops
// everything. A failed NTP sync on a link that says it's up is the sign, so
// leave the network and join it again, at most this often (so a router that
// has lost the internet doesn't get a re-join every few minutes).
static constexpr uint64_t kRejoinEveryUs = 10ull * 60 * 1000000;

/// @brief Leaves the network, so the main loop joins it again from scratch.
static void wifiLeave() {
    cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    uint64_t until = time_us_64() + 500000;
    while (time_us_64() < until) {
        cyw43_arch_poll();
        sleep_ms(1);
    }
}

/// @brief How long the radio is held powered off before it's brought up.
static constexpr uint32_t kRadioOffMs = 250;

static bool radioStart() {
    //
    // cyw43_arch_init() doesn't power the RM2 up: that happens on the first
    // call that talks to it, and the errors from enable_sta_mode() are thrown
    // away. After a warm reboot (picotool, a pushed update) the bring-up can
    // fail, and the joins that follow then sit at "joining" for ever. So
    // bring it up here, check, and try again from scratch if it failed, the
    // way the processor board's uber_test and bringup do.
    //
    // Boots that the bootrom drives (a pushed image's trial, a rollback)
    // leave the RM2 wedged, and the driver's own reset only holds WL_REG_ON
    // low for 20 ms. So power the radio right off first, for long enough
    // that it starts from cold, whatever the last boot left it doing.
    gpio_init(CYW43_DEFAULT_PIN_WL_REG_ON);
    gpio_set_dir(CYW43_DEFAULT_PIN_WL_REG_ON, GPIO_OUT);
    gpio_put(CYW43_DEFAULT_PIN_WL_REG_ON, false);
    sleep_ms(kRadioOffMs);
    if (cyw43_arch_init() != 0) {
        tlog("Time: no radio, so no NTP; going by the RTC alone\n");
        return false;
    }
    int err = 0;
    for (int tries = 1; tries <= 5; tries++) {
        err = cyw43_gpio_set(&cyw43_state, CYW43_WL_GPIO_LED_PIN, false);
        if (err == 0) {
            if (tries > 1) {
                tlog("Time: the radio came up on try %d\n", tries);
            }
            break;
        }
        tlog("Time: the radio didn't come up (%d), trying again\n", err);
        //
        // A failed bring-up leaves the gSPI PIO claimed; let it go first.
        cyw43_thread_enter();
        cyw43_ll_deinit(&cyw43_state.cyw43_ll);
        cyw43_thread_exit();
        sleep_ms(500);
    }
    if (err != 0) {
        tlog("Time: no radio, so no NTP; going by the RTC alone\n");
        return false;
    }
    cyw43_arch_enable_sta_mode();
#if SHOW_NAMED
    //
    // The name goes out with DHCP too, so the router's client list shows
    // which prop is which.
    netif_set_hostname(&cyw43_state.netif[CYW43_ITF_STA], kOtaName);
#endif
    return true;
}

#endif  // SHOW_WIFI

//
// Over-the-air updates (show/OTA.md). The bootrom does the hard part: the
// flash has two firmware slots, A and B, and ota::Server writes a pushed image
// into the slot we're not running from, checks it, and reboots into it as a
// "try before you buy" trial. The bootrom gives a trial 16.7 s to commit, or
// it goes back to the image it had before. We only commit once the WiFi is
// up, the update server is listening and core 0 is drawing frames, so an
// image that can't run the show or take the next update never sticks.
#if SHOW_OTA

// kOtaLabelTag is "OTA_LABEL=ShowTree;" and so on. show/push.py finds it in
// the .uf2, and the board says the label in its hello line, so a push can't
// put the arches' firmware on the tree by mistake.
static const char* const kLabel = kOtaLabelTag + 10;

static int labelLen() { return (int)(strchr(kLabel, ';') - kLabel); }

// A second of frames.
static constexpr uint32_t kFramesBeforeCommit = 40;

// Left in a watchdog scratch register (which survives a reboot) just before
// rebooting into a pushed image, so the new image knows it came over WiFi.
static constexpr uint32_t kPushedMagic = 0x07A9B0E5;

static ota::BootState otaBoot;
static ota::Server* otaServer = nullptr;
static bool otaCommitted = false;
// This trial came from a WiFi push (rather than a USB load).
static bool otaPushed = false;
// Core 0 has set itself up to be paused while core 1 writes the flash.
static volatile bool core0Lockable = false;

static void otaProgress(uint32_t done, uint32_t total) {
    tlog("OTA: %lu/%lu blocks (%lu%%)\n", (unsigned long)done,
           (unsigned long)total, (unsigned long)(done * 100 / total));
}

static void otaInit() {
    otaBoot = ota::bootState();
    otaCommitted = !otaBoot.trial;
    otaPushed = otaBoot.trial && watchdog_hw->scratch[0] == kPushedMagic;
    watchdog_hw->scratch[0] = 0;
    update([&](TimeStatus& s) {
        s.ota = true;
        s.otaSlot = (int8_t)otaBoot.partition;
        s.otaTrial = otaBoot.trial;
    });
    tlog("OTA: %.*s, running from slot %s%s\n", labelLen(), kLabel,
           ota::slotName(otaBoot.partition),
           !otaBoot.trial ? ""
           : otaPushed    ? " as a TRIAL: commits once WiFi, the update server "
                            "and the lights are all going"
                          : " as a TRIAL from USB: commits once the lights are "
                            "going");
}

static void core1CheckIrqs();

//
// The commit came back with core 1's interrupts off (PRIMASK set). This is
// ota::commit() done here instead, noting PRIMASK at each step so the log
// says which one leaves them off.
static uint32_t primask() {
    uint32_t v;
    __asm volatile("mrs %0, primask" : "=r"(v));
    return v;
}
alignas(4) static uint8_t buyArea[4096];
struct CheckedBuy {
    int rc;
    uint32_t pmIn;
    uint32_t pmOut;
};
static void __no_inline_not_in_flash_func(doCheckedBuy)(void* arg) {
    CheckedBuy* b = (CheckedBuy*)arg;
    b->pmIn = primask();
    b->rc = rom_explicit_buy(buyArea, sizeof(buyArea));
    b->pmOut = primask();
}
static bool checkedCommit() {
    if (!ota::bootState().trial) {
        return true;
    }
    //
    // flash_safe_execute's steps, one at a time, with PRIMASK after each.
    // (Its own restore was seen handing back PRIMASK = 1.)
    CheckedBuy b = {-1, 9, 9};
    uint32_t pm0 = primask();
    if (!multicore_lockout_start_timeout_us(1000000)) {
        tlog("OTA: couldn't pause core 0 for the buy\n");
        return false;
    }
    uint32_t pm1 = primask();
    uint32_t saved = save_and_disable_interrupts();
    doCheckedBuy(&b);
    restore_interrupts_from_disabled(saved);
    uint32_t pm2 = primask();
    bool ended = multicore_lockout_end_timeout_us(1000000);
    uint32_t pm3 = primask();
    tlog("OTA: buy rc %d, ended %d; primask before %lu, after pausing core 0 "
         "%lu (saved %lu), in %lu, after rom %lu, after restore %lu, after "
         "resuming core 0 %lu\n",
         b.rc, ended, (unsigned long)pm0, (unsigned long)pm1,
         (unsigned long)saved, (unsigned long)b.pmIn, (unsigned long)b.pmOut,
         (unsigned long)pm2, (unsigned long)pm3);
    return b.rc == 0 && !ota::bootState().trial;
}

static void otaCommit() {
    tlog("OTA: committing (core 0 %s, %lu frames drawn)\n",
           core0Lockable ? "ready to pause" : "NOT set up to pause",
           (unsigned long)framesDrawn);
    stdio_flush();
    sleep_ms(50);  // Let it reach the laptop, in case the commit hangs.
    bool bought = checkedCommit();
    core1CheckIrqs();
    core1CheckIrqs();  // Again: says whether the first one's fix held.
    if (bought) {
        otaCommitted = true;
        update([&](TimeStatus& s) { s.otaTrial = false; });
        tlog(">>> OTA: COMMITTED %.*s in slot %s: it's the one that "
               "boots now\n",
               labelLen(), kLabel, ota::slotName(otaBoot.partition));
    } else {
        tlog(">>> OTA: commit FAILED: the bootrom will roll back to the "
               "old image\n");
    }
}

/// @brief Commits a trial with the WiFi up, then starts again from a clean
/// boot. The bootrom's buy keeps interrupts off for about 200 ms while it
/// rewrites flash, and a radio that's joined to a network doesn't survive
/// that: core 1 was seen hanging in the cyw43 driver a couple of seconds
/// after every such commit on the bench, even with interrupts put back
/// right. A radio that's on but not joined (a USB-loaded trial's commit)
/// is fine. So leave the network and shut the radio down first, buy, and
/// reboot: the committed image then comes up from cold, with nothing
/// half-done in the driver.
static void otaCommitPushed() {
    //
    // The trial has proved itself (WiFi, the update server and the lights
    // are all going), so give the bootrom's try-before-you-buy watchdog a
    // fresh 16.7 s for the radio shutdown and the commit. A trial whose
    // WiFi join needed retries could otherwise get here at 16.5 s and be
    // rolled back halfway through (seen on the mini tree).
    watchdog_hw->load = 0xffffff;
    tlog("OTA: WiFi and update server are up on the trial; shutting the "
         "radio down to commit\n");
    at("OTA: shutting the radio down to commit");
    wifiLeave();
    cyw43_arch_deinit();
    otaCommit();
    at("OTA: rebooting after the commit");
    tlog("OTA: rebooting to start the radio from cold\n");
    uint64_t until = time_us_64() + 300000;
    while (time_us_64() < until) {
        sleep_ms(10);  // Core 0 drains the log to the laptop meanwhile.
    }
    stdio_flush();
    watchdog_reboot(0, 0, 10);
    while (true) {
        tight_loop_contents();
    }
}

/// @brief A trial that came over USB (the first install, or a reload), or a
/// board with no partition table, has no WiFi-pushed image to protect: there
/// may be nothing older to go back to, and then a failed WiFi join would
/// leave the board in BOOTSEL. So it commits as soon as core 0 is drawing,
/// before the WiFi join (which can take 20 s). Waits up to 5 s for that.
static void otaCommitLocalTrial() {
    if (otaCommitted || otaPushed) {
        return;
    }
    uint64_t deadline = time_us_64() + 5000000;
    while (!(core0Lockable && framesDrawn >= kFramesBeforeCommit) &&
           time_us_64() < deadline) {
        sleep_ms(10);
    }
    otaCommit();
}

/// @brief Runs in core 1's loop, in the lwIP context.
static void otaPoll(bool wifiIsUp) {
    if (otaBoot.partition < 0) {
        return;  // No partition table: nowhere to put a second image.
    }
    if (otaServer == nullptr && wifiIsUp) {
        static char hello[96];
        snprintf(hello, sizeof(hello), "fw=show label=%.*s host=%s",
                 labelLen(), kLabel, kOtaName);
        static ota::Server server(hello);
        server.setProgress(otaProgress);
        server.setUpdatesAllowed(false);
        mdns_resp_init();
        mdns_resp_add_netif(&cyw43_state.netif[CYW43_ITF_STA], kOtaName);
        if (server.start()) {
            otaServer = &server;
            update([&](TimeStatus& s) { s.otaListening = true; });
            tlog("OTA: update server listening on %s:%u (%s.local)\n",
                   ip4addr_ntoa(netif_ip4_addr(&cyw43_state.netif[CYW43_ITF_STA])),
                   ota::kDefaultPort, kOtaName);
        } else {
            tlog("OTA: the update server didn't start\n");
            return;
        }
    }
    if (otaServer == nullptr) {
        return;
    }
    bool drawing = core0Lockable && framesDrawn >= kFramesBeforeCommit;
    if (!otaCommitted && drawing) {
        otaCommitPushed();
    }
    //
    // No pushes on top of a trial (it has to decide first), nor before core 0
    // can be paused for the flash writes.
    otaServer->setUpdatesAllowed(otaCommitted && drawing);
    uint32_t failures = otaServer->failures();
    update([&](TimeStatus& s) { s.otaFailures = failures; });

    if (otaServer->updateReady() &&
        to_ms_since_boot(get_absolute_time()) - otaServer->updateReadyAtMs() >
            500) {
        at("OTA: rebooting into the new image");
        tlog(">>> OTA: new image written and checked, rebooting into it\n");
        //
        // Say goodbye to the access point before the radio goes dark. The
        // new image joins again within seconds, and if the AP still holds
        // this board's old session it can let the new one join and take an
        // address and then pass it no traffic.
        wifiLeave();
        sleep_ms(100);  // Let the USB serial drain.
        cyw43_arch_deinit();
        watchdog_hw->scratch[0] = kPushedMagic;
        otaServer->rebootIntoUpdate();
    }
}

#endif  // SHOW_OTA

#if SHOW_WIFI
/// @brief Called when a join gets as far as DHCP. A pushed trial has only
/// the bootrom's 16.7 s to get on WiFi and commit, and a router that's slow
/// with DHCP (13.7 s at arches2) would roll it back. Joining the network is
/// real progress, so give the trial a fresh 16.7 s, once per boot: a trial
/// that then never gets an address still rolls back.
static void trialJoined() {
#if SHOW_OTA
    static bool extended = false;
    if (otaPushed && !otaCommitted && !extended) {
        extended = true;
        watchdog_hw->load = 0xffffff;
        tlog("OTA: trial joined WiFi; fresh 16.7 s for DHCP and the commit\n");
    }
#endif
}
#endif  // SHOW_WIFI

static bool trialPending() {
#if SHOW_OTA
    return !otaCommitted;
#else
    return false;
#endif
}

static void doRtcRead() {
    int64_t offset;
    if (!rtcRead(offset)) {
        tlog("Time: couldn't read the DS3231\n");
        return;
    }
    int64_t step = publish(offset, TimeSource::RTC);
    update([&](TimeStatus& s) { s.rtcStepUs = step; });
}

//
// A sampler for core 1: a timer interrupt on core 1, five times a second,
// notes the instruction core 1 was running when it went off. When core 1
// hangs, S shows where (look the address up with arm-none-eabi-addr2line
// on the .elf that's running). If the samples stop too, core 1 is stuck
// with interrupts off. It uses TIMER1's alarm 0, which nothing else does,
// at a higher priority than everything else on core 1, so it also catches
// an interrupt that keeps firing.
static volatile uint32_t sampledPc = 0;
static volatile uint32_t sampledLr = 0;
static volatile uint64_t sampledAtUs = 0;
static volatile uint32_t samples = 0;
static constexpr uint32_t kSampleEveryUs = 200000;

extern "C" void __attribute__((used)) showCore1SampleC(const uint32_t* frame) {
    timer1_hw->intr = 1u << 0;
    sampledLr = frame[5];
    sampledPc = frame[6];
    sampledAtUs = time_us_64();
    samples = samples + 1;
    timer1_hw->alarm[0] = timer1_hw->timerawl + kSampleEveryUs;
}

//
// The exception frame (r0-r3, r12, lr, pc, xpsr) is on whichever stack the
// interrupted code was using.
extern "C" void __attribute__((naked)) showCore1SampleIsr() {
    __asm volatile(
        "tst lr, #4\n"
        "ite eq\n"
        "mrseq r0, msp\n"
        "mrsne r0, psp\n"
        "b showCore1SampleC\n");
}

static void core1SamplerStart() {
    timer_hardware_alarm_claim(timer1_hw, 0);
    irq_set_exclusive_handler(TIMER1_IRQ_0, showCore1SampleIsr);
    irq_set_priority(TIMER1_IRQ_0, PICO_HIGHEST_IRQ_PRIORITY);
    hw_set_bits(&timer1_hw->inte, 1u << 0);
    irq_set_enabled(TIMER1_IRQ_0, true);
    timer1_hw->alarm[0] = timer1_hw->timerawl + kSampleEveryUs;
}

//
// The sampler showed core 1's interrupts dying at the OTA commit (a
// flash_safe_execute around rom_explicit_buy), after which core 1 hung in its
// next wait. Each pass of core 1's loop checks that its interrupts are still
// on (PRIMASK, BASEPRI, the sampler's NVIC enable, SCR.SLEEPDEEP) and that
// the sampler is still ticking; if not, it logs what it found, once per
// kind, and puts it right.
static void core1CheckIrqs() {
    uint32_t pm, basepri;
    __asm volatile("mrs %0, primask" : "=r"(pm));
    __asm volatile("mrs %0, basepri" : "=r"(basepri));
    bool nvic = irq_is_enabled(TIMER1_IRQ_0);
    bool deep = scb_hw->scr & M33_SCR_SLEEPDEEP_BITS;
    bool armed = timer1_hw->armed & 1u;
    bool stale = sampledAtUs != 0 && time_us_64() - sampledAtUs > 3 * kSampleEveryUs;
    if (!pm && !basepri && nvic && !deep && !stale) {
        return;
    }
    static uint32_t reported = 0;
    if (reported < 8) {
        reported++;
        tlog("IRQ FIX (%s): pm %lu bp %lu nvic %d deep %d armed %d, "
             "sample %llu ms ago\n",
             core1Where, (unsigned long)pm, (unsigned long)basepri, nvic,
             deep, armed,
             (unsigned long long)((time_us_64() - sampledAtUs) / 1000));
    }
    hw_clear_bits(&scb_hw->scr, M33_SCR_SLEEPDEEP_BITS);
    __asm volatile("msr basepri, %0" ::"r"(0) : "memory");
    irq_set_enabled(TIMER1_IRQ_0, true);
    if (!armed) {
        timer1_hw->alarm[0] = timer1_hw->timerawl + kSampleEveryUs;
    }
    __asm volatile("cpsie i" ::: "memory");
}

static void core1Main() {
    core1SamplerStart();
    bool radio = false;
#if SHOW_OTA
    otaInit();
#endif
#if SHOW_WIFI
    at("starting the radio");
    radio = radioStart();
#endif
    update([&](TimeStatus& s) { s.radioOk = radio; });
    //
    // The radio has its PIO state machine; core 0 can claim the rest.
    multicore_fifo_push_blocking(kReady);

#if SHOW_OTA
    //
    // Before the RTC, so a DS3231 that misbehaves can't hold up the commit.
    at("committing a USB-loaded trial");
    otaCommitLocalTrial();
#endif
    at("starting the RTC");
    bool rtcOk = rtcStart();
    update([&](TimeStatus& s) { s.rtcOk = rtcOk; });
    if (rtcOk) {
        doRtcRead();
        int y, mo, d, h, mi, s;
        localTime((int64_t)time_us_64() + currentOffset(), 0, y, mo, d, h, mi,
                  s);
        tlog("Time: DS3231 says %04d-%02d-%02d %02d:%02d:%02d UTC\n", y, mo,
               d, h, mi, s);
    }

    uint64_t nextRtc = time_us_64() + kRtcReadEveryUs;
#if SHOW_WIFI
    uint64_t nextNtp = 0;
    uint64_t nextWifi = 0;
    uint64_t joinStartedUs = 0;
    uint64_t lastRejoinUs = 0;
    uint32_t quickRetries = 0;
    bool wasUp = false;
#endif
    while (true) {
        uint64_t now = time_us_64();
        core1Beats = core1Beats + 1;
        at("loop");
        core1CheckIrqs();
#if SHOW_WIFI
        if (radio) {
            at("cyw43 poll (WiFi, update server)");
            cyw43_arch_poll();
            at("loop");
            bool up = wifiUp();
            if (!up && now >= nextWifi) {
                int link = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
                bool underway =
                    (link == CYW43_LINK_JOIN || link == CYW43_LINK_NOIP) &&
                    now - joinStartedUs < kJoinGiveUpUs;
                uint64_t wait = kWifiRetryUs;
                if (underway) {
                    tlog("Time: WiFi still %s; leaving it to finish\n",
                           linkName(link));
                } else {
                    joinStartedUs = time_us_64();
                    at("joining WiFi");
                    up = wifiConnect();
                    //
                    // An access point can turn down a join that comes
                    // seconds after the last one (as after a pushed update's
                    // reboot) and take the next a little later, and a pushed
                    // trial has only 16.7 s to get on the WiFi. So the first
                    // few retries come quickly, and only then once a minute.
                    if (up) {
                        quickRetries = 0;
                    } else if (quickRetries < count_of(kQuickRetryS)) {
                        wait = kQuickRetryS[quickRetries++] * 1000000ull;
                    }
                    if (!up) {
                        tlog("Time: trying the WiFi again in %llu s\n",
                             (unsigned long long)(wait / 1000000));
                    }
                }
                nextWifi = time_us_64() + wait;
            }
            if (up && !wasUp) {
                wifiCameUp();
            }
            wasUp = up;
            update([&](TimeStatus& s) { s.wifiUp = up; });
#if SHOW_OTA
            at("OTA poll");
            otaPoll(up);
#endif
            at("WiFi commands");
            RemoteCommands::poll();
            at("MQTT (Home Assistant)");
            HomeAssistant::poll(up);
            if (up && (now >= nextNtp || ntpWanted)) {
                ntpWanted = false;
                int64_t offset, rtt;
                at("NTP");
                if (ntpSync(offset, rtt)) {
                    int64_t step = publish(offset, TimeSource::NTP);
                    update([&](TimeStatus& s) {
                        s.ntpGood++;
                        s.ntpAtUs = time_us_64();
                        s.ntpRttUs = rtt;
                        s.ntpStepUs = step;
                    });
                    tlog("Time: NTP moved the clock %+.1f ms (round trip "
                           "%.1f ms)\n",
                           step / 1000.0, rtt / 1000.0);
                    if (rtcWrite(offset)) {
                        rtcOk = true;
                        update([&](TimeStatus& s) { s.rtcOk = true; });
                    }
                    nextNtp = time_us_64() + (rtcOk ? kNtpEveryUs : kNtpEveryNoRtcUs);
                } else {
                    update([&](TimeStatus& s) { s.ntpBad++; });
                    uint64_t t = time_us_64();
                    if (lastRejoinUs == 0 || t - lastRejoinUs >= kRejoinEveryUs) {
                        tlog("Time: NTP failed on a link that says it's up; "
                               "leaving the WiFi and joining again\n");
                        lastRejoinUs = t;
                        wifiLeave();
                        quickRetries = 0;
                        nextWifi = 0;
                        nextNtp = 0;
                    } else {
                        tlog("Time: NTP failed; trying again in 5 minutes\n");
                        nextNtp = t + kNtpRetryUs;
                    }
                }
            }
        }
#endif
        if (rtcOk && now >= nextRtc) {
            nextRtc = now + kRtcReadEveryUs;
            at("RTC read");
            doRtcRead();
        }
#if SHOW_WIFI
        if (radio) {
            at("waiting for work");
            cyw43_arch_wait_for_work_until(make_timeout_time_ms(50));
            continue;
        }
#endif
        sleep_ms(50);
    }
}

//
// Core 1's stack. By default the SDK gives core 1 2 KB at the bottom of
// SCRATCH_X, right under core 0's stack, which grows down from the top of
// SCRATCH_Y. The tree's main() alone keeps 3.7 KB of animations on core 0's
// stack, so a deep call on core 0 ran down into core 1's stack and wrecked
// it: core 1 hung (no time, no WiFi, no OTA commit) while the lights went on.
// Core 1 gets its own 8 KB here instead, which also leaves core 0 all 8 KB of
// SCRATCH_X and SCRATCH_Y, and gives the WiFi stack on core 1 room to work.
// (8-byte aligned, as the ARM calling convention wants the stack.)
alignas(8) static uint32_t core1Stack[8 * 1024 / sizeof(uint32_t)];

//
// Both stacks are painted with this at start, so S can say how deep each has
// ever gone.
static constexpr uint32_t kStackPaint = 0x5ca1ab1eu;
extern "C" uint32_t __StackLimit[], __StackTop[];
extern "C" uint32_t __scratch_x_end__[], __scratch_y_start__[], __scratch_y_end__[];
static uint32_t* core0StackBottom = __StackTop;

static uint32_t untouched(const uint32_t* bottom, const uint32_t* top) {
    const uint32_t* p = bottom;
    while (p < top && *p == kStackPaint) {
        p++;
    }
    return (uint32_t)((p - bottom) * sizeof(uint32_t));
}

void TimeService::printHealth() {
    uint64_t ago = (time_us_64() - core1BeatUs) / 1000;
    printf("      core 1: %s, %llu ms ago (loop %lu, stuck reboots %lu); stack "
           "never touched: core 1 %lu of %u B, core 0 %lu B\n",
           core1Where, (unsigned long long)ago, (unsigned long)core1Beats,
           (unsigned long)stuckReboots,
           (unsigned long)untouched(core1Stack, core1Stack + count_of(core1Stack)),
           (unsigned)sizeof(core1Stack),
           (unsigned long)untouched(core0StackBottom, __StackTop));
    printf("      core 1 sampled at pc 0x%08lx (lr 0x%08lx) %llu ms ago (%lu "
           "samples)\n",
           (unsigned long)sampledPc, (unsigned long)sampledLr,
           (unsigned long long)((time_us_64() - sampledAtUs) / 1000),
           (unsigned long)samples);
}

void TimeService::start() {
    critical_section_init(&lock);
    ShowLog::init();
    RemoteCommands::init();
    HomeAssistant::init();
    //
    // Read and clear at once: only a stuck-core reboot sets it, so any other
    // reboot after this one (a USB load, a push, a power cut) starts at 0.
    uint32_t stuck = watchdog_hw->scratch[1];
    watchdog_hw->scratch[1] = 0;
    if ((stuck & 0xffff0000u) == kStuckMagic) {
        stuckReboots = stuck & 0xffu;
        showLog("Show: rebooted because core 1 was stuck (%lu in a row)",
               (unsigned long)stuckReboots);
    }
    for (auto& w : core1Stack) {
        w = kStackPaint;
    }
    //
    // Core 0's stack, which can run down through SCRATCH_Y and SCRATCH_X
    // (skipping any code or data the build put there), below where we are
    // now, less a margin for this function's own frame.
    {
        uint32_t* bottom = __StackLimit;
        if (__scratch_x_end__ > bottom) {
            bottom = __scratch_x_end__;
        }
        if (+__scratch_y_end__ > +__scratch_y_start__) {
            bottom = __scratch_y_end__;
        }
        core0StackBottom = bottom;
        uint32_t* sp;
        __asm volatile("mov %0, sp" : "=r"(sp));
        for (uint32_t* p = bottom; p < sp - 64; p++) {
            *p = kStackPaint;
        }
    }
    multicore_launch_core1_with_stack(core1Main, core1Stack, sizeof(core1Stack));
    uint32_t got = 0;
    while (got != kReady) {
        if (!multicore_fifo_pop_timeout_us(10000, &got)) {
            ShowLog::drain(8);
        }
    }
    ShowLog::drain(64);
#if SHOW_OTA
    //
    // Core 1 writes the flash during an update, and core 0 runs from it, so
    // core 0 has to be ready to be paused for each write. (This uses the
    // multicore FIFO, so it comes after the ready signal above.)
    core0Lockable = flash_safe_execute_core_init();
    if (!core0Lockable) {
        tlog("OTA: couldn't set core 0 up for flash writes; no updates\n");
    }
#endif
}

//
// Core 0's clock.

bool ShowClock::valid() { return TimeService::status().source != TimeSource::NONE; }

int64_t ShowClock::nowUs() {
    TimeStatus s = TimeService::status();
    uint64_t t = time_us_64();
    if (s.source == TimeSource::NONE) {
        return (int64_t)t + testOffsetUs;
    }
    int64_t diff = s.offsetUs - appliedUs;
    if (!have || diff > 500000 || diff < -500000) {
        appliedUs = s.offsetUs;
        have = true;
        lastUs = t;
    } else {
        //
        // Ease towards it by up to 1 us for every ms that's passed (1 ms a
        // second).
        int64_t most = (int64_t)(t - lastUs) / 1000;
        if (most > 0) {
            appliedUs += diff > most ? most : (diff < -most ? -most : diff);
            lastUs += most * 1000;
        }
    }
    return (int64_t)t + appliedUs + testOffsetUs;
}

}  // namespace show
