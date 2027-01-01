/* Dialogue voices for Trails in the Sky FC (PSP). Lines are recognised through a table; the game scripts are
 * not changed. */
typedef unsigned int u32;
typedef unsigned short u16;
typedef long long s64;
typedef short s16;
typedef unsigned char u8;
extern int k_AllocPart(int part, const char* n, int type, u32 size, void* addr);
extern void* k_BlockAddr(int id);
extern u32 k_TotalFree(void);
extern int k_CreateThread(const char* n, void* f, int prio, int stack, u32 attr, void* opt);
extern int k_StartThread(int id, int len, void* arg);
extern int k_CreateSema(const char* n, u32 attr, int init, int max, void* opt);
extern int k_SignalSema(int id, int n);
extern int k_WaitSema(int id, int n, u32* timeout);
extern int k_Open(const char* p, int fl, int mode);
extern int k_Read(int fd, void* b, u32 n);
extern int k_Write(int fd, const void* b, u32 n);
extern int k_Close(int fd);
extern s64 k_Lseek(int fd, s64 off, int wh);
extern int k_AtSet(void* b, u32 n);
extern int k_AtDec(int id, void* out, int* n, int* end, int* rem);
extern int k_AtRel(int id);
extern int k_ChReserve(int ch, int n, int fmt);
extern int k_Out(int ch, int l, int r, void* b);
#define FRAME 1024
#ifndef BUFSZ
#define BUFSZ (512 * 1024) /* the longest voice; the tool has the same limit */
#endif
#define SPARE (2 * 1024 * 1024)
#define END_PAGE 0xFFFF
#define CONTINUED 0xFFFE
/* voice.pak: header of 8 u32: magic, voices, lines, items, index bytes, version, 0, 0; then at 2048
   lines[] {u32 key, u32 pos} sorted by key; voices[count + 1] {u32 sector, u32 size}; items u16[] */
typedef struct {
    u32 key, pos;
} Line;
typedef struct {
    u32 sector, size;
} Voice;
__attribute__((section(".data"))) char pak_path[64] = "disc0:/PSP_GAME/USRDIR/voice.pak";
static volatile int state; /* 0 not started, 1 thread created, 2 table loaded, -1 disabled */
static volatile int generation, wanted;
volatile int voice_playing, voice_mute;
static const u16* volatile queue; /* voices of the page to play */
static int sema, channel, fd = -1;
static u8* buf;
static Line* lines;
static Voice* voices;
static u16* items;
static u32 nf, nv, ni;
static s16 pcm[2][FRAME * 2] __attribute__((aligned(64)));
static volatile u32 key;
static volatile int fresh, page;
static void* volatile window;
static const u16* volatile current;

#ifdef LOG
static int put_text(char* d, int p, const char* s) {
    while (*s) d[p++] = *s++;
    return p;
}
static int put_number(char* d, int p, u32 v) {
    char t[12];
    int n = 0;
    do {
        t[n++] = '0' + v % 10;
        v /= 10;
    } while (v);
    while (n) d[p++] = t[--n];
    return p;
}
static int log_lines;
static void log_line(const char* s, int v) {
    char l[96];
    int p = 0, f;
    if (log_lines >= 2000) return;
    f = k_Open("ms0:/VOICE_LOG.TXT", 0x0002 | 0x0200 | (log_lines ? 0x0100 : 0x0400), 0777);
    log_lines++;
    if (f < 0) return;
    p = put_text(l, p, s);
    if (v < 0) {
        l[p++] = '-';
        v = -v;
    }
    p = put_number(l, p, v);
    l[p++] = '\r';
    l[p++] = '\n';
    k_Write(f, l, p);
    k_Close(f);
}
#else
#define log_line(a, b) ((void)0)
#endif

static int read_at(u32 off, void* d, u32 n) {
    int t;
    for (t = 0; t < 2; t++) {
        if (fd < 0) fd = k_Open(pak_path, 1, 0);
        if (fd >= 0) {
            if (k_Lseek(fd, off, 0) == off && k_Read(fd, d, n) == (int)n) return 0;
            k_Close(fd);
            fd = -1;
        }
    }
    return -1;
}
static u8* allocate(u32 n) {
    int m = k_AllocPart(2, "voice", 0, n + 64, 0);
    return m < 0 ? 0 : (u8*)(((u32)k_BlockAddr(m) + 63) & ~63u);
}

static const u16* find_line(u32 k) {
    u32 a = 0, b = nf;
    while (a < b) {
        u32 m = (a + b) / 2;
        if (lines[m].key < k)
            a = m + 1;
        else
            b = m;
    }
    return a < nf && lines[a].key == k && lines[a].pos < ni ? items + lines[a].pos : 0;
}
static const u16* find_page(const u16* p, int n) { /* 0 when there is no such page */
    while (n) {
        if (*p == 0) return 0;
        if (*p++ == END_PAGE) n--;
    }
    return *p ? p : 0;
}

static void play(int id, int g) {
    int at, n, end = 0, rem, b = 0, i;
    if ((u32)id > nv || !voices[id].size || voices[id].size > BUFSZ) return;
    if (read_at(voices[id].sector * 2048, buf, voices[id].size)) {
        log_line("read error ", id);
        return;
    }
    if (g != generation) return;
    at = k_AtSet(buf, voices[id].size);
    if (at < 0) {
        log_line("atrac error ", at);
        return;
    }
    log_line("voice ", id);
    while (!end && g == generation) {
        s16* o = pcm[b];
        n = 0;
        if (k_AtDec(at, o, &n, &end, &rem) < 0) break;
        if (n <= 0) continue;
        if (n < FRAME) {
            if (!end) {
                for (i = n * 2 - 1; i >= 0; i--) o[i + (FRAME - n) * 2] = o[i];
                for (i = 0; i < (FRAME - n) * 2; i++) o[i] = 0;
            } else
                for (i = n * 2; i < FRAME * 2; i++) o[i] = 0;
        }
        k_Out(channel, 0x8000, 0x8000, o);
        b ^= 1;
    }
    k_AtRel(at);
}

static void request_page(void) { /* play the current page, or let the previous voice go on */
    const u16* p;
    voice_mute = 0;
    if (!current) return;
    p = find_page(current, page);
    if (!p || *p == END_PAGE) return;
    voice_mute = 1; /* voiced page: no text blip until it ends */
    if (*p == CONTINUED) return;
    generation++;
    queue = p;
    wanted = 1;
    voice_playing = 1;
    k_SignalSema(sema, 1);
}
static int voice_thread(int a, void* b) {
    u32 h[8];
    int ok = 0;
    if (!read_at(0, h, 32) && h[0] == 0x4B50565A && h[5] == 2) {
        u8* t = allocate(h[4]);
        if (t && !read_at(2048, t, h[4])) {
            lines = (Line*)t;
            voices = (Voice*)(lines + h[2]);
            items = (u16*)(voices + h[1] + 1);
            nf = h[2];
            nv = h[1];
            ni = h[3];
            ok = 1;
        }
    }
    if (!ok) {
        log_line("table error ", 0);
        state = -1;
        voice_playing = 0;
        return 0;
    }
    log_line("lines in table ", nf);
    if (key && !fresh && !current) {
        current = find_line(key);
        state = 2;
        request_page();
    } /* line opened while the table was loading */
    state = 2;
    for (;;) {
        int g;
        const u16* p;
        k_WaitSema(sema, 1, 0);
        if (!wanted) continue;
        wanted = 0;
        g = generation;
        p = queue;
        while (p && *p && *p < CONTINUED && g == generation) play(*p++, g);
        if (g == generation) voice_playing = 0;
    }
    return 0;
}
static void start(void) {
    int t;
    u32 available = k_TotalFree();
    state = -1;
    log_line("free memory ", available);
    if (available < BUFSZ + 1024 * 1024 + SPARE) {
        log_line("no additional memory: voices disabled ", 0);
        return;
    }
    buf = allocate(BUFSZ);
    if (!buf) return;
    channel = k_ChReserve(-1, FRAME, 0);
    if (channel < 0) {
        log_line("channel error ", channel);
        return;
    }
    sema = k_CreateSema("voice", 0, 0, 255, 0);
    if (sema < 0) return;
    t = k_CreateThread("voice", voice_thread, 0x11, 0x2000, 0, 0);
    if (t < 0) return;
    state = 1;
    if (k_StartThread(t, 0, 0) < 0) state = -1;
}

static void stop(void) {
    if (voice_playing) {
        generation++;
        wanted = 0;
        voice_playing = 0;
    }
}
/* A line is about to open: text = its text in the script, offset = position of the command in the script. */
void voice_open(const u8* text, u32 offset) {
    u32 h = 0x811C9DC5u;
    int n = 0;
    while (*text && n < 4096) {
        h = (h ^ *text) * 0x01000193u;
        if (*text == 7) {
            text++;
            h = (h ^ *text) * 0x01000193u;
            n++;
        }
        text++;
        n++;
    }
    h = (h ^ (offset & 255)) * 0x01000193u;
    h = (h ^ ((offset >> 8) & 255)) * 0x01000193u;
    if (!state) start();
    key = h;
    page = 0;
    current = 0;
    fresh = 1;
}
/* The window drew something: the first time after opening starts page 0. */
void voice_draw(void* w) {
    if (!fresh || state < 0) return;
    window = w;
    stop();
    fresh = 0;
    voice_mute = 0;
    if (state == 2) {
        current = find_line(key);
        request_page();
    }
}
/* The window cleared its text: next page. */
void voice_clear(void* w) {
    if (state < 0 || fresh || w != window) return;
    page++;
    if (state == 2) request_page();
}
/* The player pressed advance. */
void voice_advance(void) {
    const u16* p;
    if (state < 0 || !voice_playing) return;
    p = current ? find_page(current, page + 1) : 0;
    if (p && *p == CONTINUED) return; /* the same voice covers the next page */
    stop();
}
