// cfg.ui -> sm_model_t. Der Link-Task hebt eine Kopie des JSON auf, der Render-Task baut daraus das Modell.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "settings_model.h"

static SemaphoreHandle_t lock;
static cJSON *ui_copy;
static int ui_rev;
static uint32_t serial;

void settings_store(const cJSON *ui, int rev)
{
    if (!lock) lock = xSemaphoreCreateMutex();
    cJSON *dup = ui ? cJSON_Duplicate(ui, 1) : NULL;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (ui_copy) cJSON_Delete(ui_copy);
    ui_copy = dup;
    ui_rev = rev;
    serial++;
    xSemaphoreGive(lock);
}

static void copy(char *dst, size_t cap, const char *s)
{
    if (!s) s = "";
    size_t n = strlen(s);
    if (n >= cap) {   // nicht mitten in einem UTF-8-Zeichen abschneiden
        n = cap - 1;
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    }
    memcpy(dst, s, n);
    dst[n] = 0;
}

static const char *str(const cJSON *o, const char *k, const char *def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : def;
}

static double num(const cJSON *o, const char *k, double def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? v->valuedouble : def;
}

static void to_val(sval_t *out, const cJSON *v)
{
    memset(out, 0, sizeof(*out));
    if (cJSON_IsBool(v)) {
        out->t = SV_BOOL;
        out->n = cJSON_IsTrue(v) ? 1 : 0;
    } else if (cJSON_IsNumber(v)) {
        out->t = SV_NUM;
        out->n = v->valuedouble;
    } else if (cJSON_IsString(v)) {
        out->t = SV_STR;
        copy(out->s, sizeof(out->s), v->valuestring);
    } else if (cJSON_IsArray(v)) {
        out->t = SV_LIST;   // Maske wird später über die Optionen der Zeile gesetzt
    }
}

static bool same(const sval_t *a, const sval_t *b)
{
    if (a->t == SV_NUM && b->t == SV_NUM) return fabs(a->n - b->n) < 1e-9;
    if (a->t == SV_STR && b->t == SV_STR) return strcmp(a->s, b->s) == 0;
    if (a->t == SV_BOOL && b->t == SV_BOOL) return a->n == b->n;
    return a->t == SV_NULL && b->t == SV_NULL;
}

static uint32_t list_mask(const sm_model_t *m, const sm_row_t *r, const cJSON *arr)
{
    uint32_t mask = 0;
    const cJSON *e;
    cJSON_ArrayForEach(e, arr) {
        sval_t v;
        to_val(&v, e);
        for (int k = 0; k < r->nopt && k < 32; k++)
            if (same(&m->o[r->opt0 + k].v, &v)) mask |= 1u << k;
    }
    return mask;
}

static uint32_t parse_col(const char *s)
{
    if (!s) return 0xFFFFFF;
    if (*s == '#') s++;
    char *end;
    unsigned long v = strtoul(s, &end, 16);
    return *end ? 0xFFFFFF : (uint32_t)(v & 0xFFFFFF);
}

static uint8_t kind_of(const char *k)
{
    if (!strcmp(k, "enum")) return SK_ENUM;
    if (!strcmp(k, "palette")) return SK_PALETTE;
    if (!strcmp(k, "subset")) return SK_SUBSET;
    if (!strcmp(k, "num")) return SK_NUM;
    if (!strcmp(k, "time")) return SK_TIME;
    return SK_BOOL;
}

static void build(sm_model_t *m, const cJSON *ui, int rev)
{
    memset(m, 0, sizeof(*m));
    m->rev = rev;
    const cJSON *items = cJSON_GetObjectItemCaseSensitive(ui, "items");
    if (!cJSON_IsArray(items)) return;
    m->valid = true;
    sm_group_t *g = NULL;
    const cJSON *o;
    cJSON_ArrayForEach(o, items) {
        if (!cJSON_IsObject(o)) continue;
        if (cJSON_HasObjectItem(o, "g")) {
            if (m->ng >= SM_GROUPS) break;
            g = &m->g[m->ng++];
            copy(g->name, sizeof(g->name), str(o, "g", ""));
            copy(g->hint, sizeof(g->hint), str(o, "h", ""));
            g->first = m->nr;
            continue;
        }
        if (m->nr >= SM_ROWS) break;
        if (!g) {
            if (m->ng >= SM_GROUPS) break;
            g = &m->g[m->ng++];
            copy(g->name, sizeof(g->name), "Allgemein");
            g->first = m->nr;
        }
        sm_row_t *r = &m->r[m->nr++];
        g->n++;
        copy(r->path, sizeof(r->path), str(o, "p", ""));
        copy(r->label, sizeof(r->label), str(o, "l", r->path));
        copy(r->fmt, sizeof(r->fmt), str(o, "f", ""));
        r->kind = kind_of(str(o, "k", "bool"));
        r->min = num(o, "min", 0);
        r->max = num(o, "max", 100);
        r->step = num(o, "st", 1);
        const cJSON *dep = cJSON_GetObjectItemCaseSensitive(o, "d");
        if (cJSON_IsArray(dep) && cJSON_GetArraySize(dep) >= 2) {
            r->has_dep = true;
            const cJSON *p0 = cJSON_GetArrayItem(dep, 0);
            copy(r->dep_path, sizeof(r->dep_path), cJSON_IsString(p0) ? p0->valuestring : "");
            to_val(&r->dep_val, cJSON_GetArrayItem(dep, 1));
        }
        r->opt0 = m->no;
        const cJSON *opts = cJSON_GetObjectItemCaseSensitive(o, "o"), *e;
        cJSON_ArrayForEach(e, opts) {
            if (m->no >= SM_OPTS || r->nopt >= 32) break;
            sm_opt_t *op = &m->o[m->no++];
            r->nopt++;
            to_val(&op->v, cJSON_GetArrayItem(e, 0));
            const cJSON *nm = cJSON_GetArrayItem(e, 1);
            if (cJSON_IsString(nm)) copy(op->name, sizeof(op->name), nm->valuestring);
            else if (op->v.t == SV_STR) copy(op->name, sizeof(op->name), op->v.s);
            const cJSON *cols = cJSON_GetArrayItem(e, 2), *c;
            cJSON_ArrayForEach(c, cols) {
                if (op->ncols >= SM_COLS) break;
                op->cols[op->ncols++] = parse_col(cJSON_IsString(c) ? c->valuestring : NULL);
            }
        }
    }
    const cJSON *vals = cJSON_GetObjectItemCaseSensitive(ui, "v");
    for (int i = 0; i < m->nr; i++) {
        sm_row_t *r = &m->r[i];
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(vals, r->path);
        to_val(&r->val, v);
        if (r->val.t == SV_LIST) r->val.mask = list_mask(m, r, v);
    }
}

bool settings_fetch(sm_model_t *m, uint32_t *seen)
{
    if (!lock) return false;
    bool fresh = false;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (serial != *seen) {
        *seen = serial;
        if (ui_copy) build(m, ui_copy, ui_rev);
        else memset(m, 0, sizeof(*m));
        fresh = true;
    }
    xSemaphoreGive(lock);
    return fresh;
}
