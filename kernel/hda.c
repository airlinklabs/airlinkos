/* Airlink OS - Intel High Definition Audio driver, written from scratch.
 * Finds the HDA controller on PCI, enumerates the codec widgets, sets up an output stream and
 * plays PCM through the DAC. Volume uses the DAC output amplifier. */
#include "kernel.h"
#include "audio.h"

#define HDA_VENDOR 0x8086
#define HDA_CLASS 0x04
#define HDA_SUBCLASS 0x03

/* controller registers */
#define R_GCAP       0x00
#define R_GCTL       0x08
#define R_STATESTS   0x0E
#define R_INTCTL     0x20
#define R_ICW        0x60   /* immediate command write */
#define R_IRR        0x64   /* immediate response */
#define R_ICS        0x68   /* immediate command status: bit0 busy, bit1 response valid */
#define R_SD_BASE    0x80
#define SD_STRIDE    0x20

/* stream descriptor registers */
#define SD_CTL       0x00
#define SD_STS       0x03
#define SD_LPIB      0x04
#define SD_CBL       0x08
#define SD_LVI       0x0C
#define SD_FORMAT    0x12
#define SD_BDLPL     0x18
#define SD_BDLPU     0x1C

/* codec verbs */
#define V_GET_PARAM      0xF00
#define V_SET_STREAM_FMT 0x200
#define V_SET_STREAM_ID  0x706
#define V_SET_PIN_CTL    0x707
#define V_SET_EAPD       0x70C
#define V_SET_AMP        0x300
#define V_GET_CONN       0xF02
#define V_SET_CONN_SEL   0x701
#define V_GET_CONFIG     0xF1C

#define P_NODE_COUNT  0x04
#define P_FGROUP_TYPE 0x05
#define P_WIDGET_CAPS 0x09
#define P_PIN_CAPS    0x0C
#define P_OUT_AMP     0x12

int audio_has_card = 0;
int audio_has_ctl = 0;
int audio_muted = 0;
char audio_card_name[80] = "No audio device";
char audio_ctl_name[40] = "";

static volatile uint8_t *hda = NULL;
static int codec_addr = 0;
static int afg_nid = 0, dac_nid = 0, pin_nid = 0, out_amp_steps = 0;
static int hda_stream_tag = 1;
static int cur_volume = 80;

static inline uint8_t  rd8 (uint32_t r) { return *(volatile uint8_t  *)(hda + r); }
static inline uint16_t rd16(uint32_t r) { return *(volatile uint16_t *)(hda + r); }
static inline uint32_t rd32(uint32_t r) { return *(volatile uint32_t *)(hda + r); }
static inline void wr8 (uint32_t r, uint8_t  v) { *(volatile uint8_t  *)(hda + r) = v; }
static inline void wr16(uint32_t r, uint16_t v) { *(volatile uint16_t *)(hda + r) = v; }
static inline void wr32(uint32_t r, uint32_t v) { *(volatile uint32_t *)(hda + r) = v; }

static int hda_wait(uint32_t reg, uint32_t mask, uint32_t val, int tries) {
    for (int i = 0; i < tries; i++) {
        if ((rd32(reg) & mask) == val) return 0;
        for (volatile int k = 0; k < 200; k++) {}
    }
    return -1;
}

/* write a codec command, return the 32-bit response (or -1) */
static int codec_cmd(int nid, uint32_t verb, uint32_t payload) {
    uint32_t v = ((uint32_t)codec_addr << 28) | ((uint32_t)(nid & 0xFF) << 20) | ((verb & 0xFFF) << 8) | (payload & 0xFF);
    if (hda_wait(R_ICS, 1, 0, 2000) < 0) return -1;
    wr16(R_ICS, 2); /* clear old response-valid flag (write 1 to clear) */
    wr32(R_ICW, v);
    wr16(R_ICS, 1); /* start command (ICB) */
    int ok = 0;
    for (int i = 0; i < 20000; i++) {
        if (rd16(R_ICS) & 2) { ok = 1; break; }
    }
    if (!ok) return -1;
    uint32_t r = rd32(R_IRR);
    wr16(R_ICS, 2); /* clear response-valid */
    return (int)r;
}

/* PCM scratch buffers: aligned static memory (identity mapped, physical == virtual) */
static uint8_t bdl[128] __attribute__((aligned(128)));
static int16_t pcm_buf[2 * 48000] __attribute__((aligned(4096)));

static void hda_apply_volume(void);

int hda_init(void) {
    PciDev devs[64];
    int n = kpci_scan(devs, 64);
    PciDev *hdev = NULL;
    for (int i = 0; i < n; i++) {
        if (devs[i].vendor == HDA_VENDOR && devs[i].class == HDA_CLASS && devs[i].subclass == HDA_SUBCLASS) { hdev = &devs[i]; break; }
    }
    if (!hdev) return -1;
    kpci_enable_bus_master(hdev);
    uint64_t bar = kpci_bar_addr(hdev, 0, NULL);
    if (!bar) return -1;
    hda = (volatile uint8_t *)bar;
    audio_has_card = 1;
    snprintf(audio_card_name, sizeof(audio_card_name), "Intel HDA %04x:%04x", hdev->vendor, hdev->device);

    if (rd16(R_GCAP) == 0xFFFF || rd16(R_GCAP) == 0) return -1;
    /* bring controller out of reset */
    wr32(R_GCTL, 0);
    for (volatile int i = 0; i < 100000; i++) {}
    wr32(R_GCTL, 1);
    if (hda_wait(R_GCTL, 1, 1, 1000) < 0) return -1;
    wr32(R_INTCTL, 0);
    /* find a codec */
    uint16_t st = 0;
    for (int i = 0; i < 200000; i++) {
        st = rd16(R_STATESTS);
        if (st) break;
        for (volatile int k = 0; k < 50; k++) {}
    }
    if (!st) return -1;
    for (int i = 0; i < 15; i++) if (st & (1 << i)) { codec_addr = i; break; }

    /* Scan node IDs directly: find a DAC (widget type 0) and the best output pin (type 4). */
    dac_nid = 0; pin_nid = 0;
    int best_pin_score = -1;
    for (int nid = 1; nid <= 40; nid++) {
        int caps = codec_cmd(nid, V_GET_PARAM, P_WIDGET_CAPS);
        if (caps < 0) continue;
        int type = (caps >> 20) & 0xF;
        if (type == 0 && caps != 0 && !dac_nid) { /* audio output converter (DAC) */
            dac_nid = nid;
            int amp = codec_cmd(nid, V_GET_PARAM, P_OUT_AMP);
            out_amp_steps = (amp > 0) ? (amp & 0x7F) : 0;
        } else if (type == 4) { /* pin complex */
            int pc = codec_cmd(nid, V_GET_PARAM, P_PIN_CAPS);
            if (pc < 0 || !(pc & 0x10)) continue; /* not output capable */
            int cfg = codec_cmd(nid, V_GET_CONFIG, 0);
            int dev = (cfg >> 20) & 0xF;
            int score = 1;
            if (dev == 0) score = 4;       /* line out */
            else if (dev == 1) score = 3;  /* speaker */
            else if (dev == 2) score = 2;  /* headphone */
            else if (dev == 3) score = 0;  /* HDMI */
            if (score > best_pin_score) { best_pin_score = score; pin_nid = nid; }
        }
    }
    if (!dac_nid || !pin_nid) return -1;
    snprintf(audio_ctl_name, sizeof(audio_ctl_name), "Master (DAC %d, pin %d)", dac_nid, pin_nid);
    audio_has_ctl = 1;
    cur_volume = 80;
    hda_apply_volume();
    return 0;
}

static void set_dac_amp(int gain, int mute) {
    if (!audio_has_ctl) return;
    uint32_t payload = 0x2000u | (uint32_t)(gain & 0x7F); /* bit 15? output amp is bit 15 (0x8000) */
    payload = 0x8000u | (uint32_t)(gain & 0x7F);
    if (mute) payload |= 0x80; /* mute flag */
    codec_cmd(dac_nid, V_SET_AMP, payload);
}
static void hda_apply_volume(void) {
    if (!audio_has_ctl) return;
    int pct = cur_volume;
    if (pct < 0) pct = 0; if (pct > 100) pct = 100;
    /* gain 0 = loudest, 0x7F = mute; use ~48 steps for the slider range */
    int gain = ((100 - pct) * 0x40) / 100;
    if (gain > 0x7F) gain = 0x7F;
    if (pct == 0) set_dac_amp(0x7F, 1);
    else set_dac_amp(gain, audio_muted);
}

int audio_init(void) {
    if (!audio_has_card) return hda_init();
    return audio_has_ctl ? 0 : -1;
}
int audio_volume_get(void) { return audio_has_ctl ? cur_volume : -1; }
int audio_volume_set(int pct) {
    if (!audio_has_ctl) return -1;
    if (pct < 0) pct = 0; if (pct > 100) pct = 100;
    cur_volume = pct;
    audio_muted = (pct == 0);
    hda_apply_volume();
    return 0;
}
int audio_mute_set(int muted) {
    if (!audio_has_ctl) return -1;
    audio_muted = muted ? 1 : 0;
    hda_apply_volume();
    return 0;
}

int hda_play_tone(void) {
    if (!audio_has_ctl || !hda) return -1;
    uint32_t sd = R_SD_BASE; /* output stream 1 */
    /* reset stream */
    wr32(sd + SD_CTL, 0);
    wr8(sd + SD_STS, 0x1C);
    wr32(sd + SD_CTL, 1); /* stream reset */
    for (volatile int i = 0; i < 10000; i++) {}
    wr32(sd + SD_CTL, 0);
    for (volatile int i = 0; i < 10000; i++) {}

    /* generate two-tone chime: 880 Hz then 1318.5 Hz, 48 kHz stereo 16-bit */
    const int rate = 48000;
    int total = (int)(rate * 0.55);
    for (int i = 0; i < total; i++) {
        float t = (float)i / rate;
        float v;
        if (t < 0.20f) {
            float lt = t, env = powf(sinf(3.14159265f * lt / 0.20f), 0.7f) * expf(-lt * 3.0f);
            v = (sinf(6.2831853f * 880.0f * t) * 0.55f + sinf(6.2831853f * 1760.0f * t) * 0.12f) * env;
        } else {
            float lt = t - 0.20f, env = powf(sinf(3.14159265f * lt / 0.35f), 0.7f) * expf(-lt * 2.6f);
            v = (sinf(6.2831853f * 1318.51f * t) * 0.55f + sinf(6.2831853f * 2637.02f * t) * 0.10f) * env;
        }
        int16_t s = (int16_t)(v * 14000.0f);
        pcm_buf[i * 2] = s; pcm_buf[i * 2 + 1] = s;
    }
    uint32_t bytes = (uint32_t)total * 4;
    /* BDL: one entry */
    uint64_t addr = (uint64_t)(uint32_t)(uintptr_t)pcm_buf;
    wr32((uint32_t)((uintptr_t)bdl - (uintptr_t)hda) + 0, (uint32_t)addr);
    {
        uint32_t *e = (uint32_t *)bdl;
        e[0] = (uint32_t)(addr & 0xFFFFFFFFu);
        e[1] = (uint32_t)(addr >> 32);
        e[2] = bytes;
        e[3] = 0x80000000u; /* IOC */
    }
    wr32(sd + SD_CBL, bytes);
    wr16(sd + SD_LVI, 0);
    wr32(sd + SD_FORMAT, 0x0011); /* 48 kHz, 16-bit, 2 channels */
    uint64_t bdl_addr = (uint64_t)(uintptr_t)bdl;
    wr32(sd + SD_BDLPL, (uint32_t)bdl_addr);
    wr32(sd + SD_BDLPU, (uint32_t)(bdl_addr >> 32));

    /* route stream 1 to the DAC and turn the pin on */
    codec_cmd(dac_nid, V_SET_STREAM_ID, (uint32_t)((hda_stream_tag - 1) << 4) | (uint32_t)hda_stream_tag);
    codec_cmd(pin_nid, V_SET_PIN_CTL, 0x40); /* output enable */
    codec_cmd(pin_nid, V_SET_EAPD, 0x02);    /* EAPD on */
    int conns = codec_cmd(pin_nid, V_GET_CONN, 0);
    (void)conns;
    codec_cmd(pin_nid, V_SET_CONN_SEL, 0);

    /* go */
    wr32(sd + SD_CTL, ((uint32_t)hda_stream_tag << 20) | 0x2);
    uint32_t wait_ms = (uint32_t)((uint64_t)bytes * 1000 / (rate * 4)) + 120;
    ktime_sleep_ms(wait_ms);
    wr32(sd + SD_CTL, ((uint32_t)hda_stream_tag << 20));
    wr32(sd + SD_CTL, 0);
    wr32(sd + SD_CTL, 1);
    for (volatile int i = 0; i < 10000; i++) {}
    wr32(sd + SD_CTL, 0);
    return 0;
}

int audio_play_chime(void) { return hda_play_tone(); }
