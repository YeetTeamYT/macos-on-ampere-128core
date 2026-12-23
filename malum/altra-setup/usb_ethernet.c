// SPDX-License-Identifier: MIT
/* usb_ethernet: macOS user-space driver for the ASIX AX88179 USB Ethernet adapter (0b95:1790), which macOS lacks.
 *
 * Moves frames between the adapter and one end of a virtual Ethernet pair: feth0 is the interface macOS uses, with the
 * adapter's MAC address; this program reads and writes feth1 through BPF. Run as root.
 * Built on Linux without Apple's SDK, so frameworks are loaded at run time and their types are declared here.
 * Register facts are from FreeBSD's if_axge.c and if_axgereg.h (BSD-2-Clause); the code is new. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void *id;
typedef void *SEL;
void *dlopen(const char *path, int mode);
void *dlsym(void *handle, const char *symbol);
int printf(const char *format, ...);
int snprintf(char *s, size_t n, const char *format, ...);
int system(const char *command);
void *popen(const char *command, const char *mode);
int pclose(void *stream);
char *fgets(char *s, int n, void *stream);
int sscanf(const char *s, const char *format, ...);
int memcmp(const void *a, const void *b, size_t n);
int pthread_mutex_lock(void *mutex);
int pthread_mutex_unlock(void *mutex);
int open(const char *path, int flags, ...);
int ioctl(int fd, unsigned long request, ...);
int socket(int domain, int type, int protocol);
long read(int fd, void *buf, size_t n);
long write(int fd, const void *buf, size_t n);
int usleep(unsigned us);
void exit(int status) __attribute__((noreturn));
void *malloc(size_t n);
void *memcpy(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);
int pthread_create(void **thread, const void *attr, void *(*start)(void *), void *arg);
int setvbuf(void *stream, char *buf, int mode, size_t size);
void *dispatch_semaphore_create(long value);
long semaphore_wait(void *semaphore, uint64_t timeout) __asm__("_dispatch_semaphore_wait");
long semaphore_signal(void *semaphore) __asm__("_dispatch_semaphore_signal");
uint64_t dispatch_time(uint64_t when, int64_t delta);
extern void *__stdoutp;

/* Objective-C runtime, IOKit, Foundation */
static id (*get_class)(const char *);
static SEL (*get_selector)(const char *);
static void *msg_send;
static void *(*pool_push)(void);
static void (*pool_pop)(void *);
static void *(*service_matching)(const char *);
static int (*get_matching_services)(uint32_t port, void *matching, uint32_t *iterator);
static uint32_t (*iterator_next)(uint32_t iterator);
static int (*object_release)(uint32_t object);

#define SEND(ret, ...) ((ret(*)(id, SEL, ##__VA_ARGS__))msg_send)

struct device_request { /* USB 2.0, table 9-2 */
    uint8_t type, request;
    uint16_t value, index, length;
};

enum { VENDOR = 0x0b95, PRODUCT = 0x1790, EP_IN = 0x82, EP_OUT = 0x03, SS_PACKET = 1024 };
enum { MAC = 1, PHY = 2, PHY_ADDR = 3 }; /* vendor requests */
enum {
    USB_LINK = 0x02, RX_CTL = 0x0b, NODE_ID = 0x10, MEDIUM = 0x22, MONITOR = 0x24, PHY_POWER = 0x26,
    RX_BULK = 0x2e, CLOCK = 0x33, RX_CSUM = 0x34, TX_CSUM = 0x35, PAUSE_HIGH = 0x54, PAUSE_LOW = 0x55,
};
enum { PHY_STATUS = 0x11 }; /* speed bits 15:14, full duplex 13, link 10 */
enum { RX_BUF = 64 * 1024, RX_BUFS = 64, TX_BUFS = 128, BPF_BUF = 512 * 1024, FRAME_MAX = 1522 };

static id device, pipe_in, pipe_out;
static int bpf;
static volatile bool link_up;
static volatile unsigned long rx_frames, rx_errors, tx_frames;
static volatile unsigned long probes_sent, probes_answered; /* ARP requests for the gateway */
static uint8_t gateway[4]; /* 0.0.0.0: unknown */
static uint8_t mac[6];
static void *tx_free;

static void die(const char *what) {
    printf("usb_ethernet: %s failed\n", what);
    exit(1);
}

static void *need(void *p, const char *what) {
    if (!p) die(what);
    return p;
}

static SEL sel(const char *name) {
    return get_selector(name);
}

static void load(void) {
    void *objc = need(dlopen("/usr/lib/libobjc.A.dylib", 1), "libobjc");
    void *iokit = need(dlopen("/System/Library/Frameworks/IOKit.framework/IOKit", 1), "IOKit");
    need(dlopen("/System/Library/Frameworks/Foundation.framework/Foundation", 1), "Foundation");
    need(dlopen("/System/Library/Frameworks/IOUSBHost.framework/IOUSBHost", 1), "IOUSBHost");
    get_class = need(dlsym(objc, "objc_getClass"), "objc_getClass");
    get_selector = need(dlsym(objc, "sel_registerName"), "sel_registerName");
    msg_send = need(dlsym(objc, "objc_msgSend"), "objc_msgSend");
    pool_push = need(dlsym(objc, "objc_autoreleasePoolPush"), "objc_autoreleasePoolPush");
    pool_pop = need(dlsym(objc, "objc_autoreleasePoolPop"), "objc_autoreleasePoolPop");
    service_matching = need(dlsym(iokit, "IOServiceMatching"), "IOServiceMatching");
    get_matching_services = need(dlsym(iokit, "IOServiceGetMatchingServices"), "IOServiceGetMatchingServices");
    iterator_next = need(dlsym(iokit, "IOIteratorNext"), "IOIteratorNext");
    object_release = need(dlsym(iokit, "IOObjectRelease"), "IOObjectRelease");
}

static id number(int v) {
    return SEND(id, int)(get_class("NSNumber"), sel("numberWithInt:"), v);
}

static id string(const char *s) {
    return SEND(id, const char *)(get_class("NSString"), sel("stringWithUTF8String:"), s);
}

/* The adapter's device or its only interface, or 0. A CFDictionary is an NSDictionary. */
static uint32_t find_service(const char *class_name, bool interface) {
    id match = service_matching(class_name);
    SEL set = sel("setObject:forKey:");
    SEND(void, id, id)(match, set, number(VENDOR), string("idVendor"));
    SEND(void, id, id)(match, set, number(PRODUCT), string("idProduct"));
    if (interface) { /* USB matching accepts only certain sets of keys */
        SEND(void, id, id)(match, set, number(1), string("bConfigurationValue"));
        SEND(void, id, id)(match, set, number(0), string("bInterfaceNumber"));
    }
    uint32_t iterator = 0, service = 0;
    if (get_matching_services(0, match, &iterator) == 0) service = iterator_next(iterator);
    if (iterator) object_release(iterator);
    return service;
}

static void print_error(const char *what, id error) {
    id text = error ? SEND(id)(error, sel("description")) : NULL;
    printf("usb_ethernet: %s: %s\n", what, text ? SEND(const char *)(text, sel("UTF8String")) : "no error given");
}

static id open_service(const char *class_name, uint32_t service) {
    id error = NULL;
    id object = SEND(id)(get_class(class_name), sel("alloc"));
    object = SEND(id, uint32_t, unsigned long, id, id *, id)(
        object, sel("initWithIOService:options:queue:error:interestHandler:"), service, 0, NULL, &error, NULL);
    if (!object) {
        print_error(class_name, error);
        exit(1);
    }
    return object;
}

static bool control(bool in, uint8_t request, uint16_t value, uint16_t index, void *buf, uint16_t n) {
    void *pool = pool_push();
    id data = SEND(id, const void *, unsigned long)(get_class("NSMutableData"), sel("dataWithBytes:length:"), buf, n);
    struct device_request r = {in ? 0xc0 : 0x40, request, value, index, n};
    id error = NULL;
    unsigned long done = 0;
    bool ok = SEND(bool, struct device_request, id, unsigned long *, double, id *)(
        device, sel("sendDeviceRequest:data:bytesTransferred:completionTimeout:error:"), r, data, &done, 5.0, &error);
    if (ok && in) memcpy(buf, SEND(const void *)(data, sel("bytes")), n);
    if (!ok) print_error("control request", error);
    pool_pop(pool);
    return ok;
}

/* The chip can stop answering until it is reset. The reset also ends our access to it; launchd starts us again. */
static void reset_device(void) {
    id error = NULL;
    bool ok = SEND(bool, id *)(device, sel("resetWithError:"), &error);
    if (!ok) print_error("reset", error);
    printf("usb_ethernet: adapter stopped answering; reset %s\n", ok ? "done" : "failed");
    exit(1);
}

static void mac_write(uint16_t reg, uint32_t value, uint16_t n) {
    if (!control(false, MAC, reg, n, &value, n)) reset_device();
}

static uint16_t phy_read(uint16_t reg) {
    uint16_t v = 0;
    if (!control(true, PHY, PHY_ADDR, reg, &v, 2)) reset_device();
    return v;
}

static void phy_write(uint16_t reg, uint16_t value) {
    if (!control(false, PHY, PHY_ADDR, reg, &value, 2)) reset_device();
}

static uint32_t le32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* An ARP reply to us from the gateway */
static bool is_answer(const uint8_t *f, uint32_t len) {
    static const uint8_t reply[10] = {0x08, 0x06, 0, 1, 0x08, 0, 6, 4, 0, 2};
    return len >= 42 && !memcmp(f, mac, 6) && !memcmp(f + 12, reply, 10) && !memcmp(f + 28, gateway, 4);
}

/* A transfer is frames, each padded to 8 bytes, then one 32-bit header per frame, then a trailer: frame count (low
 * half) and the headers' offset (high half). */
static void receive(const uint8_t *buf, uint32_t n) {
    if (n < 4) return;
    uint32_t trailer = le32(buf + n - 4), count = trailer & 0xffff, header = trailer >> 16, end = header, pos = 0;
    for (; count > 0 && header + 4 <= n; count--, header += 4) {
        uint32_t h = le32(buf + header), len = h >> 16 & 0x1fff;
        if (len == 0) continue;
        if (pos + len > end) break;
        if ((h & 0xa0000000u) == 0 && len >= 14 && len <= FRAME_MAX && write(bpf, buf + pos, len) == (long)len) {
            rx_frames++;
            if (is_answer(buf + pos, len)) probes_answered++;
        } else {
            rx_errors++;
        }
        pos += (len + 7) & ~7u;
    }
}

/* Asynchronous, with many buffers queued: with 8, USB 3 stopped working during a long transfer (m7-ssh1). The
 * library calls the handlers one at a time, in order. */
static void queue_receive(id data) {
    id error = NULL;
    bool ok = SEND(bool, id, double, id *, void (^)(int, unsigned long))(
        pipe_in, sel("enqueueIORequestWithData:completionTimeout:error:completionHandler:"), data, 0.0, &error,
        ^(int status, unsigned long done) {
          if (status == 0) {
              receive(SEND(const uint8_t *)(data, sel("bytes")), (uint32_t)done);
          } else {
              printf("usb_ethernet: receive: status %#x\n", status);
              exit(1); /* unplugged or stalled; launchd starts us again */
          }
          queue_receive(data);
        });
    if (!ok) {
        print_error("queue receive", error);
        exit(1);
    }
}

/* Several sends are queued at once: completions may arrive only once a millisecond (usb_altra.cpp). */
static void transmit_locked(const uint8_t *frame, uint32_t len) {
    static id slots[TX_BUFS];
    static unsigned next;
    if (!link_up || len > FRAME_MAX) return;
    /* Sends complete in order, so the next slot is free. A completion that never comes (m14-580-11) would stop
     * sending for good while receiving goes on: give up after 2 s and let launchd start us again. */
    if (semaphore_wait(tx_free, dispatch_time(0, 2000000000LL))) {
        printf("usb_ethernet: transmit: no completion for 2 s (sent %lu), restarting\n", tx_frames);
        exit(1);
    }
    id data = slots[next];
    if (!data) /* IOUSBHost does not copy, so each slot keeps its buffer */
        data = slots[next] = need(SEND(id, unsigned long)(SEND(id)(get_class("NSMutableData"), sel("alloc")),
                                                           sel("initWithLength:"), 8 + FRAME_MAX), "buffer");
    next = (next + 1) % TX_BUFS;
    uint32_t padded = len < 60 ? 60 : len, total = padded + 8;
    SEND(void, unsigned long)(data, sel("setLength:"), total);
    uint8_t *buf = SEND(uint8_t *)(data, sel("mutableBytes"));
    memset(buf, 0, 68);
    memcpy(buf + 8, frame, len);
    memcpy(buf, &padded, 4);
    uint32_t flags = total % SS_PACKET == 0 ? 0x80008000u : 0; /* the chip adds a byte to end the transfer */
    memcpy(buf + 4, &flags, 4);
    void *pool = pool_push();
    id error = NULL;
    bool ok = SEND(bool, id, double, id *, void (^)(int, unsigned long))(
        pipe_out, sel("enqueueIORequestWithData:completionTimeout:error:completionHandler:"), data, 0.0, &error,
        ^(int status, unsigned long done) {
          (void)done;
          if (status != 0) {
              printf("usb_ethernet: transmit: status %#x\n", status);
              exit(1); /* launchd starts us again */
          }
          tx_frames++;
          semaphore_signal(tx_free);
        });
    if (!ok) {
        print_error("queue transmit", error);
        exit(1);
    }
    pool_pop(pool);
}

/* macOS's frames and our own probes come from two threads */
static void transmit(const uint8_t *frame, uint32_t len) {
    static uint64_t mutex[8] = {0x32aaaba7}; /* PTHREAD_MUTEX_INITIALIZER */
    pthread_mutex_lock(mutex);
    transmit_locked(frame, len);
    pthread_mutex_unlock(mutex);
}

struct bpf_header {
    uint32_t seconds, microseconds, captured, length;
    uint16_t header_length;
};

static void *transmit_loop(void *unused) {
    (void)unused;
    uint8_t *buf = need(malloc(BPF_BUF), "malloc");
    for (;;) {
        long n = read(bpf, buf, BPF_BUF);
        if (n < 0) die("BPF read");
        for (long pos = 0; pos + (long)sizeof(struct bpf_header) <= n;) {
            const struct bpf_header *h = (const void *)(buf + pos);
            transmit(buf + pos + h->header_length, h->captured);
            pos += (h->header_length + h->captured + 3) & ~3u;
        }
    }
}

static void open_bpf(const char *interface) {
    char path[16];
    for (int i = 0; i < 32; i++) {
        snprintf(path, sizeof path, "/dev/bpf%d", i);
        bpf = open(path, 2 /* O_RDWR */);
        if (bpf >= 0) break;
    }
    if (bpf < 0) die("open /dev/bpf");
    unsigned size = BPF_BUF, on = 1, off = 0;
    char request[32] = {0}; /* struct ifreq */
    snprintf(request, 16, "%s", interface);
    if (ioctl(bpf, 0xc0044266, &size) || size != BPF_BUF) die("BIOCSBLEN");
    if (ioctl(bpf, 0x8020426c, request)) die("BIOCSETIF");
    if (ioctl(bpf, 0x80044270, &on)) die("BIOCIMMEDIATE");
    if (ioctl(bpf, 0x80044275, &on)) die("BIOCSHDRCMPLT");
    if (ioctl(bpf, 0x80044277, &off)) die("BIOCSSEESENT"); /* not our own writes */
    if (ioctl(bpf, 0x20004269)) die("BIOCPROMISC");
}

static void update_link(void) {
    static uint16_t last = 0xffff;
    uint16_t status = phy_read(PHY_STATUS) & 0xe400;
    if (status == last) return;
    last = status;
    bool up = (status & 0x0400) != 0, full = (status & 0x2000) != 0, gigabit = (status & 0xc000) == 0x8000,
         fast = (status & 0xc000) == 0x4000;
    printf("usb_ethernet: link %s %s\n", up ? (gigabit ? "1000" : fast ? "100" : "10") : "down", full ? "full duplex" : "");
    link_up = false;
    mac_write(RX_CTL, 0, 2);
    if (!up) return;
    uint8_t usb = 0;
    control(true, MAC, USB_LINK, 1, &usb, 1);
    static const uint8_t gigabit_ss[5] = {7, 0x4f, 0x00, 0x12, 0xff}, gigabit_hs[5] = {7, 0x20, 0x03, 0x16, 0xff},
                         fast_any[5] = {7, 0xae, 0x07, 0x18, 0xff}, slow[5] = {7, 0xcc, 0x4c, 0x18, 0x08};
    const uint8_t *queue = gigabit && (usb & 4) ? gigabit_ss : gigabit && (usb & 2) ? gigabit_hs : fast ? fast_any : slow;
    uint8_t copy[5];
    memcpy(copy, queue, 5);
    control(false, MAC, RX_BULK, 5, copy, 5);
    /* receive on, pause frames both ways when full duplex */
    mac_write(MEDIUM, 0x0100u | (full ? 0x0032u : 0u) | (gigabit ? 0x0009u : fast ? 0x0200u : 0u), 2);
    mac_write(RX_CTL, 0x018a, 2); /* start, drop bad CRCs, broadcast, all multicast */
    link_up = true;
}

/* feth0's own address and gateway: with a second network port, the default route may be the other one's. */
static bool addresses(int sock, uint8_t *own) {
    char request[32] = "feth0", line[32] = ""; /* struct ifreq */
    if (ioctl(sock, 0xc0206921 /* SIOCGIFADDR */, request)) return false;
    memcpy(own, request + 20, 4);
    if (gateway[0]) return true;
    void *p = popen("ipconfig getoption feth0 router", "r");
    if (!p) return false;
    unsigned g[4] = {0};
    bool ok = fgets(line, sizeof line, p) && sscanf(line, "%u.%u.%u.%u", &g[0], &g[1], &g[2], &g[3]) == 4;
    pclose(p);
    if (!ok) return false;
    for (int i = 0; i < 4; i++)
        gateway[i] = (uint8_t)g[i];
    return gateway[0] != 0;
}

/* The adapter can also stall with sends completing and frames still coming in, while nothing it sends gets out
 * (m15-8). So ask the gateway for its address every 10 s. Counting any frame to us as an answer isn't enough: a host
 * that keeps trying to reach us sends those too. */
static void check_answers(int sock) {
    static unsigned long answered;
    static int age, silent;
    static bool ever, asked;
    if (!link_up || ++age % 10) return;
    if (probes_answered != answered) {
        answered = probes_answered;
        ever = true;
        silent = 0;
    } else if (asked) {
        silent++;
    }
    asked = false;
    if (silent == 3) memset(gateway, 0, 4); /* it may have changed */
    /* a gateway that never answered may not answer anyone: reset for it only every 10 minutes */
    if (silent >= (ever ? 6 : 60)) {
        uint16_t medium = 0, rx = 0, power = 0;
        uint8_t usb = 0, clock = 0, monitor = 0;
        control(true, MAC, MEDIUM, 2, &medium, 2);
        control(true, MAC, RX_CTL, 2, &rx, 2);
        control(true, MAC, PHY_POWER, 2, &power, 2);
        control(true, MAC, USB_LINK, 1, &usb, 1);
        control(true, MAC, CLOCK, 1, &clock, 1);
        control(true, MAC, MONITOR, 1, &monitor, 1);
        printf("usb_ethernet: no answers: received %lu, sent %lu; %lu of %lu probes answered; medium %#x rx %#x power %#x "
               "usb %#x clock %#x monitor %#x phy %#x %#x %#x %#x %#x\n", rx_frames, tx_frames, probes_answered, probes_sent,
               medium, rx, power, usb, clock, monitor, phy_read(0), phy_read(1), phy_read(4), phy_read(5), phy_read(PHY_STATUS));
        reset_device();
    }
    uint8_t own[4], frame[42] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 0x08, 0x06, 0, 1, 0x08, 0, 6, 4, 0, 1};
    if (!addresses(sock, own)) return;
    memcpy(frame + 6, mac, 6);
    memcpy(frame + 22, mac, 6);
    memcpy(frame + 28, own, 4);
    memcpy(frame + 38, gateway, 4);
    transmit(frame, sizeof frame);
    probes_sent++;
    asked = true;
}

/* macOS takes feth0's address away, or the interface down, when its network services change: feth0 isn't one. */
static bool interface_ready(int sock) {
    char request[32] = "feth0"; /* struct ifreq */
    if (ioctl(sock, 0xc0206911 /* SIOCGIFFLAGS */, request) || !(request[16] & 1 /* IFF_UP */)) return false;
    return ioctl(sock, 0xc0206921 /* SIOCGIFADDR */, request) == 0;
}

int main(void) {
    setvbuf(__stdoutp, NULL, 1 /* _IOLBF */, 1024);
    load();
    void *pool = pool_push();
    uint32_t service = find_service("IOUSBHostDevice", false);
    if (!service) die("finding the adapter");
    device = open_service("IOUSBHostDevice", service);
    id error = NULL;
    if (!SEND(bool, unsigned long, id *)(device, sel("configureWithValue:error:"), 1, &error)) {
        print_error("configure", error);
        return 1;
    }
    for (int i = 0; i < 50 && !(service = find_service("IOUSBHostInterface", true)); i++)
        usleep(100000);
    if (!service) die("finding the adapter's interface");
    id interface = open_service("IOUSBHostInterface", service);
    pipe_in = SEND(id, unsigned long, id *)(interface, sel("copyPipeWithAddress:error:"), EP_IN, &error);
    pipe_out = SEND(id, unsigned long, id *)(interface, sel("copyPipeWithAddress:error:"), EP_OUT, &error);
    if (!pipe_in || !pipe_out) {
        print_error("pipes", error);
        return 1;
    }

    mac_write(RX_CTL, 0, 2);
    mac_write(PHY_POWER, 0, 2);
    usleep(50000);
    mac_write(PHY_POWER, 0x20, 2); /* PHY out of reset */
    usleep(250000);
    mac_write(CLOCK, 3, 1);
    usleep(100000);
    if (!control(true, MAC, NODE_ID, 6, mac, 6)) reset_device();
    mac_write(PAUSE_LOW, 0x34, 1);
    mac_write(PAUSE_HIGH, 0x52, 1);
    mac_write(RX_CSUM, 0, 1);
    mac_write(TX_CSUM, 0, 1);
    mac_write(MONITOR, 0, 1);
    if (!control(false, MAC, NODE_ID, 6, mac, 6)) reset_device(); /* also the receive filter's address */
    phy_write(0, 0x1200); /* BMCR: negotiate, starting now */

    /* configd keeps the MAC address an interface was created with and puts it in DHCP requests, so restart it. */
    char command[512];
    snprintf(command, sizeof command,
             "ifconfig feth0 >/dev/null 2>&1 || { ifconfig feth0 create; ifconfig feth1 create; ifconfig feth0 peer feth1; "
             "ifconfig feth0 ether %02x:%02x:%02x:%02x:%02x:%02x; launchctl kickstart -k system/com.apple.configd; sleep 5; }; "
             "ifconfig feth1 up && ifconfig feth0 up",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    if (system(command) != 0) die("setting up feth0");
    open_bpf("feth1");
    printf("usb_ethernet: AX88179 %02x:%02x:%02x:%02x:%02x:%02x on feth0\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    tx_free = need(dispatch_semaphore_create(TX_BUFS), "semaphore");
    void *thread;
    if (pthread_create(&thread, NULL, transmit_loop, NULL)) die("pthread_create");
    for (int i = 0; i < RX_BUFS; i++)
        queue_receive(SEND(id, unsigned long)(SEND(id)(get_class("NSMutableData"), sel("alloc")), sel("initWithLength:"), RX_BUF));
    pool_pop(pool);
    int sock = socket(2 /* AF_INET */, 2 /* SOCK_DGRAM */, 0);
    bool had_link = false;
    int waited = 0;
    for (unsigned i = 0;; i++) {
        pool = pool_push();
        update_link();
        waited = interface_ready(sock) ? 0 : waited + 1; /* give DHCP time to finish */
        if (link_up && (!had_link || waited >= 15)) {
            system("ifconfig feth0 up; ipconfig set feth0 DHCP");
            waited = 0;
        }
        had_link = link_up;
        check_answers(sock);
        if (i % 600 == 10)
            printf("usb_ethernet: received %lu (%lu errors), sent %lu; %lu of %lu probes answered\n", rx_frames, rx_errors, tx_frames,
                   probes_answered, probes_sent);
        pool_pop(pool);
        usleep(1000000);
    }
}
