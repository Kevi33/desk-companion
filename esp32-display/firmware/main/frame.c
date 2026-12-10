#include "frame.h"
#include <math.h>
#include <string.h>
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const cJSON *item(const cJSON *o, const char *k) { return cJSON_GetObjectItemCaseSensitive(o, k); }

/** Zahl oder NAN (fehlt / null), wie Frame.num. */
static float num(const cJSON *o, const char *k)
{
    const cJSON *v = item(o, k);
    return cJSON_IsNumber(v) ? (float)v->valuedouble : NAN;
}

static int inum(const cJSON *o, const char *k, int def)
{
    const cJSON *v = item(o, k);
    return cJSON_IsNumber(v) ? (int)v->valuedouble : def;
}

static bool flag(const cJSON *o, const char *k, bool def)
{
    const cJSON *v = item(o, k);
    return cJSON_IsBool(v) ? cJSON_IsTrue(v) : def;
}

/** Kopiert UTF-8 und kürzt dabei nie mitten in einem Zeichen. */
static void copy_utf8(char *dst, size_t cap, const char *src)
{
    size_t n = src ? strlen(src) : 0;
    if (n >= cap) {
        n = cap - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;
    }
    if (n) memcpy(dst, src, n);
    dst[n] = 0;
}

static void str(char *dst, size_t cap, const cJSON *o, const char *k, const char *def)
{
    const char *s = cJSON_GetStringValue(item(o, k));
    copy_utf8(dst, cap, s ? s : def);
}

static void win(dc_win_t *w, const cJSON *o)
{
    w->has = cJSON_IsObject(o);
    if (!w->has) return;
    w->pct = inum(o, "pct", 0);
    w->reset_min = inum(o, "reset_min", -1);
    w->pace = num(o, "pace");
}

void frame_parse(dc_frame_t *f, const cJSON *o, int64_t rx_ms)
{
    frame_empty(f);
    f->rx_ms = rx_ms;
    const cJSON *t = item(o, "t"), *lt = item(o, "lt");
    double server = cJSON_IsNumber(t) ? t->valuedouble : 0;
    f->local_ms = (int64_t)(cJSON_IsNumber(lt) ? lt->valuedouble : server);
    f->idle = flag(o, "idle", false);
    f->night = flag(o, "night", false);
    str(f->why, sizeof(f->why), o, "why", "");

    const cJSON *m = item(o, "m");
    if (cJSON_IsObject(m)) {
        f->cpu = num(m, "cpu");
        f->ram = num(m, "ram");
        f->gpu = num(m, "gpu");
        f->ram_used = num(m, "ram_used");
        f->ram_total = num(m, "ram_total");
        f->vram = num(m, "vram");
        f->cpu_temp = num(m, "cpu_temp");
        f->cores = inum(m, "cores", 0);
        const cJSON *d = item(m, "down"), *u = item(m, "up");
        f->down = cJSON_IsNumber(d) ? d->valuedouble : -1;
        f->up = cJSON_IsNumber(u) ? u->valuedouble : -1;
    }

    const cJSON *ts = item(o, "tasks");
    if (cJSON_IsArray(ts)) {
        f->ntasks = cJSON_GetArraySize(ts);
        const cJSON *k;
        bool first = true;
        cJSON_ArrayForEach(k, ts)
        {
            char state[10];
            str(state, sizeof(state), k, "state", "running");
            if (strcmp(state, "running") == 0) f->task_running = true;
            if (!first) continue;
            first = false;
            dc_task_t *tk = &f->task;
            str(tk->id, sizeof(tk->id), k, "id", "");
            str(tk->label, sizeof(tk->label), k, "label", "");
            memcpy(tk->state, state, sizeof(state));
            str(tk->detail, sizeof(tk->detail), k, "detail", "");
            tk->progress = num(k, "progress");
            tk->eta = inum(k, "eta", -1);
        }
    }
    f->tasks_total = inum(o, "tasks_total", f->ntasks);

    const cJSON *c = item(o, "claude");
    if (cJSON_IsObject(c)) {
        f->has_claude = true;
        str(f->claude.state, sizeof(f->claude.state), c, "state", "");
        str(f->claude.acct, sizeof(f->claude.acct), c, "acct", "pro");
        f->claude.ok = flag(c, "ok", false);
        f->claude.stale = flag(c, "stale", false);
        win(&f->claude.s, item(c, "s"));
        win(&f->claude.w, item(c, "w"));
        f->claude.fable = inum(c, "fable", -1);
        const cJSON *sp = item(c, "spend");
        if (cJSON_IsObject(sp)) {
            f->claude.spend_pct = inum(sp, "pct", -1);
            str(f->claude.spend_reset, sizeof(f->claude.spend_reset), sp, "reset", "");
        }
    }

    const cJSON *a = item(o, "act");
    if (cJSON_IsObject(a)) {
        f->act.a = inum(a, "a", 0);
        f->act.n = inum(a, "n", 0);
        f->act.es = inum(a, "es", 0);
        f->act.working = flag(a, "working", false);
        f->act.hooks = flag(a, "hooks", false);
        str(f->act.e, sizeof(f->act.e), a, "e", "");
        str(f->act.project, sizeof(f->act.project), a, "project", "");
    }

    const cJSON *al = item(o, "alert");
    if (cJSON_IsObject(al)) {
        f->has_alert = true;
        f->alert.seq = inum(al, "seq", 0);
        str(f->alert.text, sizeof(f->alert.text), al, "text", "");
        str(f->alert.project, sizeof(f->alert.project), al, "project", "");
        str(f->alert.hint, sizeof(f->alert.hint), al, "hint", "");
        f->alert.opened = flag(al, "opened", false);
        int more = inum(al, "more", 0);
        f->alert.more = more > 0 ? more : 0;
    }
}

// ------------------------------------------------------------ Austausch zwischen Link und Zeichen-Task
static dc_frame_t latest;
static uint32_t latest_seq;
static SemaphoreHandle_t lock;

void frame_store(const dc_frame_t *f)
{
    if (!lock) lock = xSemaphoreCreateMutex();   // erster Aufruf kommt aus dem Link-Task, vor jedem fetch
    xSemaphoreTake(lock, portMAX_DELAY);
    latest = *f;
    latest.seq = ++latest_seq;
    xSemaphoreGive(lock);
}

bool frame_fetch(dc_frame_t *out, uint32_t *seen)
{
    if (!lock || latest_seq == *seen) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    *out = latest;
    *seen = latest_seq;
    xSemaphoreGive(lock);
    return true;
}
