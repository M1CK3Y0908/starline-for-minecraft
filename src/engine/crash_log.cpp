// Crash diagnostics: a vectored exception handler that writes the faulting address, the module it
// belongs to (base + RVA) and a few stack return addresses to %TEMP%\starline.log. The DLL has no
// CRT and links only a small import set, so everything here is hand-rolled (no printf).
#include "starline/win32.h"

extern "C" void starline_log_write(const char *line);
extern "C" void *WINAPI AddVectoredExceptionHandler(unsigned long first, void *handler);

namespace {

struct ExceptionRecord {
    unsigned long code;
    unsigned long flags;
    ExceptionRecord *next;
    void *address;
    unsigned long num_params;
    unsigned long long info[15];
};
struct ExceptionPointers {
    ExceptionRecord *record;
    void *context;
};

static unsigned long long g_installed;

static void append_hex(char *out, int &n, unsigned long long v) {
    static const char digits[] = "0123456789abcdef";
    char tmp[20];
    int t = 0;
    do { tmp[t++] = digits[v & 15]; v >>= 4; } while (v && t < 16);
    for (int i = t - 1; i >= 0; i--) out[n++] = tmp[i];
}
static void append_str(char *out, int &n, const char *s) {
    while (*s && n < 240) out[n++] = *s++;
}

// Find the loaded module that contains `addr`: writes its base and a lowercase leaf name.
static void find_module(void *addr, unsigned long long &base, char *name, int name_cap) {
    base = 0;
    name[0] = 0;
    unsigned char *peb = (unsigned char *)__readgsqword(0x60);
    if (!peb) return;
    void *ldr = *(void **)(peb + 0x18);
    if (!ldr) return;
    void *head = (char *)ldr + 0x20;   // InMemoryOrderModuleList
    void *cur = *(void **)head;
    for (int guard = 0; cur && cur != head && guard < 512; guard++) {
        char *entry = (char *)cur - 0x10;
        void *mbase = *(void **)(entry + 0x30);
        unsigned long size = *(unsigned long *)(entry + 0x40);
        if (addr >= mbase && (char *)addr < (char *)mbase + size) {
            base = (unsigned long long)mbase;
            // BaseDllName is a UNICODE_STRING at entry + 0x58.
            unsigned short len = *(unsigned short *)(entry + 0x58);
            const wchar_t *nbuf = *(const wchar_t **)(entry + 0x66);
            int chars = len / 2;
            if (chars > name_cap - 1) chars = name_cap - 1;
            if (nbuf) for (int i = 0; i < chars; i++) name[i] = (char)(nbuf[i] & 0xff);
            name[chars] = 0;
            return;
        }
        cur = *(void **)cur;
    }
}

static long handler(ExceptionPointers *info) {
    if (!info || !info->record) return 1;       // EXCEPTION_CONTINUE_SEARCH
    ExceptionRecord *er = info->record;
    unsigned long long addr = (unsigned long long)er->address;
    unsigned long long module_base = 0;
    char module_name[64];
    find_module((void *)addr, module_base, module_name, (int)sizeof module_name);

    char line[260];
    int n = 0;
    append_str(line, n, "Starline: CRASH code=");
    append_hex(line, n, (unsigned long long)er->code & 0xffffffffull);
    append_str(line, n, " addr=");
    append_hex(line, n, addr);
    append_str(line, n, " mod=");
    append_str(line, n, module_name[0] ? module_name : "?");
    append_str(line, n, " base=");
    append_hex(line, n, module_base);
    append_str(line, n, " rva=");
    append_hex(line, n, addr - module_base);
    line[n] = 0;
    starline_log_write(line);

    // A few raw stack words from the faulting context (RIP 0xF8, RSP 0x98 in the x64 CONTEXT).
    if (info->context) {
        unsigned long long rsp = *(unsigned long long *)((char *)info->context + 0x98);
        unsigned long long rip = *(unsigned long long *)((char *)info->context + 0xf8);
        int m = 0;
        char sline[260];
        append_str(sline, m, "Starline: crash ctx rip=");
        append_hex(sline, m, rip);
        append_str(sline, m, " rsp=");
        append_hex(sline, m, rsp);
        sline[m] = 0;
        starline_log_write(sline);
        if (rsp > 0x10000) {
            unsigned long long *sp = (unsigned long long *)rsp;
            for (int i = 0; i < 16; i++) {
                unsigned long long v = sp[i];
                if (v < 0x10000) continue;
                unsigned long long mb = 0;
                char mn[48];
                find_module((void *)v, mb, mn, (int)sizeof mn);
                int q = 0;
                char bline[240];
                append_str(bline, q, "Starline: stack[");
                char num[8]; int nn = 0; int t = i;
                if (!t) num[nn++] = '0'; else { while (t) { num[nn++] = (char)('0' + t % 10); t /= 10; } }
                for (int k = nn - 1; k >= 0; k--) bline[q++] = num[k];
                append_str(bline, q, "]=");
                append_hex(bline, q, v);
                if (mb) {
                    append_str(bline, q, " ");
                    append_str(bline, q, mn);
                    append_str(bline, q, "+");
                    append_hex(bline, q, v - mb);
                }
                bline[q] = 0;
                starline_log_write(bline);
            }
        }
    }
    return 1;   // EXCEPTION_CONTINUE_SEARCH: let the normal handler / JVM deal with it
}

} // namespace

extern "C" void starline_install_crash_handler(void) {
    if (g_installed) return;
    g_installed = 1;
    AddVectoredExceptionHandler(1 /* first */, (void *)handler);
}
