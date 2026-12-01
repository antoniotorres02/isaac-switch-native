/* Isaac recomp installer: turns the Builder's payload into an installed title.
 *
 * Reads sdmc:/switch/isaac-recomp/install/ (payload.py), finishes the NCAs
 * with this console's header key (nca_install.c, switch_crypto.c), writes
 * them to the SD card's content storage through ncm, records the title's
 * content meta and pushes the application record to ns, so the game shows
 * on the HOME menu like any other. Installing again replaces the earlier
 * install (the title id and version stay the same). Every step goes to
 * sdmc:/switch/isaac-recomp/install-log.txt.
 *
 * Y saves the same NCAs as a standalone NSP instead (NSP_PATH), for another
 * console's NSP installer: the header key is the same on every console.
 *
 * Unsigned NCAs: the console runs them only with sigpatches (Atmosphère).
 */
#include <dirent.h>
#include <sys/statvfs.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>
#include <unistd.h>

#include "nca_install.h"

#define PAYLOAD "sdmc:/switch/isaac-recomp/install"
#define LOG_PATH "sdmc:/switch/isaac-recomp/install-log.txt"
#define NSP_PATH "sdmc:/switch/isaac-recomp/isaac-repentance-ns1-recomp.nsp"
#define MAX_OLD 16

Result inst_switch_header_key(u8 out[32]);

/* ---- text -------------------------------------------------------------------------- */

static FILE *g_log;
static void logf_(const char *fmt, ...) {
    if (!g_log) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

/* The libnx console font has no accented letters: they are shown with their plain
 * ASCII letter (Atmosphère -> Atmosphere). The log keeps UTF-8. The installer is in
 * English only, like the game's launch screen. */
static void ascii_fold(char *s) {
    static const char *const from[] = { "á", "é", "í", "ó", "ú", "Á", "É", "Í", "Ó", "Ú", "ñ", "Ñ", "ü", "è", "«", "»", "…" };
    static const char *const to[] = { "a", "e", "i", "o", "u", "A", "E", "I", "O", "U", "n", "N", "u", "e", "\"", "\"", "..." };
    char *w = s;
    for (const char *r = s; *r;) {
        size_t k = 0, n = sizeof from / sizeof *from;
        for (; k < n; ++k) {
            size_t len = strlen(from[k]);
            if (!strncmp(r, from[k], len)) {
                size_t out = strlen(to[k]);
                memmove(w, to[k], out);   /* never longer than the UTF-8 it replaces */
                w += out;
                r += len;
                break;
            }
        }
        if (k == n) *w++ = *r++;
    }
    *w = 0;
}

static void say(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    ascii_fold(buf);
    fputs(buf, stdout);
    consoleUpdate(NULL);
}


/* ---- ncm ----------------------------------------------------------------------------- */

static NcmContentStorage g_cs;
static NcmContentMetaDatabase g_db;
static struct { NcmPlaceHolderId ph; int live; } g_ph[INST_MAX_CONTENTS];
static int g_nph;

static NcmContentId content_id(const inst_content *c) {
    NcmContentId id;
    memcpy(&id, c->id, sizeof id);
    return id;
}

static int io_create(void *u, const inst_content *c) {
    (void)u;
    NcmContentId id = content_id(c);
    NcmPlaceHolderId ph;
    Result rc = ncmContentStorageGeneratePlaceHolderId(&g_cs, &ph);
    if (R_SUCCEEDED(rc)) rc = ncmContentStorageCreatePlaceHolder(&g_cs, &id, &ph, (s64)c->size);
    logf_("create %s (%llu bytes): 0x%x", c->file, (unsigned long long)c->size, rc);
    if (R_FAILED(rc)) return -1;
    g_ph[g_nph].ph = ph;
    g_ph[g_nph++].live = 1;
    return 0;
}

static int io_write(void *u, const inst_content *c, uint64_t off, const void *data, size_t len) {
    (void)u;
    Result rc = ncmContentStorageWritePlaceHolder(&g_cs, &g_ph[g_nph - 1].ph, off, data, len);
    if (R_FAILED(rc)) logf_("write %s at %llu: 0x%x", c->file, (unsigned long long)off, rc);
    return R_SUCCEEDED(rc) ? 0 : -1;
}

static int io_commit(void *u, const inst_content *c) {
    (void)u;
    NcmContentId id = content_id(c);
    bool has = false;
    Result rc = ncmContentStorageHas(&g_cs, &has, &id);
    if (R_SUCCEEDED(rc) && has) rc = ncmContentStorageDelete(&g_cs, &id);   /* the same build, again */
    if (R_SUCCEEDED(rc)) rc = ncmContentStorageRegister(&g_cs, &id, &g_ph[g_nph - 1].ph);
    logf_("register %s: 0x%x", c->file, rc);
    if (R_FAILED(rc)) return -1;
    g_ph[g_nph - 1].live = 0;
    return 0;
}

static u64 g_last_tick;
static void io_progress(void *u, const char *what, uint64_t done, uint64_t total) {
    (void)u;
    u64 now = armGetSystemTick();
    if (done < total && armTicksToNs(now - g_last_tick) < 200000000ULL) return;
    g_last_tick = now;
    int pct = total ? (int)(done * 100 / total) : 100, bar = pct * 40 / 100;
    char line[48];
    for (int i = 0; i < 40; ++i) line[i] = i < bar ? '#' : '.';
    line[40] = 0;
    printf("\r  [%s] %3d%%  %-12s", line, pct, what);
    consoleUpdate(NULL);
}

static void drop_placeholders(void) {
    for (int i = 0; i < g_nph; ++i)
        if (g_ph[i].live) ncmContentStorageDeletePlaceHolder(&g_cs, &g_ph[i].ph);
    g_nph = 0;
}

/* ---- ns -------------------------------------------------------------------------------- */

typedef struct {
    NcmContentMetaKey key;
    u8 storage_id;
    u8 padding[7];
} StorageRecord;

/* IApplicationManagerInterface. libnx keeps its own session to it only before
 * 3.0.0; from 3.0.0 on it has to be requested from ns:am2 (cmd 7996), and the
 * pre-3.0.0 getter hands back an empty Service: commands sent there fail with
 * kernel InvalidHandle (0xe401), measured on hardware 2026-12-01. */
static Service g_am;
static int g_am_owned;

static Result ns_am_open(void) {
    if (hosversionBefore(3, 0, 0)) {
        g_am = *nsGetServiceSession_ApplicationManagerInterface();
        return 0;
    }
    Result rc = nsGetApplicationManagerInterface(&g_am);
    g_am_owned = R_SUCCEEDED(rc);
    return rc;
}

static void ns_am_close(void) {
    if (g_am_owned) serviceClose(&g_am);
    g_am_owned = 0;
}

static Result ns_delete_record(u64 tid) {
    return serviceDispatchIn(&g_am, 27, tid);
}

static Result ns_push_record(u64 tid, const StorageRecord *r) {
    const struct { u8 last_event; u8 padding[7]; u64 tid; } in = { 3, {0}, tid };   /* 3: installed */
    return serviceDispatchIn(&g_am, 16, in,
                             .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
                             .buffers = { { r, sizeof *r } });
}

/* HOME keeps the icon and name it read the first time: without this, reinstalling over an
   older build keeps showing the old icon. IApplicationManagerInterface 404. */
static Result ns_forget_control(u64 tid) {
    return serviceDispatchIn(&g_am, 404, tid);
}

static int ns_has_record(u64 tid) {
    NsApplicationRecord rec[32];
    s32 n = 0;
    for (s32 off = 0;; off += n) {
        if (R_FAILED(nsListApplicationRecord(rec, 32, off, &n)) || n <= 0) return 0;
        for (s32 i = 0; i < n; ++i)
            if (rec[i].application_id == tid) return 1;
    }
}

/* ---- install ----------------------------------------------------------------------------- */

static int install(inst_manifest *m) {
    char err[256] = "";
    u8 key[32];
    int ok = 0, ncm = 0, ns = 0;
    Result rc;
    NcmContentMetaKey meta_key = { .id = m->title_id, .version = m->version,
                                   .type = NcmContentMetaType_Application, .install_type = NcmContentInstallType_Full };
    NcmContentId old[MAX_OLD];
    s32 nold = 0;

    say("\n Deriving this console's header key... ");
    rc = inst_switch_header_key(key);
    logf_("header key: 0x%x", rc);
    if (R_FAILED(rc)) { snprintf(err, sizeof err, "spl 0x%x", rc); goto out; }
    say("OK\n");

    if (R_FAILED(rc = ncmInitialize())) { snprintf(err, sizeof err, "ncm 0x%x", rc); goto out; }
    ncm = 1;
    if (R_FAILED(rc = ncmOpenContentStorage(&g_cs, NcmStorageId_SdCard))) {
        snprintf(err, sizeof err, "the SD card's content storage did not open (0x%x)", rc);
        ncm = 1;
        goto out;
    }
    ncm = 2;
    if (R_FAILED(rc = ncmOpenContentMetaDatabase(&g_db, NcmStorageId_SdCard))) {
        snprintf(err, sizeof err, "ncm db 0x%x", rc);
        goto out;
    }
    ncm = 3;

    s64 free_space = 0;
    ncmContentStorageGetFreeSpaceSize(&g_cs, &free_space);
    logf_("free space %lld, need %llu", (long long)free_space, (unsigned long long)m->total);
    if (free_space && (u64)free_space < m->total + (16u << 20)) {
        snprintf(err, sizeof err, "not enough space on the SD card: %llu MB free, %llu MB needed",
                 (unsigned long long)(free_space >> 20), (unsigned long long)(m->total >> 20) + 16);
        goto out;
    }

    bool had = false;
    if (R_SUCCEEDED(ncmContentMetaDatabaseHas(&g_db, &had, &meta_key)) && had) {
        NcmContentInfo info[MAX_OLD];
        s32 n = 0;
        if (R_SUCCEEDED(ncmContentMetaDatabaseListContentInfo(&g_db, &n, info, MAX_OLD, &meta_key, 0)))
            for (s32 i = 0; i < n; ++i) old[nold++] = info[i].content_id;
        logf_("an earlier install: %d content(s)", nold);
        say(" An earlier install was found; it will be replaced.\n");
    }

    say(" Installing (the screen updates as it goes)...\n");
    inst_io io = { NULL, io_create, io_write, io_commit, io_progress };
    uint8_t record[0x100];
    size_t record_len = 0;
    g_last_tick = 0;
    if (inst_install(PAYLOAD, m, key, &io, record, sizeof record, &record_len, err, sizeof err) != 0) goto out;
    say("\n");

    rc = ncmContentMetaDatabaseSet(&g_db, &meta_key, record, record_len);
    if (R_SUCCEEDED(rc)) rc = ncmContentMetaDatabaseCommit(&g_db);
    logf_("content meta: 0x%x", rc);
    if (R_FAILED(rc)) { snprintf(err, sizeof err, "ncm meta 0x%x", rc); goto out; }

    for (s32 i = 0; i < nold; ++i) {
        int kept = 0;
        for (int k = 0; k <= m->count; ++k) kept |= !memcmp(&old[i], m->c[k].id, sizeof old[i]);
        bool has = false;
        if (!kept && R_SUCCEEDED(ncmContentStorageHas(&g_cs, &has, &old[i])) && has)
            logf_("old content removed: 0x%x", ncmContentStorageDelete(&g_cs, &old[i]));
    }

    if (R_FAILED(rc = nsInitialize())) { snprintf(err, sizeof err, "ns 0x%x", rc); goto out; }
    ns = 1;
    if (R_FAILED(rc = ns_am_open())) { snprintf(err, sizeof err, "ns am 0x%x", rc); goto out; }
    if (ns_has_record(m->title_id)) logf_("old record removed: 0x%x", ns_delete_record(m->title_id));
    StorageRecord sr = { .key = meta_key, .storage_id = NcmStorageId_SdCard };
    rc = ns_push_record(m->title_id, &sr);
    logf_("application record: 0x%x", rc);
    if (R_FAILED(rc)) { snprintf(err, sizeof err, "ns record 0x%x", rc); goto out; }
    logf_("control cache dropped: 0x%x", ns_forget_control(m->title_id));   /* not fatal */
    ok = 1;
out:
    if (!ok) {
        logf_("FAILED: %s", err);
        say("\n\n Install FAILED: %s\n", err);
        if (ncm >= 2) drop_placeholders();
    }
    ns_am_close();
    if (ns) nsExit();
    if (ncm >= 3) ncmContentMetaDatabaseClose(&g_db);
    if (ncm >= 2) ncmContentStorageClose(&g_cs);
    if (ncm) ncmExit();
    memset(key, 0, sizeof key);
    return ok;
}

/* ---- standalone NSP ------------------------------------------------------------------ */

static int save_nsp(const inst_manifest *m) {
    char err[256] = "";
    u8 key[32];
    say("\n Deriving this console's header key... ");
    Result rc = inst_switch_header_key(key);
    logf_("nsp: header key 0x%x", rc);
    if (R_FAILED(rc)) { snprintf(err, sizeof err, "spl 0x%x", rc); goto fail; }
    say("OK\n");
    struct statvfs st;
    if (statvfs("sdmc:/", &st) == 0) {
        u64 free_space = (u64)st.f_bavail * st.f_frsize;
        logf_("nsp: free space %llu, need %llu", (unsigned long long)free_space, (unsigned long long)m->total);
        if (free_space < m->total + (16u << 20)) {
            snprintf(err, sizeof err, "not enough space on the SD card: %llu MB free, %llu MB needed",
                     (unsigned long long)(free_space >> 20), (unsigned long long)(m->total >> 20) + 16);
            goto fail;
        }
    }
    say(" Writing the .nsp (the screen updates as it goes)...\n");
    g_last_tick = 0;
    if (inst_write_nsp(PAYLOAD, m, key, NSP_PATH, io_progress, NULL, err, sizeof err) != 0) goto fail;
    logf_("nsp: written to %s", NSP_PATH);
    say("\n\n \x1b[32mSaved\x1b[0m %s\n"
        " Copy it to the other console and install it with an NSP installer (DBI, Awoo,\n"
        " Sphaira...). If it warns about an invalid NCA signature, go on: that console\n"
        " needs sigpatches, like this one. Do not share the file: it holds the game.\n",
        NSP_PATH + 5);
    return 1;
fail:
    logf_("nsp FAILED: %s", err);
    say("\n\n .nsp FAILED: %s\n", err);
    return 0;
}

static void delete_payload(const inst_manifest *m) {
    char path[300];
    for (int i = 0; i < m->count; ++i) {
        snprintf(path, sizeof path, PAYLOAD "/%s", m->c[i].file);
        remove(path);
    }
    remove(PAYLOAD "/install.txt");
    rmdir(PAYLOAD);
    logf_("payload deleted");
}

/* ---- screen ---------------------------------------------------------------------------- */

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    consoleInit(NULL);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    g_log = fopen(LOG_PATH, "w");

    say("\n \x1b[1mISAAC REPENTANCE+ NS1 RECOMP\x1b[0m  -  %s\n\n", "installer");
    inst_manifest m;
    char err[256];
    int state;                                   /* 0 ready, 1 installed, 2 nothing to do */
    if (inst_read_manifest(PAYLOAD, &m, err, sizeof err) != 0) {
        logf_("manifest: %s", err);
        say(" No install files: %s\n\n Build them with Isaac Switch Builder and copy its sd-card folder\n"
              " to the root of the SD card.\n", err);
        state = 2;
    } else {
        logf_("manifest: title %016llx, %d contents, %llu bytes", (unsigned long long)m.title_id, m.count,
              (unsigned long long)m.total);
        say(" Title id      %016llX\n Version       %s\n Size          %llu MB\n Installs to   SD card\n\n",
            (unsigned long long)m.title_id, m.display_version, (unsigned long long)(m.total >> 20));
        say(" Needs Atmosphère with sigpatches. Mods go in sdmc:/switch/isaac-recomp/mods/\n"
              " and saves stay in sdmc:/switch/isaac-recomp/saves/.\n\n");
        say(" \x1b[1mA\x1b[0m install    \x1b[1mY\x1b[0m save a standalone .nsp (for another console)"
              "    \x1b[1m+\x1b[0m exit\n");
        state = 0;
    }
    if (state == 2) say("\n \x1b[1m+\x1b[0m exit\n");

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 down = padGetButtonsDown(&pad);
        if (down & HidNpadButton_Plus) break;
        if (state == 0 && (down & HidNpadButton_A)) {
            appletBeginBlockingHomeButton(0);
            appletSetAutoSleepDisabled(true);
            int ok = install(&m);
            appletSetAutoSleepDisabled(false);
            appletEndBlockingHomeButton();
            if (ok) {
                say("\n \x1b[32mInstalled.\x1b[0m The game is on the HOME menu.\n\n"
                      " \x1b[1mX\x1b[0m delete the install files (%llu MB)    \x1b[1mY\x1b[0m save a .nsp"
                      "    \x1b[1m+\x1b[0m exit\n",
                    (unsigned long long)(m.total >> 20));
                state = 1;
            } else {
                say("\n Details in %s\n \x1b[1mA\x1b[0m try again    \x1b[1m+\x1b[0m exit\n", LOG_PATH);
            }
        } else if ((state == 0 || state == 1) && (down & HidNpadButton_Y)) {
            appletBeginBlockingHomeButton(0);
            appletSetAutoSleepDisabled(true);
            save_nsp(&m);
            appletSetAutoSleepDisabled(false);
            appletEndBlockingHomeButton();
            say(state == 0 ? "\n \x1b[1mA\x1b[0m install here too    \x1b[1m+\x1b[0m exit\n"
                           : "\n \x1b[1mX\x1b[0m delete the install files    \x1b[1m+\x1b[0m exit\n");
        } else if (state == 1 && (down & HidNpadButton_X)) {
            delete_payload(&m);
            say(" Install files deleted.  \x1b[1m+\x1b[0m exit\n");
            state = 2;
        }
        consoleUpdate(NULL);
    }
    if (g_log) fclose(g_log);
    consoleExit(NULL);
    return 0;
}
