#include <android/log.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>
#include <unistd.h>
#include <stdbool.h>
#include <math.h>
#include <time.h>
#include <stdarg.h>
#include <ctype.h>
#include <errno.h>
#include <sys/mman.h>

#define TAG "Naiwa"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)

static char g_dir[512];
static JavaVM *g_vm = NULL;
static jclass g_overlay_cls = NULL;
static jmethodID g_overlay_show = NULL;
static void *g_t[512];

/* runtime bindings kept for later actions */
static void *g_invoke = NULL, *g_unbox = NULL, *g_threadAttach = NULL, *g_domain = NULL;
static void *g_mPlayerGet = NULL, *g_mPos = NULL, *g_timeGet = NULL, *g_timeSet = NULL;
static void *g_teleport = NULL;
static volatile float g_ax = 0.0f, g_ay = 0.0f, g_az = 0.0f;
static volatile float g_last_pos[3] = {0, 0, 0};
static volatile int g_has_pos = 0;
static volatile int g_esp_mask = 0xFF;
static volatile float g_esp_maxdist = 120.0f;
static volatile int g_esp_heavy = 1;
static int g_heavy_tick = 0;
static volatile int g_fly_on = 0;
static volatile float g_fly_y = 0.0f;
static volatile unsigned long long g_local_guid = 0;
static void *g_mGetMgr = NULL, *g_mGetAll = NULL;
static void *g_qGetRealPos = NULL, *g_qIsPlayer = NULL, *g_qIsNpc = NULL, *g_qIsDrop = NULL, *g_qIsGadget = NULL;
static void *g_qDisplayName = NULL;
static void *g_qHasTag = NULL;
static void *g_catchable = NULL;
static unsigned g_fishTag = 0, g_beachTag = 0, g_sealifeTag = 0, g_insectTag = 0, g_insectSlotTag = 0;
static void *g_fFish = NULL, *g_fBeach = NULL, *g_fSealife = NULL, *g_fInsect = NULL, *g_fInsectSlot = NULL;
static void *g_hasSlot = NULL;
static void *g_colorVariant = NULL;
static void *g_fCrare = NULL, *g_fCrareRare = NULL, *g_fCrareEpic = NULL, *g_fCrareLegend = NULL;
static unsigned g_tagCrare = 0, g_tagCrareRare = 0, g_tagCrareEpic = 0, g_tagCrareLegend = 0;
static void *g_fRankBase = NULL, *g_fRankGolden = NULL, *g_fRankPurple = NULL;
static unsigned g_tagRankBase = 0, g_tagRankGolden = 0, g_tagRankPurple = 0;
static void *g_getConfigId = NULL, *g_configHasTag = NULL;
/* ESP tree / plant state (ESP-03/07/08/09/10). */
static void *g_fTree = NULL;
static unsigned g_treeTag = 0;
static void *g_treesFruit = NULL, *g_treesDrop = NULL;
static void *g_flowerInfo = NULL, *g_flowerCls = NULL, *g_flowerHarvested = NULL;
#include <stdint.h>

static void *find_class_all(const char *name);
static void *fc_scan(void *img, const char *ns, const char *name, const char *anchor);

/* ============================================================================
 *  Base infrastructure (BASE-01..BASE-05)
 *  Small, self-contained helpers for new managed-only features:
 *    BASE-01 find_method_exact   exact overload matching (name/params/return/static/generic)
 *    BASE-02 get_prop / set_prop property getter/setter, fallback get_X / set_X
 *    BASE-03 static_read_raw / static_field_read / static_tag / static_enum / compact_field_offset
 *    BASE-04 try_call / try_call_void / try_call_value / value_this typed safe invocation
 *    BASE-05 now_ms / every_ms / throttle_ms / budget_expired (main-thread scheduling)
 *  All helpers are read-only / failure-safe: missing slots or managed exceptions
 *  log once with the caller's module prefix and return false/NULL without crashing.
 * ========================================================================== */

static int base_str_eq(const char *a, const char *b) {
    return a && b && strcmp(a, b) == 0;
}

static bool base_method_slots_ready(int need_flags) {
    if (!g_t[43] || !g_t[139] || !g_t[145] || !g_t[146] || !g_t[137] || !g_t[201] || !g_t[142]) return false;
    if (need_flags && !g_t[149]) return false;
    return true;
}

/* is_static: 1 = static, 0 = instance, -1 = don't care. name may be NULL to skip the name check. */
static bool base_method_matches(void *m, const char *name, int is_static,
                                const char *ret_type, const char *const *param_types, int nparams) {
    if (!m || !ret_type || nparams < 0) return false;
    if (!base_method_slots_ready(is_static >= 0)) return false;
    int (*pcount)(void *) = (int (*)(void *))g_t[145];
    void *(*param)(void *, int) = (void *(*)(void *, int))g_t[146];
    void *(*ret_type_fn)(void *) = (void *(*)(void *))g_t[137];
    const char *(*tname)(void *) = (const char *(*)(void *))g_t[201];
    bool (*is_generic)(void *) = (bool (*)(void *))g_t[142];
    if (is_generic(m)) return false;
    if (pcount(m) != nparams) return false;
    if (name) {
        const char *(*mname)(void *) = (const char *(*)(void *))g_t[139];
        const char *mn = mname(m);
        if (!base_str_eq(mn, name)) return false;
    }
    if (is_static >= 0) {
        uint32_t (*mflags)(void *, uint32_t *) = (uint32_t (*)(void *, uint32_t *))g_t[149];
        uint32_t iflags = 0;
        uint32_t flags = mflags(m, &iflags);
        if (((flags & 0x10) != 0) != (is_static != 0)) return false;
    }
    void *rt = ret_type_fn(m);
    if (!rt || !base_str_eq(tname(rt), ret_type)) return false;
    for (int i = 0; i < nparams; i++) {
        void *pt = param(m, i);
        if (!pt || !base_str_eq(tname(pt), param_types[i])) return false;
    }
    return true;
}

/* BASE-01: unique exact signature lookup. Returns NULL when missing or ambiguous. */
static void *find_method_exact(void *cls, const char *name, int is_static,
                               const char *ret_type, const char *const *param_types, int nparams) {
    if (!cls || !name || !ret_type || nparams < 0) return NULL;
    if (nparams > 0 && !param_types) return NULL;
    if (!base_method_slots_ready(is_static >= 0)) return NULL;
    void *(*methods)(void *, void **) = (void *(*)(void *, void **))g_t[43];
    void *it = NULL;
    void *selected = NULL;
    for (int guard = 0; guard < 4096; guard++) {
        void *m = methods(cls, &it);
        if (!m) break;
        if (!base_method_matches(m, name, is_static, ret_type, param_types, nparams)) continue;
        if (selected && selected != m) {
            LOGI("base: method ambiguous %s", name);
            return NULL;
        }
        selected = m;
    }
    if (!selected) LOGI("base: method missing %s", name);
    return selected;
}

/* BASE-02: property getter/setter, preferring metadata properties and falling back to get_X/set_X. */
static void *base_prop_accessor(void *cls, const char *name, const char *type, int want_setter) {
    if (!cls || !name || !type || !base_method_slots_ready(0)) return NULL;
    void *selected = NULL;
    if (g_t[40] && g_t[155] && (want_setter ? g_t[154] : g_t[153])) {
        void *(*props)(void *, void **) = (void *(*)(void *, void **))g_t[40];
        const char *(*pname)(void *) = (const char *(*)(void *))g_t[155];
        void *(*accessor)(void *) = (void *(*)(void *))g_t[want_setter ? 154 : 153];
        void *it = NULL;
        for (int guard = 0; guard < 4096; guard++) {
            void *p = props(cls, &it);
            if (!p) break;
            if (!base_str_eq(pname(p), name)) continue;
            void *m = accessor(p);
            const char *setter_types[1] = { type };
            int ok = want_setter
                ? (m && base_method_matches(m, NULL, -1, "System.Void", setter_types, 1))
                : (m && base_method_matches(m, NULL, -1, type, NULL, 0));
            if (!ok) continue;
            if (selected && selected != m) {
                LOGI("base: property ambiguous %s", name);
                return NULL;
            }
            selected = m;
        }
    }
    if (selected) return selected;
    char buf[160];
    const char *prefix = want_setter ? "set_" : "get_";
    int plen = (int)strlen(prefix);
    int nlen = (int)strlen(name);
    if (plen + nlen >= (int)sizeof(buf)) return NULL;
    memcpy(buf, prefix, (size_t)plen);
    memcpy(buf + plen, name, (size_t)nlen + 1);
    if (!want_setter) return find_method_exact(cls, buf, -1, type, NULL, 0);
    const char *param_types[1] = { type };
    return find_method_exact(cls, buf, -1, "System.Void", param_types, 1);
}

static void *get_prop(void *cls, const char *name, const char *ret_type) {
    return base_prop_accessor(cls, name, ret_type, 0);
}

static void *set_prop(void *cls, const char *name, const char *param_type) {
    return base_prop_accessor(cls, name, param_type, 1);
}

/* BASE-03: static value/enum readers (g_t[90] field_static_get_value). */
static bool static_read_raw(void *field, void *out, size_t size) {
    if (!field || !out || size == 0 || size > 256 || !g_t[90]) return false;
    unsigned char tmp[256];
    memset(tmp, 0, size);
    ((void (*)(void *, void *))g_t[90])(field, tmp);
    memcpy(out, tmp, size);
    return true;
}

static bool static_field_read(void *cls, const char *fieldName, void *out, size_t size) {
    if (!cls || !fieldName || !out || !g_t[42] || !g_t[81]) return false;
    void *field = ((void *(*)(void *, const char *))g_t[42])(cls, fieldName);
    if (!field) return false;
    int flags = ((int (*)(void *))g_t[81])(field);
    if (!(flags & 0x10)) return false;
    return static_read_raw(field, out, size);
}

/* GameplayTag is a 4-byte value type; 0 means missing/failed. */
static uint32_t static_tag(void *field) {
    uint32_t value = 0;
    if (!static_read_raw(field, &value, sizeof(value))) return 0;
    return value;
}

/* Reads a static enum constant by field name, verifying its enum type name when given. */
static bool static_enum(void *cls, const char *fieldName, const char *typeName, int *out) {
    if (!cls || !fieldName || !out || !g_t[42] || !g_t[81] || !g_t[85]) return false;
    void *field = ((void *(*)(void *, const char *))g_t[42])(cls, fieldName);
    if (!field) return false;
    int flags = ((int (*)(void *))g_t[81])(field);
    if (!(flags & 0x10)) return false;
    if (typeName && g_t[201]) {
        void *ft = ((void *(*)(void *))g_t[85])(field);
        const char *tn = ft ? ((const char *(*)(void *))g_t[201])(ft) : NULL;
        if (!base_str_eq(tn, typeName)) return false;
    }
    int value = 0;
    if (!static_read_raw(field, &value, sizeof(value))) return false;
    *out = value;
    return true;
}

/* Field offsets inside a value type include the 16-byte object header; static_get copies the
 * compact layout, so inner-field offsets read from a copied struct must subtract 16. */
static bool compact_field_offset(void *field, size_t *out) {
    if (!field || !out || !g_t[84]) return false;
    size_t off = ((size_t (*)(void *))g_t[84])(field);
    if (off < 2 * sizeof(void *)) return false;
    *out = off - 2 * sizeof(void *);
    return true;
}

/* BASE-04: safe invoke wrappers. Any failure logs with the caller's module prefix and returns false. */
static void *value_this(void *boxed) {
    if (!boxed || !g_t[161]) return NULL;
    return ((void *(*)(void *))g_t[161])(boxed);
}

static bool try_call(const char *mod, void *method, void *self, void **args, void **out_boxed) {
    const char *m = mod ? mod : "base";
    if (out_boxed) *out_boxed = NULL;
    if (!method || !g_t[170]) {
        LOGI("%s: try_call missing method=%p invoke=%p", m, method, g_t[170]);
        return false;
    }
    void *exc = NULL;
    void *r = ((void *(*)(void *, void *, void **, void **))g_t[170])(method, self, args, &exc);
    if (exc) {
        LOGI("%s: try_call exc=%p method=%p", m, exc, method);
        return false;
    }
    if (!r) {
        LOGI("%s: try_call null result method=%p", m, method);
        return false;
    }
    if (out_boxed) *out_boxed = r;
    return true;
}

/* For System.Void methods (setters, requests): only a managed exception is a failure. */
static bool try_call_void(const char *mod, void *method, void *self, void **args) {
    const char *m = mod ? mod : "base";
    if (!method || !g_t[170]) {
        LOGI("%s: try_call_void missing method=%p invoke=%p", m, method, g_t[170]);
        return false;
    }
    void *exc = NULL;
    ((void *(*)(void *, void *, void **, void **))g_t[170])(method, self, args, &exc);
    if (exc) {
        LOGI("%s: try_call_void exc=%p method=%p", m, exc, method);
        return false;
    }
    return true;
}

static bool try_call_value(const char *mod, void *method, void *self, void **args, void *out, size_t size) {
    const char *m = mod ? mod : "base";
    if (!out || size == 0 || size > 512) {
        LOGI("%s: try_call_value bad out=%p size=%zu", m, out, size);
        return false;
    }
    memset(out, 0, size);
    if (!method || !g_t[170] || !g_t[161]) {
        LOGI("%s: try_call_value missing method=%p invoke=%p unbox=%p", m, method, g_t[170], g_t[161]);
        return false;
    }
    void *exc = NULL;
    void *r = ((void *(*)(void *, void *, void **, void **))g_t[170])(method, self, args, &exc);
    if (exc) {
        LOGI("%s: try_call_value exc=%p method=%p", m, exc, method);
        return false;
    }
    if (!r) {
        LOGI("%s: try_call_value null result method=%p", m, method);
        return false;
    }
    void *data = ((void *(*)(void *))g_t[161])(r);
    if (!data) {
        LOGI("%s: try_call_value unbox null method=%p", m, method);
        return false;
    }
    memcpy(out, data, size);
    return true;
}

static bool try_call_bool(const char *mod, void *method, void *self, void **args, bool *out) {
    unsigned char v = 0;
    if (!out) return false;
    *out = false;
    if (!try_call_value(mod, method, self, args, &v, sizeof(v))) return false;
    *out = v != 0;
    return true;
}

static bool try_call_i32(const char *mod, void *method, void *self, void **args, int *out) {
    if (!out) return false;
    return try_call_value(mod, method, self, args, out, sizeof(*out));
}

static bool try_call_u32(const char *mod, void *method, void *self, void **args, unsigned *out) {
    if (!out) return false;
    return try_call_value(mod, method, self, args, out, sizeof(*out));
}

static bool try_call_u64(const char *mod, void *method, void *self, void **args, unsigned long long *out) {
    if (!out) return false;
    return try_call_value(mod, method, self, args, out, sizeof(*out));
}

static bool try_call_f32(const char *mod, void *method, void *self, void **args, float *out) {
    if (!out) return false;
    return try_call_value(mod, method, self, args, out, sizeof(*out));
}

/* BASE-05: monotonic milliseconds + main-thread throttling/budget helpers. */
static long long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000LL);
}

/* First call with *last == 0 is due immediately; advances *last only when due. */
static int every_ms(long long *last, long long now, long long interval_ms) {
    if (!last) return 1;
    if (interval_ms <= 0) { *last = now; return 1; }
    if (*last != 0 && now - *last < interval_ms) return 0;
    *last = now;
    return 1;
}

static int throttle_ms(long long *last, long long interval_ms) {
    return every_ms(last, now_ms(), interval_ms);
}

/* True once a per-tick scan budget has been consumed; pair with a cursor/count cap. */
static int budget_expired(long long start_ms, int budget_ms) {
    if (budget_ms <= 0) return 1;
    return now_ms() - start_ms >= (long long)budget_ms;
}

/* Android 16 XOM makes game code pages execute-only; inline hooks are unsupported.
 * Do not add mprotect/inline-hook experiments here. Use managed calls + polling instead. */

static void *g_setPos = NULL;
static void utf16_to_utf8(const uint16_t *s, int n, char *out, int cap);
static void *g_imMgr = NULL;
static void *g_mPlayer = NULL, *g_img_cs = NULL, *g_img_core = NULL;
static int g_pump_init = 0;
static int g_base_verified = 0;

static void *find_class_all(const char *name) {
    if (!g_t[71] || !g_t[73] || !g_t[24] || !g_t[213] || !g_t[214] || !g_t[46]) return NULL;
    void *dom = ((void *(*)(void))g_t[71])();
    size_t n = 0;
    void **asms = ((void **(*)(void *, size_t *))g_t[73])(dom, &n);
    for (size_t ai = 0; ai < n; ai++) {
        void *img = ((void *(*)(void *))g_t[24])(asms[ai]);
        size_t cc = ((size_t (*)(void *))g_t[213])(img);
        for (size_t i = 0; i < cc; i++) {
            void *c = ((void *(*)(void *, size_t))g_t[214])(img, i);
            if (!c) continue;
            const char *cn = ((const char *(*)(void *))g_t[46])(c);
            if (cn && strcmp(cn, name) == 0) return c;
        }
    }
    return NULL;
}

static void *find_class_in_image(void *img, const char *ns, const char *name) {
    if (!img || !name || !g_t[213] || !g_t[214] || !g_t[46] || !g_t[48]) return NULL;
    size_t (*cc)(void *) = (size_t (*)(void *))g_t[213];
    void *(*ca)(void *, size_t) = (void *(*)(void *, size_t))g_t[214];
    const char *(*cn)(void *) = (const char *(*)(void *))g_t[46];
    const char *(*cns)(void *) = (const char *(*)(void *))g_t[48];
    size_t n = cc(img);
    for (size_t i = 0; i < n; i++) {
        void *c = ca(img, i);
        if (!c) continue;
        const char *a = cn(c), *b = cns(c);
        if (!a || !b) continue;
        if (strcmp(a, name) != 0) continue;
        if (ns && strcmp(b, ns) != 0) continue;
        return c;
    }
    return NULL;
}

static void *find_image_named(const char *part) {
    if (!g_t[71] || !g_t[73] || !g_t[24] || !g_t[210]) return NULL;
    void *dom = ((void *(*)(void))g_t[71])();
    size_t n = 0;
    void **asms = ((void **(*)(void *, size_t *))g_t[73])(dom, &n);
    for (size_t i = 0; i < n; i++) {
        void *img = ((void *(*)(void *))g_t[24])(asms[i]);
        const char *in = ((const char *(*)(void *))g_t[210])(img);
        if (in && strstr(in, part)) return img;
    }
    return NULL;
}

static void *sys_type_obj(const char *name) {
    if (!name || !g_t[33] || !g_t[45] || !g_t[180] || !g_t[170]) return NULL;
    void *ms = find_image_named("mscorlib");
    if (!ms) ms = find_image_named("System.Private.CoreLib");
    if (!ms) return NULL;
    void *typeCls = ((void *(*)(void *, const char *, const char *))g_t[33])(ms, "System", "Type");
    if (!typeCls) return NULL;
    void *mGetType = ((void *(*)(void *, const char *, int))g_t[45])(typeCls, "GetType", 1);
    if (!mGetType) return NULL;
    uint16_t wbuf[160];
    int wl = 0;
    while (name[wl] && wl < 156) { wbuf[wl] = (uint16_t)(unsigned char)name[wl]; wl++; }
    void *so = ((void *(*)(const uint16_t *, int))g_t[180])(wbuf, wl);
    void *args[1] = { so };
    void *exc = NULL;
    void *t = ((void *(*)(void *, void *, void **, void **))g_t[170])(mGetType, NULL, args, &exc);
    if (!t || exc) { LOGI("npi: GetType(%s) null=%d exc=%p", name, t == NULL, exc); return NULL; }
    return t;
}

static void *g_harvestType = NULL, *g_nhCls = NULL, *g_getInstance = NULL, *g_harvestReqMethod = NULL, *g_interCls = NULL;
static void *g_pickupReq = NULL, *g_handler = NULL;
static void *g_waterFn = NULL, *g_waterBenefit = NULL, *g_heldItemGet = NULL, *g_guidListProto = NULL;
static int g_bagNormal = -1;

static void do_water(unsigned char *pdata, unsigned long long tg) {
    if (!g_waterFn || !g_guidListProto || !g_heldItemGet || g_bagNormal < 0) return;
    void *(*inv)(void *, void *, void **, void **) = (void *(*)(void *, void *, void **, void **))g_t[170];
    void *(*unbox)(void *) = (void *(*)(void *))g_t[161];
    void *hargs[1] = { pdata };
    void *hex = NULL;
    void *hr = inv(g_heldItemGet, NULL, hargs, &hex);
    if (!hr || hex) { LOGI("water: heldItem invoke fail exc=%p", hex); return; }
    unsigned long long itemGuid = *(unsigned long long *)unbox(hr);
    LOGI("water: held hr=%p exc=%p item=%llu", hr, hex, itemGuid);
    if (!itemGuid) { LOGI("water: no held item"); return; }
    int bag = g_bagNormal;
    void *pargs[1] = { &bag };
    void *pex = NULL;
    void *proto = inv(g_guidListProto, NULL, pargs, &pex);
    if (!proto || pex) { LOGI("water: guidList proto fail exc=%p", pex); return; }
    LOGI("water: proto=%p exc=%p", proto, pex);
    void *lcls = ((void *(*)(void *))g_t[157])(proto);
    void *mRange = ((void *(*)(void *, const char *, int))g_t[45])(lcls, "GetRange", 2);
    void *mAdd = ((void *(*)(void *, const char *, int))g_t[45])(lcls, "Add", 1);
    if (!mRange || !mAdd) { LOGI("water: list methods missing range=%p add=%p", mRange, mAdd); return; }
    int zero = 0;
    void *rargs[2] = { &zero, &zero };
    void *rex = NULL;
    void *list = inv(mRange, proto, rargs, &rex);
    if (!list || rex) { LOGI("water: GetRange fail exc=%p", rex); return; }
    LOGI("water: list=%p exc=%p", list, rex);
    unsigned long long tgt = tg;
    void *aargs[1] = { &tgt };
    void *aex = NULL;
    inv(mAdd, list, aargs, &aex);
    LOGI("water: added exc=%p", aex);
    unsigned long long item = itemGuid;
    void *wargs[3] = { pdata, list, &item };
    void *wex = NULL;
    void *wr = inv(g_waterFn, NULL, wargs, &wex);
    LOGI("water: target=%llu item=%llu ret=%p exc=%p", tg, itemGuid, wr, wex);
}

static void *g_pktCls = NULL, *g_getItemsByBag = NULL, *g_dropItem = NULL, *g_lootGet = NULL, *g_lootTypeGet = NULL;
static int g_bagTemporary = -1, g_bagMomentary = -1;

static void dump_class_fields_methods(const char *cname) {
    void *c = find_class_all(cname);
    LOGI("fishd: %s class=%p", cname, c);
    if (!c || !g_t[37] || !g_t[82] || !g_t[85] || !g_t[201] || !g_t[81] || !g_t[90]) return;
    void *it = NULL;
    for (int k = 0; k < 80; k++) {
        void *f = ((void *(*)(void *, void **))g_t[37])(c, &it);
        if (!f) break;
        const char *fn = ((const char *(*)(void *))g_t[82])(f);
        void *ft = ((void *(*)(void *))g_t[85])(f);
        const char *tn = ft ? ((const char *(*)(void *))g_t[201])(ft) : "?";
        int fl = ((int (*)(void *))g_t[81])(f);
        void *v = NULL;
        if (fl & 0x10) ((void (*)(void *, void *))g_t[90])(f, &v);
        LOGI("fishd:   F %s %s %s val=%p", (fl & 0x10) ? "ST" : "IN", tn ? tn : "?", fn ? fn : "?", v);
    }
    if (g_t[43] && g_t[139] && g_t[145]) {
        void *mit = NULL;
        for (int k = 0; k < 120; k++) {
            void *m = ((void *(*)(void *, void **))g_t[43])(c, &mit);
            if (!m) break;
            const char *mn = ((const char *(*)(void *))g_t[139])(m);
            int pc = ((int (*)(void *))g_t[145])(m);
            if (mn) LOGI("fishd:   M %s/%d", mn, pc);
        }
    }
}

static void scan_fishing_state_methods(void) {
    if (!g_t[71] || !g_t[73] || !g_t[24] || !g_t[213] || !g_t[214] || !g_t[43] || !g_t[139] || !g_t[137] || !g_t[201]) return;
    void *dom = ((void *(*)(void))g_t[71])();
    size_t na = 0;
    void **as = ((void **(*)(void *, size_t *))g_t[73])(dom, &na);
    int shown = 0;
    for (size_t ai = 0; ai < na; ai++) {
        void *im = ((void *(*)(void *))g_t[24])(as[ai]);
        size_t cc = ((size_t (*)(void *))g_t[213])(im);
        for (size_t i = 0; i < cc; i++) {
            void *c = ((void *(*)(void *, size_t))g_t[214])(im, i);
            if (!c) continue;
            const char *cn = ((const char *(*)(void *))g_t[46])(c);
            if (!cn) continue;
            void *it = NULL;
            for (int k = 0; k < 200; k++) {
                void *m = ((void *(*)(void *, void **))g_t[43])(c, &it);
                if (!m) break;
                void *rt = ((void *(*)(void *))g_t[137])(m);
                const char *rtn = rt ? ((const char *(*)(void *))g_t[201])(rt) : NULL;
                if (rtn && strstr(rtn, "FishingState")) {
                    const char *mn = ((const char *(*)(void *))g_t[139])(m);
                    if (shown < 40) {
                        LOGI("fsm: %s.%s -> %s", cn, mn ? mn : "?", rtn);
                        shown++;
                    }
                }
            }
        }
    }
    LOGI("fsm: done shown=%d", shown);
}

static void scan_fishing_holders(void) {
    if (!g_t[71] || !g_t[73] || !g_t[24] || !g_t[213] || !g_t[214] || !g_t[37] || !g_t[82] || !g_t[85] || !g_t[201] || !g_t[81] || !g_t[90]) return;
    void *dom = ((void *(*)(void))g_t[71])();
    size_t na = 0;
    void **as = ((void **(*)(void *, size_t *))g_t[73])(dom, &na);
    int hits = 0;
    for (size_t ai = 0; ai < na; ai++) {
        void *im = ((void *(*)(void *))g_t[24])(as[ai]);
        size_t cc = ((size_t (*)(void *))g_t[213])(im);
        for (size_t i = 0; i < cc; i++) {
            void *c = ((void *(*)(void *, size_t))g_t[214])(im, i);
            if (!c) continue;
            const char *cn = ((const char *(*)(void *))g_t[46])(c);
            if (!cn) continue;
            void *it = NULL;
            for (int k = 0; k < 80; k++) {
                void *f = ((void *(*)(void *, void **))g_t[37])(c, &it);
                if (!f) break;
                void *ft = ((void *(*)(void *))g_t[85])(f);
                const char *tn = ft ? ((const char *(*)(void *))g_t[201])(ft) : NULL;
                if (!tn) continue;
                if (strstr(tn, "FishingDragTask") || strstr(tn, "FishingRod")) {
                    const char *fn = ((const char *(*)(void *))g_t[82])(f);
                    int fl = ((int (*)(void *))g_t[81])(f);
                    LOGI("fishh: %s.%s : %s static=%d", cn, fn ? fn : "?", tn, (fl & 0x10) ? 1 : 0);
                    if (fl & 0x10) {
                        void *v = NULL;
                        ((void (*)(void *, void *))g_t[90])(f, &v);
                        LOGI("fishh:   value=%p", v);
                    }
                    hits++;
                }
            }
        }
    }
    LOGI("fishh: hits=%d", hits);
    void *fs = find_class_all("FishingState");
    if (fs) {
        void *it = NULL;
        for (int k = 0; k < 40; k++) {
            void *f = ((void *(*)(void *, void **))g_t[37])(fs, &it);
            if (!f) break;
            if (((int (*)(void *))g_t[81])(f) & 0x10) {
                const char *fn = ((const char *(*)(void *))g_t[82])(f);
                int v = 0;
                ((void (*)(void *, void *))g_t[90])(f, &v);
                LOGI("fishstate: %s=%d", fn ? fn : "?", v);
            }
        }
    }
}

static void do_autodrop(void) {
    if (!g_getItemsByBag || !g_dropItem) return;
    void *(*inv)(void *, void *, void **, void **) = (void *(*)(void *, void *, void **, void **))g_t[170];
    void *(*unbox)(void *) = (void *(*)(void *))g_t[161];
    int bags[2] = { g_bagTemporary, g_bagMomentary };
    for (int bi = 0; bi < 2; bi++) {
        int bag = bags[bi];
        if (bag <= 0) continue;
        void *exc = NULL;
        void *pargs[1] = { &bag };
        void *list = inv(g_getItemsByBag, NULL, pargs, &exc);
        if (!list || exc) continue;
        void *lcls = ((void *(*)(void *))g_t[157])(list);
        void *mCount = ((void *(*)(void *, const char *, int))g_t[45])(lcls, "get_Count", 0);
        void *mItem = ((void *(*)(void *, const char *, int))g_t[45])(lcls, "get_Item", 1);
        if (!mCount || !mItem) continue;
        void *cr = inv(mCount, list, NULL, &exc);
        int n = 0;
        if (cr && !exc) n = *(int *)unbox(cr);
        if (n <= 0) continue;
        for (int i = 0; i < n && i < 6; i++) {
            int idx = i;
            void *args1[1] = { &idx };
            void *iex = NULL;
            void *item = inv(mItem, list, args1, &iex);
            if (!item || iex) continue;
            void *icls = ((void *(*)(void *))g_t[157])(item);
            {
                void *fLock = ((void *(*)(void *, const char *))g_t[42])(icls, "isLock");
                int locked = 0;
                if (fLock) {
                    int off = ((int (*)(void *))g_t[84])(fLock);
                    locked = *(unsigned char *)((char *)item + off) ? 1 : 0;
                }
                void *mEquip = ((void *(*)(void *, const char *, int))g_t[45])(icls, "get_IsTakeOn", 0);
                int equipped = 0;
                if (mEquip) {
                    void *eexc = NULL;
                    void *er = inv(mEquip, item, NULL, &eexc);
                    if (er && !eexc) equipped = *(unsigned char *)unbox(er) ? 1 : 0;
                }
                if (locked || equipped) continue;
            }
            void *mConfig = ((void *(*)(void *, const char *, int))g_t[45])(icls, "get_ConFigID", 0);
            void *mCount2 = ((void *(*)(void *, const char *, int))g_t[45])(icls, "get_Count", 0);
            void *mGuid = ((void *(*)(void *, const char *, int))g_t[45])(icls, "get_GUID", 0);
            unsigned config = 0, cnt = 0;
            unsigned long long guid = 0;
            void *xe = NULL, *xr;
            if (mConfig) { xr = inv(mConfig, item, NULL, &xe); if (xr && !xe) config = *(unsigned *)unbox(xr); }
            xe = NULL;
            if (mCount2) { xr = inv(mCount2, item, NULL, &xe); if (xr && !xe) cnt = *(unsigned *)unbox(xr); }
            xe = NULL;
            if (mGuid) { xr = inv(mGuid, item, NULL, &xe); if (xr && !xe) guid = *(unsigned long long *)unbox(xr); }
            unsigned etype = 0;
            void *lootObj = NULL;
            if (g_lootGet && g_lootTypeGet && config) {
                void *cargs[1] = { &config };
                void *lex = NULL;
                void *loot = inv(g_lootGet, NULL, cargs, &lex);
                if (loot && !lex) {
                    lootObj = loot;
                    static int once = 0;
                    if (!once) {
                        once = 1;
                        void *lc = ((void *(*)(void *))g_t[157])(loot);
                        const char *lcn = ((const char *(*)(void *))g_t[46])(lc);
                        LOGI("drop: loot class=%s", lcn ? lcn : "?");
                        void *itf = NULL;
                        for (int k = 0; k < 24; k++) {
                            void *f = ((void *(*)(void *, void **))g_t[37])(lc, &itf);
                            if (!f) break;
                            const char *fn = ((const char *(*)(void *))g_t[82])(f);
                            LOGI("drop: loot field %s", fn ? fn : "?");
                        }
                    }
                    void *tex = NULL;
                    void *tr = inv(g_lootTypeGet, unbox(loot), NULL, &tex);
                    if (tr && !tex) etype = *(unsigned *)unbox(tr);
                    if (!once || once == 1) {
                        static int tc = 0;
                        if (tc < 3) { tc++; LOGI("drop: type read tr=%p tex=%p etype=%u", tr, tex, etype); }
                    }
                }
            }
            if (!etype) {
                static int c = 0;
                if (c < 12) { c++; LOGI("drop: bag=%d cfg=%u guid=%llu no type loot=%p", bag, config, guid, lootObj); }
                continue;
            }
            int reason = 0;
            void *dargs[4] = { item, &etype, &cnt, &reason };
            void *dex = NULL;
            void *dr = inv(g_dropItem, NULL, dargs, &dex);
            int accepted = 0;
            if (dr && !dex) accepted = *(unsigned char *)unbox(dr) ? 1 : 0;
            LOGI("drop: bag=%d item=%llu config=%u count=%u type=%u accepted=%d reason=%d exc=%p", bag, guid, config, cnt, etype, accepted, reason, dex);
            if (accepted) return;
        }
    }
    static int nc = 0;
    if ((nc++ % 3) == 0) LOGI("drop: scan done, no droppable items");
}
static void do_pickup(unsigned long long tg) {
    if (!g_pickupReq || !g_getInstance) return;
    if (!g_handler) {
        void *hex = NULL;
        void *hs = ((void *(*)(void *, void *, void **, void **))g_t[170])(g_getInstance, NULL, NULL, &hex);
        if (!hs || hex) { LOGI("pickup: no handler exc=%p", hex); return; }
        g_handler = hs;
    }
    unsigned long long picker = g_local_guid;
    bool npc = false;
    void *args[5] = { g_handler, &picker, &npc, &tg, NULL };
    void *exc = NULL;
    void *r = ((void *(*)(void *, void *, void **, void **))g_t[170])(g_pickupReq, NULL, args, &exc);
    LOGI("pickup: target=%llu picker=%llu ret=%p exc=%p", tg, picker, r, exc);
}

static void do_harvest(unsigned long long tg) {
    if (!g_harvestType || !g_nhCls || !g_getInstance || !g_harvestReqMethod) return;
    void *(*unbox)(void *) = (void *(*)(void *))g_t[161];
    void *(*inv)(void *, void *, void **, void **) = (void *(*)(void *, void *, void **, void **))g_t[170];
    void *ms = find_image_named("mscorlib");
    if (!ms) ms = find_image_named("System.Private.CoreLib");
    void *actCls = ms ? ((void *(*)(void *, const char *, const char *))g_t[33])(ms, "System", "Activator") : NULL;
    void *mCreate = actCls ? ((void *(*)(void *, const char *, int))g_t[45])(actCls, "CreateInstance", 1) : NULL;
    if (!mCreate) return;
    void *targ[1] = { g_harvestType };
    void *exc = NULL;
    void *req = inv(mCreate, NULL, targ, &exc);
    if (!req || exc) { LOGI("harv: create failed exc=%p", exc); return; }
    void *rc = ((void *(*)(void *))g_t[157])(req);
    void *fT = ((void *(*)(void *, const char *))g_t[42])(rc, "targetGuid_");
    void *fS = ((void *(*)(void *, const char *))g_t[42])(rc, "sceneId_");
    if (fT) { int o = ((int (*)(void *))g_t[84])(fT); *(unsigned long long *)((char *)req + o) = tg; }
    unsigned sc = 0;
    if (fS && g_interCls) {
        void *msi = ((void *(*)(void *, const char *, int))g_t[45])(g_interCls, "GetSceneIndex", 0);
        if (msi) {
            void *e2 = NULL;
            void *r2 = inv(msi, NULL, NULL, &e2);
            if (r2 && !e2) { sc = *(unsigned *)unbox(r2); *(unsigned *)((char *)req + ((int (*)(void *))g_t[84])(fS)) = sc; }
        }
    }
    void *hex = NULL;
    void *hs = inv(g_getInstance, NULL, NULL, &hex);
    if (!hs || hex) { LOGI("harv: get_instance failed exc=%p", hex); return; }
    void *hargs[3] = { hs, req, NULL };
    void *rex = NULL;
    void *rr = inv(g_harvestReqMethod, NULL, hargs, &rex);
    LOGI("harv: request target=%llu scene=%u ret=%p exc=%p", tg, sc, rr, rex);
}

static void net_probe_init(void) {
    void *t = sys_type_obj("Proto.HarvestPlantReq, Assembly-Common");
    LOGI("npi: HarvestPlantReq type=%p", t);
    if (!t) return;
    g_harvestType = t;
    void *ms = find_image_named("mscorlib");
    if (!ms) ms = find_image_named("System.Private.CoreLib");
    void *actCls = ms ? ((void *(*)(void *, const char *, const char *))g_t[33])(ms, "System", "Activator") : NULL;
    void *mCreate = actCls ? ((void *(*)(void *, const char *, int))g_t[45])(actCls, "CreateInstance", 1) : NULL;
    LOGI("npi: Activator=%p CreateInstance=%p", actCls, mCreate);
    void *req = NULL;
    if (mCreate) {
        void *args[1] = { t };
        void *exc = NULL;
        req = ((void *(*)(void *, void *, void **, void **))g_t[170])(mCreate, NULL, args, &exc);
        LOGI("npi: req=%p exc=%p", req, exc);
    }
    if (req) {
        void *rc = ((void *(*)(void *))g_t[157])(req);
        void *it = NULL;
        for (int k = 0; k < 80; k++) {
            void *f = ((void *(*)(void *, void **))g_t[37])(rc, &it);
            if (!f) break;
            const char *fn = ((const char *(*)(void *))g_t[82])(f);
            void *ft = ((void *(*)(void *))g_t[85])(f);
            const char *tn = ft ? ((const char *(*)(void *))g_t[201])(ft) : "?";
            LOGI("npi: req field %s : %s", fn ? fn : "?", tn ? tn : "?");
        }
    }
    void *nh = find_class_all("NetHandler");
    LOGI("npi: NetHandler cls=%p", nh);
    if (nh) {
        g_nhCls = nh;
        g_getInstance = ((void *(*)(void *, const char *, int))g_t[45])(nh, "get_instance", 0);
        void *f = ((void *(*)(void *, const char *))g_t[42])(nh, "instance");
        if (f) {
            void *h = NULL;
            ((void (*)(void *, void *))g_t[90])(f, &h);
            LOGI("npi: handler=%p", h);
        }
        LOGI("npi: get_instance=%p", g_getInstance);
    }
    void *ne = find_class_all("NetHandleExtension");
    if (ne) {
        g_harvestReqMethod = ((void *(*)(void *, const char *, int))g_t[45])(ne, "Request_HarvestPlantReq", 3);
        LOGI("npi: Request_HarvestPlantReq=%p", g_harvestReqMethod);
        g_pickupReq = ((void *(*)(void *, const char *, int))g_t[45])(ne, "Request_PickUpEntityReq", 5);
        LOGI("npi: Request_PickUpEntityReq=%p", g_pickupReq);
        for (int pc = 2; pc <= 5; pc++) {
            void *m = ((void *(*)(void *, const char *, int))g_t[45])(ne, "Request_PlayerInteractReq", pc);
            if (!m) continue;
            LOGI("npi: Request_PlayerInteractReq/%d = %p", pc, m);
            for (int pi = 0; pi < pc; pi++) {
                void *pt = ((void *(*)(void *, int))g_t[146])(m, pi);
                const char *ptn = pt ? ((const char *(*)(void *))g_t[201])(pt) : "?";
                LOGI("npi:   p%d %s", pi, ptn ? ptn : "?");
            }
        }
    }
    {
        void *farm = find_class_all("Farming");
        if (farm) {
            g_waterFn = ((void *(*)(void *, const char *, int))g_t[45])(farm, "CallWaterToTargets", 3);
            g_waterBenefit = ((void *(*)(void *, const char *, int))g_t[45])(farm, "CanCropBenefitFromWatering", 1);
        }
        void *toolCls = g_img_cs ? ((void *(*)(void *, const char *, const char *))g_t[33])(g_img_cs, "", "Tool") : NULL;
        if (!toolCls) toolCls = find_class_all("Tool");
        LOGI("npi: Tool cls=%p", toolCls);
        if (toolCls) g_heldItemGet = ((void *(*)(void *, const char *, int))g_t[45])(toolCls, "GetCurrentHoldingItemGuid", 1);
        void *pkt = g_img_cs ? ((void *(*)(void *, const char *, const char *))g_t[33])(g_img_cs, "miHoYo.HYG.LuaBridge", "CsPacketModuleUtil") : NULL;
        if (!pkt) pkt = find_class_all("CsPacketModuleUtil");
        LOGI("npi: PacketUtil cls=%p", pkt);
        if (pkt) g_guidListProto = ((void *(*)(void *, const char *, int))g_t[45])(pkt, "GetItemGuidList", 1);
        g_pktCls = pkt;
        if (pkt) {
            g_getItemsByBag = ((void *(*)(void *, const char *, int))g_t[45])(pkt, "GetItemsByBackPackType", 1);
            g_dropItem = ((void *(*)(void *, const char *, int))g_t[45])(pkt, "DropItem", 4);
        }
        {
            void *bagCls2 = find_class_all("BackPackType");
            if (bagCls2) {
                void *fT = ((void *(*)(void *, const char *))g_t[42])(bagCls2, "Temporary");
                void *fM = ((void *(*)(void *, const char *))g_t[42])(bagCls2, "Momentary");
                if (fT) ((void (*)(void *, void *))g_t[90])(fT, &g_bagTemporary);
                if (fM) ((void (*)(void *, void *))g_t[90])(fM, &g_bagMomentary);
                {
                    void *itb = NULL;
                    for (int k = 0; k < 60; k++) {
                        void *fb = ((void *(*)(void *, void **))g_t[37])(bagCls2, &itb);
                        if (!fb) break;
                        if (((int (*)(void *))g_t[81])(fb) & 0x10) {
                            const char *fnb = ((const char *(*)(void *))g_t[82])(fb);
                            int vb = 0;
                            ((void (*)(void *, void *))g_t[90])(fb, &vb);
                            LOGI("npi: bagtype %s=%d", fnb ? fnb : "?", vb);
                        }
                    }
                }
            }
            void *lootCls2 = find_class_all("BEntityCfg");
            if (lootCls2) {
                g_lootGet = ((void *(*)(void *, const char *, int))g_t[45])(lootCls2, "GetLootConfig", 1);
                g_lootTypeGet = ((void *(*)(void *, const char *, int))g_t[45])(lootCls2, "get_type", 0);
            }
        }
        LOGI("npi: drop getItems=%p dropItem=%p bagT=%d bagM=%d lootGet=%p typeGet=%p", g_getItemsByBag, g_dropItem, g_bagTemporary, g_bagMomentary, g_lootGet, g_lootTypeGet);
        void *bagCls = find_class_all("BackPackType");
        if (bagCls) {
            void *f = ((void *(*)(void *, const char *))g_t[42])(bagCls, "Normal");
            if (f) ((void (*)(void *, void *))g_t[90])(f, &g_bagNormal);
        }
        LOGI("npi: water fn=%p benefit=%p held=%p guidList=%p bag=%d", g_waterFn, g_waterBenefit, g_heldItemGet, g_guidListProto, g_bagNormal);
        if (g_waterFn) {
            int pc = ((int (*)(void *))g_t[145])(g_waterFn);
            LOGI("npi: water params=%d", pc);
            for (int pi = 0; pi < pc && pi < 6; pi++) {
                void *pt = ((void *(*)(void *, int))g_t[146])(g_waterFn, pi);
                const char *ptn = pt ? ((const char *(*)(void *))g_t[201])(pt) : "?";
                LOGI("npi: water p%d %s", pi, ptn ? ptn : "?");
            }
        }
    }
    if (ne) {
        void *it = NULL;
        for (int k = 0; k < 2000; k++) {
            void *m = ((void *(*)(void *, void **))g_t[43])(ne, &it);
            if (!m) break;
            const char *n = ((const char *(*)(void *))g_t[139])(m);
            if (n && (strstr(n, "Drop") || strstr(n, "Put") || strstr(n, "Throw") || strstr(n, "Cook") ||
                      strstr(n, "Fish") || strstr(n, "Reel") || strstr(n, "Catch") || strstr(n, "Water") ||
                      strstr(n, "Plant") || strstr(n, "Recipe"))) {
                int pc = ((int (*)(void *))g_t[145])(m);
                LOGI("net2: %s/%d", n, pc);
            }
        }
    }
    {
        void *dom = ((void *(*)(void))g_t[71])();
        size_t na = 0;
        void **as = ((void **(*)(void *, size_t *))g_t[73])(dom, &na);
        int shownf = 0;
        for (size_t ai = 0; ai < na; ai++) {
            void *im = ((void *(*)(void *))g_t[24])(as[ai]);
            size_t cc2 = ((size_t (*)(void *))g_t[213])(im);
            for (size_t i = 0; i < cc2 && shownf < 60; i++) {
                void *c = ((void *(*)(void *, size_t))g_t[214])(im, i);
                if (!c) continue;
                const char *cn = ((const char *(*)(void *))g_t[46])(c);
                if (cn && (strstr(cn, "Fishing") || strstr(cn, "Reel") || strstr(cn, "CatchBeach") || strstr(cn, "BeachCatch"))) {
                    LOGI("fishcls2: %s", cn);
                    shownf++;
                }
            }
        }
        void *dcls = find_class_all("FishingDragTask");
        LOGI("fishcls2: FishingDragTask=%p", dcls);
        if (dcls) {
            void *it = NULL;
            for (int k = 0; k < 120; k++) {
                void *m = ((void *(*)(void *, void **))g_t[43])(dcls, &it);
                if (!m) break;
                const char *mn = ((const char *(*)(void *))g_t[139])(m);
                int pc = ((int (*)(void *))g_t[145])(m);
                if (mn) LOGI("fishm: %s/%d", mn, pc);
            }
        }
    }
    {
        const char *names[] = {"Request_ItemDropToMapReq", "Request_MakeByRecipeReq", "Request_CookRecipeTryReq",
                               "Request_CookwareSwitchReq", "Request_CatchInsectReq"};
        int counts[] = {4, 2, 5, 4, 4};
        for (int i = 0; i < 5; i++) {
            void *m = ((void *(*)(void *, const char *, int))g_t[45])(ne, names[i], counts[i]);
            LOGI("sig: %s/%d = %p", names[i], counts[i], m);
            if (m) {
                for (int pi = 0; pi < counts[i] && pi < 8; pi++) {
                    void *pt = ((void *(*)(void *, int))g_t[146])(m, pi);
                    const char *ptn = pt ? ((const char *(*)(void *))g_t[201])(pt) : "?";
                    LOGI("sig:   p%d %s", pi, ptn ? ptn : "?");
                }
            }
        }
    }
    scan_fishing_state_methods();
    scan_fishing_holders();
    dump_class_fields_methods("FishingRod");
    dump_class_fields_methods("FishingDragTask");
    dump_class_fields_methods("FishingRodObj");
    {
        int found = 0;
        void *fpu = find_class_all("FishingPrivateUtil");
        LOGI("fps: FishingPrivateUtil=%p", fpu);
        if (fpu) {
            void *it = NULL;
            for (int k = 0; k < 800; k++) {
                void *m = ((void *(*)(void *, void **))g_t[43])(fpu, &it);
                if (!m) break;
                const char *n = ((const char *(*)(void *))g_t[139])(m);
                if (!n) continue;
                if (strstr(n, "State") || strstr(n, "Fishing") || strstr(n, "Is") || strstr(n, "Get")) {
                    int pc = ((int (*)(void *))g_t[145])(m);
                    void *rt = ((void *(*)(void *))g_t[137])(m);
                    const char *rtn = rt ? ((const char *(*)(void *))g_t[201])(rt) : "?";
                    LOGI("fps: %s/%d -> %s", n, pc, rtn ? rtn : "?");
                    found++;
                }
            }
        }
        LOGI("fps: found=%d", found);
    }
    {
        void *ec = find_class_all("Entities");
        LOGI("entd: Entities=%p", ec);
        if (ec) {
            void *it = NULL;
            for (int k = 0; k < 400; k++) {
                void *m = ((void *(*)(void *, void **))g_t[43])(ec, &it);
                if (!m) break;
                const char *mn = ((const char *(*)(void *))g_t[139])(m);
                if (mn && (strstr(mn, "GetEntityData") || strstr(mn, "GetPlayerEntity") || strstr(mn, "GetEntityDataWrapper"))) {
                    int pc = ((int (*)(void *))g_t[145])(m);
                    LOGI("entd: %s/%d", mn, pc);
                    for (int pi = 0; pi < pc && pi < 5; pi++) {
                        void *pt = ((void *(*)(void *, int))g_t[146])(m, pi);
                        const char *ptn = pt ? ((const char *(*)(void *))g_t[201])(pt) : "?";
                        LOGI("entd:  p%d %s", pi, ptn ? ptn : "?");
                    }
                }
            }
        }
    }
    if (g_interCls) {
        void *msi = ((void *(*)(void *, const char *, int))g_t[45])(g_interCls, "GetSceneIndex", 0);
        void *e2 = NULL;
        void *r2 = msi ? ((void *(*)(void *, void *, void **, void **))g_t[170])(msi, NULL, NULL, &e2) : NULL;
        int sv = -1;
        if (r2 && !e2) sv = *(int *)((void *(*)(void *))g_t[161])(r2);
        LOGI("npi: GetSceneIndex m=%p ret=%p val=%d exc=%p", msi, r2, sv, e2);
    }
    {
        void *pt = sys_type_obj("Proto.PlayerInteractionParam, Assembly-Common");
        LOGI("npi: PlayerInteractionParam type=%p", pt);
        if (pt && mCreate) {
            void *a[1] = { pt };
            void *e3 = NULL;
            void *o = ((void *(*)(void *, void *, void **, void **))g_t[170])(mCreate, NULL, a, &e3);
            LOGI("npi: param obj=%p exc=%p", o, e3);
            if (o) {
                void *oc = ((void *(*)(void *))g_t[157])(o);
                void *it = NULL;
                for (int k = 0; k < 80; k++) {
                    void *f = ((void *(*)(void *, void **))g_t[37])(oc, &it);
                    if (!f) break;
                    const char *fn = ((const char *(*)(void *))g_t[82])(f);
                    void *ft = ((void *(*)(void *))g_t[85])(f);
                    const char *tn = ft ? ((const char *(*)(void *))g_t[201])(ft) : "?";
                    LOGI("npi: param field %s : %s", fn ? fn : "?", tn ? tn : "?");
                }
            }
        }
        void *et = find_class_all("PlayerInteractionType");
        LOGI("npi: PlayerInteractionType cls=%p", et);
        if (et) {
            void *it = NULL;
            for (int k = 0; k < 200; k++) {
                void *f = ((void *(*)(void *, void **))g_t[37])(et, &it);
                if (!f) break;
                if (((int (*)(void *))g_t[81])(f) & 0x10) {
                    const char *fn = ((const char *(*)(void *))g_t[82])(f);
                    int v = 0;
                    ((void (*)(void *, void *))g_t[90])(f, &v);
                    LOGI("npi: PIT %s=%d", fn ? fn : "?", v);
                }
            }
        }
    }
    if (g_getInstance) {
        void *hex = NULL;
        void *hs = ((void *(*)(void *, void *, void **, void **))g_t[170])(g_getInstance, NULL, NULL, &hex);
        LOGI("npi: handler=%p exc=%p", hs, hex);
        void *mPre = nh ? ((void *(*)(void *, const char *, int))g_t[45])(nh, "PreCheck", 0) : NULL;
        LOGI("npi: PreCheck method=%p", mPre);
        if (hs && !hex && mPre) {
            void *pex = NULL;
            void *pr = ((void *(*)(void *, void *, void **, void **))g_t[170])(mPre, hs, NULL, &pex);
            int pv = -1;
            if (pr && !pex) pv = *(unsigned char *)((void *(*)(void *))g_t[161])(pr) ? 1 : 0;
            LOGI("npi: PreCheck=%d exc=%p", pv, pex);
        }
    }
}

static void scan_proto(void) {
    void *c = find_class_all("HarvestPlantReq");
    LOGI("proto: HarvestPlantReq=%p", c);
    if (c && g_t[37] && g_t[82] && g_t[85] && g_t[201] && g_t[81]) {
        void *it = NULL;
        for (int k = 0; k < 80; k++) {
            void *f = ((void *(*)(void *, void **))g_t[37])(c, &it);
            if (!f) break;
            const char *fn = ((const char *(*)(void *))g_t[82])(f);
            void *ft = ((void *(*)(void *))g_t[85])(f);
            const char *tn = ft ? ((const char *(*)(void *))g_t[201])(ft) : "?";
            LOGI("proto: field %s : %s", fn ? fn : "?", tn ? tn : "?");
        }
    }
    void *nh = find_class_all("NetHandler");
    LOGI("proto: NetHandler=%p", nh);
    if (nh && g_t[43] && g_t[139]) {
        void *it = NULL;
        for (int k = 0; k < 300; k++) {
            void *m = ((void *(*)(void *, void **))g_t[43])(nh, &it);
            if (!m) break;
            const char *mn = ((const char *(*)(void *))g_t[139])(m);
            if (mn && (strstr(mn, "instance") || strstr(mn, "Instance") || strstr(mn, "PreCheck"))) {
                LOGI("proto: NetHandler.%s", mn);
            }
        }
    }
}

static void scan_net(void *img) {
    (void)img;
    void *net = find_class_all("NetHandleExtension");
    LOGI("net: class=%p", net);
    if (!net || !g_t[43] || !g_t[139] || !g_t[145] || !g_t[146] || !g_t[201]) return;
    void *it = NULL;
    for (int k = 0; k < 1500; k++) {
        void *m = ((void *(*)(void *, void **))g_t[43])(net, &it);
        if (!m) break;
        const char *n = ((const char *(*)(void *))g_t[139])(m);
        if (!n) continue;
        if (strstr(n, "Harvest") || strstr(n, "PickUp") || strstr(n, "Interact") || strstr(n, "Plant") || strstr(n, "Water")) {
            int pc = ((int (*)(void *))g_t[145])(m);
            LOGI("net: %s/%d", n, pc);
            if (strstr(n, "Harvest")) {
                for (int pi = 0; pi < pc && pi < 8; pi++) {
                    void *pt = ((void *(*)(void *, int))g_t[146])(m, pi);
                    const char *ptn = pt ? ((const char *(*)(void *))g_t[201])(pt) : "?";
                    LOGI("net:   p%d %s", pi, ptn ? ptn : "?");
                }
            }
        }
    }
}

static void scan_farming(void *img) {
    (void)img;
    if (!g_t[71] || !g_t[73] || !g_t[24] || !g_t[213] || !g_t[214] || !g_t[43] || !g_t[139] || !g_t[145] || !g_t[146] || !g_t[201]) return;
    void *dom = ((void *(*)(void))g_t[71])();
    size_t n = 0;
    void **asms = ((void **(*)(void *, size_t *))g_t[73])(dom, &n);
    for (size_t ai = 0; ai < n; ai++) {
        void *im = ((void *(*)(void *))g_t[24])(asms[ai]);
        const char *in = ((const char *(*)(void *))g_t[210])(im);
        size_t cc = ((size_t (*)(void *))g_t[213])(im);
        for (size_t i = 0; i < cc; i++) {
            void *c = ((void *(*)(void *, size_t))g_t[214])(im, i);
            if (!c) continue;
            const char *cn = ((const char *(*)(void *))g_t[46])(c);
            if (!cn || !strstr(cn, "Farming")) continue;
            if (!strcmp(cn, "Farming") || strstr(cn, "FarmingModule") || strstr(cn, "QuickFarming")) {
                LOGI("farmcls: %s :: %s", in ? in : "?", cn);
            }
            if (!strcmp(cn, "Farming")) {
                void *it = NULL;
                for (int k = 0; k < 400; k++) {
                    void *m = ((void *(*)(void *, void **))g_t[43])(c, &it);
                    if (!m) break;
                    const char *mn = ((const char *(*)(void *))g_t[139])(m);
                    if (!mn) continue;
                    if (strstr(mn, "Harvest") || strstr(mn, "Call") || strstr(mn, "Water")) {
                        int pc = ((int (*)(void *))g_t[145])(m);
                        LOGI("farm: %s/%d", mn, pc);
                        if (strstr(mn, "CallHarvest") || strstr(mn, "HarvestToTarget")) {
                            for (int pi = 0; pi < pc && pi < 8; pi++) {
                                void *pt = ((void *(*)(void *, int))g_t[146])(m, pi);
                                const char *ptn = pt ? ((const char *(*)(void *))g_t[201])(pt) : "?";
                                LOGI("farm:   p%d %s", pi, ptn ? ptn : "?");
                            }
                        }
                    }
                }
            }
        }
    }
}

static void scan_im_getters(void *img) {
    if (!img || !g_t[213] || !g_t[214] || !g_t[43] || !g_t[139] || !g_t[137] || !g_t[201]) return;
    size_t cc = ((size_t (*)(void *))g_t[213])(img);
    void *(*cat)(void *, size_t) = (void *(*)(void *, size_t))g_t[214];
    void *(*gm)(void *, void **) = (void *(*)(void *, void **))g_t[43];
    const char *(*mn)(void *) = (const char *(*)(void *))g_t[139];
    void *(*rt)(void *) = (void *(*)(void *))g_t[137];
    const char *(*tn)(void *) = (const char *(*)(void *))g_t[201];
    int found = 0;
    for (size_t i = 0; i < cc; i++) {
        void *c = cat(img, i);
        if (!c) continue;
        const char *cn = ((const char *(*)(void *))g_t[46])(c);
        if (!cn) continue;
        void *it = NULL;
        for (int k = 0; k < 400; k++) {
            void *m = gm(c, &it);
            if (!m) break;
            void *rtp = rt(m);
            const char *rtn = rtp ? tn(rtp) : NULL;
            if (rtn && strstr(rtn, "InteractionManager")) {
                const char *n = mn(m);
                LOGI("imget: %s.%s -> %s", cn, n ? n : "?", rtn);
                if (++found > 40) return;
            }
        }
    }
    LOGI("imget done found=%d", found);
}

static void *g_fishingRod = NULL, *g_fishingRodObj = NULL, *g_fishingDragTask = NULL;

static void *lua_find_im(void) {
    if (g_imMgr && g_fishingRod) return g_imMgr;
    if (!g_t[71] || !g_t[42] || !g_t[84] || !g_t[157] || !g_t[46]) return NULL;
    static void *ig = NULL;
    if (!ig) ig = find_class_all("InternalGlobals");
    if (!ig) return NULL;
    void *f = ((void *(*)(void *, const char *))g_t[42])(ig, "objectTranslatorPool");
    if (!f) return NULL;
    void *pool = NULL;
    ((void (*)(void *, void *))g_t[90])(f, &pool);
    if (!pool) return NULL;
    void *pc = ((void *(*)(void *))g_t[157])(pool);
    void *ft = ((void *(*)(void *, const char *))g_t[42])(pc, "lastTranslator");
    if (!ft) return NULL;
    void *tr = *(void **)((char *)pool + ((int (*)(void *))g_t[84])(ft));
    if (!tr) return NULL;
    void *tc = ((void *(*)(void *))g_t[157])(tr);
    void *fo = ((void *(*)(void *, const char *))g_t[42])(tc, "objects");
    if (!fo) return NULL;
    void *op = *(void **)((char *)tr + ((int (*)(void *))g_t[84])(fo));
    if (!op) return NULL;
    void *oc = ((void *(*)(void *))g_t[157])(op);
    void *fl = ((void *(*)(void *, const char *))g_t[42])(oc, "list");
    void *fc = ((void *(*)(void *, const char *))g_t[42])(oc, "count");
    if (!fl || !fc) return NULL;
    void *arr = *(void **)((char *)op + ((int (*)(void *))g_t[84])(fl));
    int cnt = *(int *)((char *)op + ((int (*)(void *))g_t[84])(fc));
    if (!arr) return NULL;
    for (int i = 0; i < cnt && i < 60000; i++) {
        void *o = *(void **)((char *)arr + 0x20 + i * 16 + 8);
        if (!o) continue;
        void *c = ((void *(*)(void *))g_t[157])(o);
        const char *cn = ((const char *(*)(void *))g_t[46])(c);
        if (cn && strcmp(cn, "InteractionManager") == 0) {
            if (!g_imMgr) { g_imMgr = o; LOGI("lua4: FOUND IM idx=%d ptr=%p cnt=%d", i, o, cnt); }
        } else if (cn && strcmp(cn, "FishingRod") == 0 && !g_fishingRod) {
            g_fishingRod = o;
            LOGI("lua4: FOUND FishingRod idx=%d ptr=%p cnt=%d", i, o, cnt);
        } else if (cn && strcmp(cn, "FishingRodObj") == 0 && !g_fishingRodObj) {
            g_fishingRodObj = o;
            LOGI("lua4: FOUND FishingRodObj idx=%d ptr=%p cnt=%d", i, o, cnt);
        } else if (cn && strcmp(cn, "FishingDragTask") == 0 && !g_fishingDragTask) {
            g_fishingDragTask = o;
            LOGI("lua4: FOUND FishingDragTask idx=%d ptr=%p cnt=%d", i, o, cnt);
        }
    }
    if (g_imMgr) return g_imMgr;
    {
        int dummy = 0;
    }
    static int lc = 0;
    if (lc < 3) { lc++; LOGI("lua4: scan cnt=%d no IM", cnt); }
    return NULL;
}

static void lua_try_init(void) {
    if (!g_t[71] || !g_t[73] || !g_t[24] || !g_t[213] || !g_t[214] || !g_t[46]) return;
    void *dom = ((void *(*)(void))g_t[71])();
    size_t n = 0;
    void **asms = ((void **(*)(void *, size_t *))g_t[73])(dom, &n);
    void *(*fields_fn)(void *, void **) = (void *(*)(void *, void **))g_t[37];
    const char *(*fname)(void *) = (const char *(*)(void *))g_t[82];
    void *(*ftype)(void *) = (void *(*)(void *))g_t[85];
    const char *(*tname)(void *) = (const char *(*)(void *))g_t[201];
    int (*fflags)(void *) = (int (*)(void *))g_t[81];
    for (size_t ai = 0; ai < n; ai++) {
        void *img = ((void *(*)(void *))g_t[24])(asms[ai]);
        const char *in = ((const char *(*)(void *))g_t[210])(img);
        size_t cc = ((size_t (*)(void *))g_t[213])(img);
        for (size_t i = 0; i < cc; i++) {
            void *c = ((void *(*)(void *, size_t))g_t[214])(img, i);
            if (!c) continue;
            const char *cn = ((const char *(*)(void *))g_t[46])(c);
            if (!cn) continue;
            if (strstr(cn, "ObjectTranslator") || strstr(cn, "LuaEnv") || strstr(cn, "LuaManager") || strstr(cn, "XLua")) {
                LOGI("lua: %s :: %s", in ? in : "?", cn);
                void *it = NULL;
                int k2 = 0;
                for (int k = 0; k < 200 && k2 < 120; k++) {
                    void *f = fields_fn(c, &it);
                    if (!f) break;
                    const char *fn = fname(f);
                    void *ft = ftype(f);
                    const char *tn = ft ? tname(ft) : "?";
                    int fl = fflags(f);
                    if (fn) { LOGI("  LF: %s %s %s", (fl & 0x10) ? "ST" : "IN", tn ? tn : "?", fn); k2++; }
                }
            }
            {
                void *it2 = NULL;
                for (int k = 0; k < 64; k++) {
                    void *f = fields_fn(c, &it2);
                    if (!f) break;
                    int fl = fflags(f);
                    if (!(fl & 0x10)) continue;
                    void *ft = ftype(f);
                    const char *tn = ft ? tname(ft) : NULL;
                    if (tn && (strstr(tn, "LuaEnv") || strstr(tn, "ObjectTranslator") || strstr(tn, "LuaManager"))) {
                        const char *fn = fname(f);
                        LOGI("luaHolder: %s.%s tn=%s", cn, fn ? fn : "?", tn);
                    }
                }
            }
        }
    }
    {
        void *ig = find_class_all("InternalGlobals");
        LOGI("lua2: InternalGlobals=%p", ig);
        if (ig) {
            void *f = ((void *(*)(void *, const char *))g_t[42])(ig, "objectTranslatorPool");
            if (f) {
                void *pool = NULL;
                ((void (*)(void *, void *))g_t[90])(f, &pool);
                LOGI("lua2: pool=%p", pool);
                if (pool) {
                    void *pc = ((void *(*)(void *))g_t[157])(pool);
                    void *ft = ((void *(*)(void *, const char *))g_t[42])(pc, "lastTranslator");
                    if (ft) {
                        int off = ((int (*)(void *))g_t[84])(ft);
                        void *tr = *(void **)((char *)pool + off);
                        LOGI("lua2: translator=%p off=%d", tr, off);
                        if (tr) {
                            void *tc = ((void *(*)(void *))g_t[157])(tr);
                            void *fo = ((void *(*)(void *, const char *))g_t[42])(tc, "objects");
                            if (fo) {
                                int ooff = ((int (*)(void *))g_t[84])(fo);
                                void *pool2 = *(void **)((char *)tr + ooff);
                                LOGI("lua2: objects=%p off=%d", pool2, ooff);
                                if (pool2) {
                                    void *oc = ((void *(*)(void *))g_t[157])(pool2);
                                    {
                                        void *fl = ((void *(*)(void *, const char *))g_t[42])(oc, "list");
                                        void *fc = ((void *(*)(void *, const char *))g_t[42])(oc, "count");
                                        if (fl && fc) {
                                            int o_list = ((int (*)(void *))g_t[84])(fl);
                                            int o_count = ((int (*)(void *))g_t[84])(fc);
                                            void *sarr = *(void **)((char *)pool2 + o_list);
                                            int scount = *(int *)((char *)pool2 + o_count);
                                            LOGI("lua3: slotarr=%p count=%d", sarr, scount);
                                            int shown = 0, found = 0;
                                            for (int i = 0; i < scount && i < 20000; i++) {
                                                void *o = *(void **)((char *)sarr + 0x20 + i * 16 + 8);
                                                if (!o) continue;
                                                void *c = ((void *(*)(void *))g_t[157])(o);
                                                const char *cn = ((const char *(*)(void *))g_t[46])(c);
                                                if (!cn) continue;
                                                if (shown < 8) { LOGI("lua3: obj[%d] %s", i, cn); shown++; }
                                                if (strcmp(cn, "InteractionManager") == 0) {
                                                    g_imMgr = o;
                                                    LOGI("lua3: FOUND InteractionManager idx=%d ptr=%p", i, o);
                                                    found++;
                                                    break;
                                                }
                                            }
                                            LOGI("lua3: search done found=%d mgr=%p", found, g_imMgr);
                                        }
                                    }
                                    void *oit = NULL;
                                    for (int k = 0; k < 40; k++) {
                                        void *ff = fields_fn(oc, &oit);
                                        if (!ff) break;
                                        const char *ffn = fname(ff);
                                        void *fft = ftype(ff);
                                        const char *fftn = fft ? tname(fft) : "?";
                                        LOGI("lua2: ObjectPool field %s : %s", ffn ? ffn : "?", fftn ? fftn : "?");
                                    }
                                    void *tc2 = ((void *(*)(void *))g_t[157])(tr);
                                    void *oit2 = NULL;
                                    int lf = 0;
                                    for (int k = 0; k < 200; k++) {
                                        void *ff2 = fields_fn(tc2, &oit2);
                                        if (!ff2) break;
                                        const char *ffn2 = fname(ff2);
                                        void *fft2 = ftype(ff2);
                                        const char *fftn2 = fft2 ? tname(fft2) : "?";
                                        LOGI("lua2: OT field %s : %s", ffn2 ? ffn2 : "?", fftn2 ? fftn2 : "?");
                                        lf++;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

static void im_try_init(void *img) {
    if (img && g_t[213] && g_t[214] && g_t[46] && g_t[37] && g_t[82] && g_t[85] && g_t[201] && g_t[81] && g_t[90]) {
        size_t cc = ((size_t (*)(void *))g_t[213])(img);
        void *(*cat)(void *, size_t) = (void *(*)(void *, size_t))g_t[214];
        const char *(*cname)(void *) = (const char *(*)(void *))g_t[46];
        void *(*fields_fn)(void *, void **) = (void *(*)(void *, void **))g_t[37];
        const char *(*fname)(void *) = (const char *(*)(void *))g_t[82];
        void *(*ftype)(void *) = (void *(*)(void *))g_t[85];
        const char *(*tname)(void *) = (const char *(*)(void *))g_t[201];
        int (*fflags)(void *) = (int (*)(void *))g_t[81];
        void (*sget)(void *, void *) = (void (*)(void *, void *))g_t[90];
        int hits = 0;
        for (size_t i = 0; i < cc; i++) {
            void *c = cat(img, i);
            if (!c) continue;
            void *it = NULL;
            for (int k = 0; k < 64; k++) {
                void *f = fields_fn(c, &it);
                if (!f) break;
                int fl = fflags(f);
                void *ft = ftype(f);
                const char *tn = ft ? tname(ft) : NULL;
                if (!tn) continue;
                if (strcmp(tn, "miHoYo.HYG.InteractionManager") == 0) {
                    const char *fn = fname(f);
                    LOGI("im3: field %s.%s static=%d", cname(c) ? cname(c) : "?", fn ? fn : "?", (fl & 0x10) ? 1 : 0);
                    hits++;
                }
            }
        }
        LOGI("im3: scan done hits=%d mgr=%p", hits, g_imMgr);
    }
    void *dom = g_t[71] ? ((void *(*)(void))g_t[71])() : NULL;
    if (!dom || !g_t[73] || !g_t[24] || !g_t[210]) return;
    size_t n = 0;
    void **asms = ((void **(*)(void *, size_t *))g_t[73])(dom, &n);
    void *ms = NULL, *core = NULL;
    for (size_t i = 0; i < n; i++) {
        void *img = ((void *(*)(void *))g_t[24])(asms[i]);
        const char *in = ((const char *(*)(void *))g_t[210])(img);
        if (!in) continue;
        if (strstr(in, "mscorlib") || strstr(in, "System.Private.CoreLib")) ms = img;
        if (strstr(in, "UnityEngine.CoreModule")) core = img;
    }
    if (!ms || !core) { LOGI("im2: images ms=%p core=%p", ms, core); return; }
    void *(*cfrom)(void *, const char *, const char *) = (void *(*)(void *, const char *, const char *))g_t[33];
    void *typeCls = cfrom(ms, "System", "Type");
    if (!typeCls) { LOGI("im2: no System.Type"); return; }
    void *(*gmeth)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
    void *mGetType = gmeth(typeCls, "GetType", 1);
    if (!mGetType) { LOGI("im2: no Type.GetType"); return; }
    void *(*snew)(const uint16_t *, int) = (void *(*)(const uint16_t *, int))g_t[180];
    void *(*inv)(void *, void *, void **, void **) = (void *(*)(void *, void *, void **, void **))g_t[170];
    const char *full = "miHoYo.HYG.InteractionManager, Assembly-CSharp";
    uint16_t wbuf[128];
    int wl = 0;
    while (full[wl] && wl < 126) { wbuf[wl] = (uint16_t)(unsigned char)full[wl]; wl++; }
    void *so = snew ? snew(wbuf, wl) : NULL;
    void *args[1] = { so };
    void *exc = NULL;
    void *typeObj = inv(mGetType, NULL, args, &exc);
    LOGI("im2: Type.GetType -> %p exc=%p", typeObj, exc);
    if (!typeObj || exc) return;
    void *uobjCls = cfrom(core, "UnityEngine", "Object");
    if (!uobjCls) { LOGI("im2: no UnityEngine.Object"); return; }
    void *mFind = gmeth(uobjCls, "FindObjectsOfType", 1);
    if (!mFind) { LOGI("im2: no FindObjectsOfType"); return; }
    void *fargs[1] = { typeObj };
    exc = NULL;
    void *arr = inv(mFind, NULL, fargs, &exc);
    if (!arr || exc) {
        void *rcls = cfrom(core, "UnityEngine", "Resources");
        void *mAll = rcls ? gmeth(rcls, "FindObjectsOfTypeAll", 1) : NULL;
        void *exc2 = NULL;
        void *arr2 = mAll ? inv(mAll, NULL, fargs, &exc2) : NULL;
        LOGI("im2: Resources.FindObjectsOfTypeAll=%p arr=%p exc=%p", mAll, arr2, exc2);
        if (arr2 && !exc2) { arr = arr2; exc = NULL; }
    }
    if (!arr || exc) {
        LOGI("im2: FindObjectsOfType arr=%p exc=%p", arr, exc);
        if (exc) {
            void *ec = ((void *(*)(void *))g_t[157])(exc);
            const char *ecn = ((const char *(*)(void *))g_t[46])(ec);
            LOGI("im2: exc class=%s", ecn ? ecn : "?");
            void *mfld = ((void *(*)(void *, const char *))g_t[42])(ec, "message");
            if (mfld) {
                int off = ((int (*)(void *))g_t[84])(mfld);
                void *s = *(void **)((char *)exc + off);
                if (s && g_t[176] && g_t[177]) {
                    int sl = ((int (*)(void *))g_t[176])(s);
                    const uint16_t *ch = ((const uint16_t *(*)(void *))g_t[177])(s);
                    char mb[200];
                    utf16_to_utf8(ch, sl > 60 ? 60 : sl, mb, sizeof(mb));
                    LOGI("im2: exc msg=%s", mb);
                }
            }
        }
        return;
    }
    int len = *(int *)((char *)arr + 0x18);
    LOGI("im2: FindObjectsOfType len=%d", len);
    void **items = (void **)((char *)arr + 0x20);
    for (int i = 0; i < len && i < 32; i++) {
        void *o = items[i];
        if (!o) continue;
        void *c = ((void *(*)(void *))g_t[157])(o);
        const char *cn = ((const char *(*)(void *))g_t[46])(c);
        if (cn && strstr(cn, "InteractionManager")) {
            g_imMgr = o;
            LOGI("im2: MANAGER=%p", o);
            break;
        }
    }
}
static void *g_simPress = NULL, *g_simPhase = NULL, *g_bestSlot = NULL, *g_canInteract = NULL, *g_currentTag = NULL;
static void *g_triggerInter = NULL, *g_tryInter = NULL, *g_currentTarget = NULL;
static void *g_callHarvest = NULL;
static int g_phaseDown = 0, g_phaseUp = 0;
static void *g_interTagFields[8] = {0};
static unsigned g_interTags[8] = {0};
static const char *kInterTagNames[8] = {
    "interaction_avatar_tool_pickflower", "interaction_avatar_tool_harvest",
    "interaction_avatar_tool_harvest_king", "interaction_avatar_tool_pick_dew",
    "interaction_avatar_tool_pick", "interaction_avatar_tool_shake",
    "interaction_avatar_tool_cut", "interaction_avatar_tool_mine"
};
static volatile int g_auto_on = 0;
static volatile float g_auto_dist = 15.0f;
static volatile int g_auto_delay = 200;
/* Auto-drop has its own JNI/state/schedule; never gate it on g_auto_on. */
static volatile int g_autodrop_on = 0;
static volatile int g_autodrop_interval_ms = 3000;
static struct { unsigned char ent[16]; unsigned tag; long long due; int active; } g_press = {{0}, 0, 0, 0};
static struct { unsigned long long guid; long long next; } g_cool[32];
static int g_cool_rr = 0;
static int g_mode_seq = 0;
static unsigned long long g_watch_guid = 0;
static long long g_watch_time = 0;
static int g_watch_mode = 0;
static int g_watch_checked = 0;
static unsigned char g_watch_ent[16];
static unsigned g_watch_tag = 0;

static long long mono_ms(void) {
    return now_ms();
}

static void *g_tagCls = NULL;
static uint32_t g_dumped_cfg[128];
static int g_dumped_n = 0;

static void dump_fish_tags(void *(*invoke)(void *, void *, void **, void **), void *(*unbox)(void *),
                           uint32_t cfg, unsigned char *entc, unsigned long long guid) {
    if (!g_tagCls) return;
    for (int i = 0; i < g_dumped_n; i++) if (g_dumped_cfg[i] == cfg) return;
    if (g_dumped_n < 128) g_dumped_cfg[g_dumped_n++] = cfg;
    void *(*fields_fn)(void *, void **) = (void *(*)(void *, void **))g_t[37];
    const char *(*fname_fn)(void *) = (const char *(*)(void *))g_t[82];
    void (*static_get)(void *, void *) = (void (*)(void *, void *))g_t[90];
    void *it = NULL;
    int found = 0;
    for (int k = 0; k < 4000; k++) {
        void *f = fields_fn(g_tagCls, &it);
        if (!f) break;
        const char *fn = fname_fn(f);
        if (!fn) continue;
        uint32_t tv = 0;
        static_get(f, &tv);
        if (!tv) continue;
        int hit = 0;
        if (g_configHasTag) {
            void *a2[2] = { &cfg, &tv };
            void *ex = NULL;
            void *r = invoke(g_configHasTag, NULL, a2, &ex);
            if (r && !ex && *(unsigned char *)unbox(r)) hit = 1;
        }
        if (!hit && g_qHasTag && entc) {
            void *a2[2] = { entc, &tv };
            void *ex = NULL;
            void *r = invoke(g_qHasTag, NULL, a2, &ex);
            if (r && !ex && *(unsigned char *)unbox(r)) hit = 2;
        }
        if (hit) {
            LOGI("ftag cfg=0x%x guid=%llu %s %s", cfg, guid, hit == 1 ? "CFG" : "ENT", fn);
            found++;
        }
    }
    LOGI("ftag done cfg=0x%x guid=%llu found=%d", cfg, guid, found);
}
#define COLLECT_TAG_N 12
static const char *kCollectTagNames[COLLECT_TAG_N] = {
    "organism_plant_lowplant_flower", "organism_plant_lowplant_flowerplant",
    "organism_plant_crop", "organism_plant_crop_growingcrop", "organism_plant_crop_dyingcrop",
    "sourcematerial", "ingredients", "organism_plant_lowplant_mushroom",
    "organism_plant_lowplant_wildvegetable", "sourcematerial_twig",
    "organism_plant_lowplant_grass", "sourcematerial_fruit"
};
static void *g_collectFields[COLLECT_TAG_N];
static unsigned g_collectTags[COLLECT_TAG_N];
static void *g_fFurniture = NULL, *g_fSpecial = NULL;
static unsigned g_furnitureTag = 0, g_specialTag = 0;

static void ensure_tags(void) {
    void (*static_get)(void *, void *) = (void (*)(void *, void *))g_t[90];
    if (!static_get) return;
    if (g_fFish && !g_fishTag) static_get(g_fFish, &g_fishTag);
    if (g_fBeach && !g_beachTag) static_get(g_fBeach, &g_beachTag);
    if (g_fSealife && !g_sealifeTag) static_get(g_fSealife, &g_sealifeTag);
    if (g_fInsect && !g_insectTag) static_get(g_fInsect, &g_insectTag);
    if (g_fInsectSlot && !g_insectSlotTag) static_get(g_fInsectSlot, &g_insectSlotTag);
    for (int k = 0; k < COLLECT_TAG_N; k++) {
        if (g_collectFields[k] && !g_collectTags[k]) static_get(g_collectFields[k], &g_collectTags[k]);
    }
    for (int a = 0; a < 8; a++) {
        if (g_interTagFields[a] && !g_interTags[a]) static_get(g_interTagFields[a], &g_interTags[a]);
    }
    {
        static int it_log = 0;
        if (!it_log && g_interTags[0]) {
            it_log = 1;
            LOGI("intertags: %x %x %x %x %x %x %x %x", g_interTags[0], g_interTags[1], g_interTags[2], g_interTags[3],
                 g_interTags[4], g_interTags[5], g_interTags[6], g_interTags[7]);
        }
    }
    if (g_fTree && !g_treeTag) g_treeTag = static_tag(g_fTree);
    if (g_fFurniture && !g_furnitureTag) static_get(g_fFurniture, &g_furnitureTag);
    if (g_fSpecial && !g_specialTag) static_get(g_fSpecial, &g_specialTag);
    if (g_fCrare && !g_tagCrare) static_get(g_fCrare, &g_tagCrare);
    if (g_fCrareRare && !g_tagCrareRare) static_get(g_fCrareRare, &g_tagCrareRare);
    if (g_fCrareEpic && !g_tagCrareEpic) static_get(g_fCrareEpic, &g_tagCrareEpic);
    if (g_fCrareLegend && !g_tagCrareLegend) static_get(g_fCrareLegend, &g_tagCrareLegend);
    if (g_fRankBase && !g_tagRankBase) static_get(g_fRankBase, &g_tagRankBase);
    if (g_fRankGolden && !g_tagRankGolden) static_get(g_fRankGolden, &g_tagRankGolden);
    if (g_fRankPurple && !g_tagRankPurple) static_get(g_fRankPurple, &g_tagRankPurple);
    static int logged = 0;
    if (!logged && g_fishTag && g_insectTag) {
        LOGI("tags ready: fish=0x%x beach=0x%x sealife=0x%x insect=0x%x slot=0x%x collect0=0x%x furn=0x%x spec=0x%x rare=%x/%x/%x/%x",
             g_fishTag, g_beachTag, g_sealifeTag, g_insectTag, g_insectSlotTag,
             g_collectTags[0], g_furnitureTag, g_specialTag,
             g_tagCrare, g_tagCrareRare, g_tagCrareEpic, g_tagCrareLegend);
        logged = 1;
    }
}

static void utf16_to_utf8(const uint16_t *s, int n, char *out, int cap) {
    int o = 0;
    for (int i = 0; i < n && o < cap - 4; i++) {
        uint32_t c = s[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n) {
            uint32_t d = s[i + 1];
            if (d >= 0xDC00 && d <= 0xDFFF) {
                c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00);
                i++;
            }
        }
        if (c < 0x80) out[o++] = (char)c;
        else if (c < 0x800) {
            out[o++] = (char)(0xC0 | (c >> 6));
            out[o++] = (char)(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out[o++] = (char)(0xE0 | (c >> 12));
            out[o++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[o++] = (char)(0x80 | (c & 0x3F));
        } else {
            out[o++] = (char)(0xF0 | (c >> 18));
            out[o++] = (char)(0x80 | ((c >> 12) & 0x3F));
            out[o++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[o++] = (char)(0x80 | (c & 0x3F));
        }
    }
    out[o] = 0;
}
static int g_esp_count = -1;
static void *g_mGetMainCam = NULL, *g_mWorldToCam = NULL, *g_mProj = NULL;
static void *g_spherePos = NULL;
static volatile float g_esp_ms = 0.0f;
#define ESP_MAX 96
#define NEAR_MAX 80
static struct { float vx, vy, dist; char kind; char name[40]; unsigned char star, shiny; unsigned long long guid; int fruit; } g_esp_pts[ESP_MAX];
static int g_esp_n = 0;
static pthread_mutex_t g_esp_lock = PTHREAD_MUTEX_INITIALIZER;

static float esp_clip_w(const float *vm, const float *pm, float wx, float wy, float wz, float *vx, float *vy) {
    float world[4] = {wx, wy, wz, 1.0f};
    float camera[4] = {0, 0, 0, 0};
    float clip[4] = {0, 0, 0, 0};
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) camera[r] += vm[r + c * 4] * world[c];
    float depth = -camera[2];
    if (!(depth > 0.01f)) return -1.0f;
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) clip[r] += pm[r + c * 4] * camera[c];
    if (!(clip[3] > 0.000001f)) return -1.0f;
    *vx = clip[0] / clip[3] * 0.5f + 0.5f;
    *vy = clip[1] / clip[3] * 0.5f + 0.5f;
    return depth;
}

static void esp_update(void) {
    if (!g_mGetMgr || !g_mGetAll || !g_invoke || !g_unbox || !g_has_pos) return;
    if (!g_mGetMainCam || !g_mWorldToCam || !g_mProj) return;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    typedef void *(*InvokeFn)(void *, void *, void **, void **);
    InvokeFn invoke = (InvokeFn)g_invoke;
    void *(*unbox)(void *) = (void *(*)(void *))g_unbox;
    void *(*objClass)(void *) = (void *(*)(void *))g_t[157];
    void *(*getMethod)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
    void *exc = NULL;
    void *mgr = invoke(g_mGetMgr, NULL, NULL, &exc);
    if (!mgr || exc) { return; }
    void *list = invoke(g_mGetAll, mgr, NULL, &exc);
    if (!list || exc) { return; }
    void *lcls = objClass(list);
    void *mCount = getMethod(lcls, "get_Count", 0);
    void *mItem = getMethod(lcls, "get_Item", 1);
    if (!mCount || !mItem) return;
    void *cntObj = invoke(mCount, list, NULL, &exc);
    int cnt = (cntObj && !exc) ? *(int *)unbox(cntObj) : -1;
    if (cnt <= 0) { return; }
    g_esp_count = cnt;
    void *cam = invoke(g_mGetMainCam, NULL, NULL, &exc);
    if (!cam || exc) { return; }
    void *vmo = invoke(g_mWorldToCam, cam, NULL, &exc);
    void *pmo = invoke(g_mProj, cam, NULL, &exc);
    if (!vmo || !pmo || exc) { return; }
    const float *vm = (const float *)unbox(vmo);
    const float *pm = (const float *)unbox(pmo);
    float lx = g_last_pos[0], ly = g_last_pos[1], lz = g_last_pos[2];
    float sx[ESP_MAX], sy[ESP_MAX], sd[ESP_MAX];
    char sk[ESP_MAX];
    int sn = 0;
    int maxn = cnt > 1500 ? 1500 : cnt;
    for (int i = 0; i < maxn; i++) {
        int idx = i;
        void *args[1] = { &idx };
        void *eexc = NULL;
        void *eo = invoke(mItem, list, args, &eexc);
        if (!eo || eexc) continue;
        unsigned char *ed = (unsigned char *)unbox(eo);
        float px = 0, py = 0, pz = 0;
        if (!g_qGetRealPos) break;
        void *pargs[1] = { ed };
        void *pexc = NULL;
        void *pv = invoke(g_qGetRealPos, NULL, pargs, &pexc);
        if (!pv || pexc) continue;
        float *f = (float *)unbox(pv);
        px = f[0]; py = f[1]; pz = f[2];
        float dx = px - lx, dy = py - ly, dz = pz - lz;
        float dist = sqrtf(dx * dx + dy * dy + dz * dz);
        if (dist > g_esp_maxdist) continue;
        if (!(px == px) || !(py == py) || !(pz == pz)) continue;
        float cx = px, cy = py, cz = pz;
        if (g_spherePos) {
            float w3[3] = { px, py, pz };
            void *spargs[1] = { w3 };
            void *sexc = NULL;
            void *sv = invoke(g_spherePos, NULL, spargs, &sexc);
            if (sv && !sexc) {
                float *q = (float *)unbox(sv);
                cx = q[0]; cy = q[1]; cz = q[2];
            }
        }
        float vx = 0, vy = 0;
        if (esp_clip_w(vm, pm, cx, cy, cz, &vx, &vy) < 0) continue;
        if (vx < 0 || vx > 1 || vy < 0 || vy > 1) continue;
        char kind = '?';
        bool v = false;
        if (g_qIsPlayer) {
            bool bv = false;
            void *ba[2] = { ed, &bv };
            void *bx = NULL;
            void *r = invoke(g_qIsPlayer, NULL, ba, &bx);
            if (r && !bx && *(unsigned char *)unbox(r)) kind = 'P';
        }
        if (kind == '?' && g_qIsNpc) {
            void *ba[1] = { ed };
            void *bx = NULL;
            void *r = invoke(g_qIsNpc, NULL, ba, &bx);
            if (r && !bx && *(unsigned char *)unbox(r)) kind = 'N';
        }
        if (kind == '?' && g_qIsDrop) {
            void *ba[1] = { ed };
            void *bx = NULL;
            void *r = invoke(g_qIsDrop, NULL, ba, &bx);
            if (r && !bx && *(unsigned char *)unbox(r)) kind = 'D';
        }
        if (kind == '?' && g_qIsGadget) {
            void *ba[1] = { ed };
            void *bx = NULL;
            void *r = invoke(g_qIsGadget, NULL, ba, &bx);
            if (r && !bx && *(unsigned char *)unbox(r)) kind = 'G';
        }
        if (kind == '?') continue;
        if (sn < ESP_MAX) { sx[sn] = vx; sy[sn] = vy; sd[sn] = dist; sk[sn] = kind; sn++; }
        else { (void)v; }
    }
    pthread_mutex_lock(&g_esp_lock);
    g_esp_n = sn;
    for (int i = 0; i < sn; i++) { g_esp_pts[i].vx = sx[i]; g_esp_pts[i].vy = sy[i]; g_esp_pts[i].dist = sd[i]; g_esp_pts[i].kind = sk[i]; }
    pthread_mutex_unlock(&g_esp_lock);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    g_esp_ms = (float)((t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1000000.0);
    LOGI("esp: count=%d shown=%d %.1fms", cnt, sn, (double)g_esp_ms);
}

#define ESP_CACHE_MAX 1024
typedef struct {
    unsigned char ent[16];
    unsigned long long guid;
    unsigned serial;
    float x, y, z;
    float cx, cy, cz;
    char kind;
    unsigned char have_pos;
    unsigned char classified;
    char name[40];
    unsigned char named;
    unsigned char star;
    unsigned char shiny;
    /* ESP-03/07/08/09/10: plant identity and throttled state (ms). */
    unsigned char trait_flower;
    unsigned char trait_crop;
    unsigned char flower_harvested;
    unsigned char crop_growing;
    int fruit_count;       /* tree only, -1 unknown */
    int chop_remaining;    /* tree only, -1 unknown; 0 = fully chopped */
    long long tree_checked;
    long long vis_checked;
} EspEnt;
static EspEnt g_ec[ESP_CACHE_MAX];
static EspEnt g_old[ESP_CACHE_MAX];
static int g_ec_n = 0;
static long long g_aux_bound_ms = 0;
static int g_aux_summary_logged = 0;

/* ---- ESP-03/07/08/09/10: tree and plant state helpers (managed-only) ---- */
static bool esp_entity_tag(const unsigned char ent[16], unsigned tag, bool *out) {
    if (out) *out = false;
    if (!ent || !tag || !g_qHasTag) return false;
    uint32_t tg = tag;
    void *args[2] = { (void *)ent, &tg };
    bool value = false;
    if (!try_call_bool("esp", g_qHasTag, NULL, args, &value)) return false;
    if (out) *out = value;
    return true;
}

static bool esp_entity_config_id(const unsigned char ent[16], uint32_t *out) {
    if (out) *out = 0;
    if (!ent || !g_getConfigId) return false;
    uint32_t cfg = 0;
    /* Entity is a 16-byte value type: instance methods take the raw value as `this`. */
    if (!try_call_u32("esp", g_getConfigId, (void *)ent, NULL, &cfg)) return false;
    if (out) *out = cfg;
    return true;
}

/* 1 = tree, 0 = not a tree, -1 = read failed. Static tree tag first, config tag fallback. */
static int esp_tree_is(const unsigned char ent[16]) {
    if (!g_treeTag) return 0;
    bool has = false;
    if (!esp_entity_tag(ent, g_treeTag, &has)) return -1;
    if (has) return 1;
    uint32_t cfg = 0;
    if (!esp_entity_config_id(ent, &cfg)) return -1;
    if (!cfg) return 0;
    if (!g_configHasTag) return 0;
    uint32_t c = cfg, tg = g_treeTag;
    void *args[2] = { &c, &tg };
    bool match = false;
    if (!try_call_bool("esp", g_configHasTag, NULL, args, &match)) return -1;
    return match ? 1 : 0;
}

static int esp_tree_query_int(const char *mod, void *method, const unsigned char ent[16]) {
    if (!method) return -1;
    void *args[1] = { (void *)ent };
    int value = 0;
    if (!try_call_i32(mod, method, NULL, args, &value)) return -1;
    return value >= 0 ? value : -1;
}

static void esp_tree_refresh(EspEnt *e, long long now) {
    if (!e || e->kind != 'T') return;
    if (!every_ms(&e->tree_checked, now, 250)) return;
    int fruit = esp_tree_query_int("esp-tree", g_treesFruit, e->ent);
    int drops = esp_tree_query_int("esp-tree", g_treesDrop, e->ent);
    if (fruit != e->fruit_count || (drops >= 0 && drops != e->chop_remaining)) {
        LOGI("esp-tree: guid=%llu fruit=%d(was %d) chops=%d(was %d)",
             e->guid, fruit, e->fruit_count, drops, e->chop_remaining);
    }
    e->fruit_count = fruit;
    /* Failed GetDropCount (-1) is unknown, never depletion. */
    if (drops >= 0) e->chop_remaining = drops;
}

/* 250ms (4Hz) flower/crop visibility: harvested flowers and growing crops stay cached but hidden. */
static void esp_plant_visibility_refresh(EspEnt *e, long long now) {
    if (!e || (!e->trait_flower && !e->trait_crop)) return;
    if (!every_ms(&e->vis_checked, now, 250)) return;
    if (e->trait_flower && g_flowerInfo && g_flowerHarvested) {
        unsigned long long guid = e->guid;
        void *args[1] = { &guid };
        void *info = NULL;
        if (try_call("esp-flower", g_flowerInfo, NULL, args, &info) && info) {
            void *cls = g_t[157] ? ((void *(*)(void *))g_t[157])(info) : NULL;
            if (!g_flowerCls || cls == g_flowerCls) {
                bool harvested = false;
                if (try_call_bool("esp-flower", g_flowerHarvested, info, NULL, &harvested)) {
                    unsigned char nv = harvested ? 1 : 0;
                    if (nv != e->flower_harvested) {
                        e->flower_harvested = nv;
                        LOGI("esp-flower: guid=%llu harvested=%d hidden=%d", e->guid, (int)nv, (int)nv);
                    }
                }
            }
        }
    }
    if (e->trait_crop && g_qHasTag) {
        bool known = false, growing = e->crop_growing != 0;
        if (g_collectTags[3]) {
            bool live = false;
            if (esp_entity_tag(e->ent, g_collectTags[3], &live)) { known = true; growing = live; }
        }
        if (g_collectTags[4]) {
            bool live = false;
            if (esp_entity_tag(e->ent, g_collectTags[4], &live)) { known = true; if (live) growing = true; }
        }
        if (known) {
            unsigned char nv = growing ? 1 : 0;
            if (nv != e->crop_growing) {
                e->crop_growing = nv;
                LOGI("esp-crop: guid=%llu growing=%d hidden=%d", e->guid, (int)nv, (int)nv);
            }
        }
    }
}

static bool esp_plant_hidden(const EspEnt *e) {
    return e && ((e->trait_flower && e->flower_harvested) || (e->trait_crop && e->crop_growing));
}

static void auto_collect_tick(void *(*invoke)(void *, void *, void **, void **), void *(*unbox)(void *), void *mPlayer) {
    if (!g_simPress || !g_simPhase || !g_hasSlot || !g_bestSlot) return;
    long long t = mono_ms();
    if (g_watch_guid) {
        if (t - g_watch_time > 2500) {
            g_watch_guid = 0;
        } else if (!g_watch_checked && t - g_watch_time > 1200 && g_canInteract && g_bestSlot) {
            g_watch_checked = 1;
            void *wexc = NULL;
            void *wobj = invoke(mPlayer, NULL, NULL, &wexc);
            if (wobj && !wexc) {
                unsigned char pd2[16];
                memcpy(pd2, unbox(wobj), 16);
                float pos2[3] = { g_last_pos[0], g_last_pos[1], g_last_pos[2] };
                unsigned tg = g_watch_tag;
                void *ia2[4] = { pd2, pos2, g_watch_ent, &tg };
                void *ix2 = NULL;
                void *ir2 = invoke(g_canInteract, NULL, ia2, &ix2);
                int can2 = (ir2 && !ix2) ? (*(unsigned char *)unbox(ir2) ? 1 : 0) : -1;
                int slot2 = -1;
                void *sa2[3] = { pd2, g_watch_ent, &tg };
                void *sx2 = NULL;
                void *sr2 = invoke(g_bestSlot, NULL, sa2, &sx2);
                if (sr2 && !sx2) slot2 = *(int *)unbox(sr2);
                int still2 = 0;
                for (int i = 0; i < g_ec_n; i++) if (g_ec[i].guid == g_watch_guid) { still2 = 1; break; }
                LOGI("auto: watch mode=%d guid=%llu can=%d slot=%d still=%d after %lldms", g_watch_mode, g_watch_guid, can2, slot2, still2, t - g_watch_time);
                if (can2 == 0 || !still2) LOGI("auto: SUCCESS? mode=%d guid=%llu can=%d still=%d", g_watch_mode, g_watch_guid, can2, still2);
                g_watch_guid = 0;
            }
        }
    }
    if (g_press.active) {
        if (t >= g_press.due) {
            unsigned char entc[16];
            memcpy(entc, g_press.ent, 16);
            unsigned tag = g_press.tag;
            int up = g_phaseUp;
            void *upArgs[3] = { entc, &tag, &up };
            void *ex = NULL;
            invoke(g_simPhase, NULL, upArgs, &ex);
            g_press.active = 0;
            LOGI("auto: release tag=0x%x exc=%p", tag, ex);
        }
        return;
    }
    if (!g_auto_on || !g_has_pos) return;
    void *pexc = NULL;
    void *pobj = invoke(mPlayer, NULL, NULL, &pexc);
    if (!pobj || pexc) return;
    unsigned char pdata[16];
    memcpy(pdata, unbox(pobj), 16);
    int best = -1;
    float bestd = 1e9f;
    for (int i = 0; i < g_ec_n; i++) {
        EspEnt *e = &g_ec[i];
        if (!e->have_pos || e->kind == '?') continue;
        if (!(e->kind == 'G' || e->kind == 'D')) continue;
        float dx = e->x - g_last_pos[0], dy = e->y - g_last_pos[1], dz = e->z - g_last_pos[2];
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d > g_auto_dist) continue;
        int skip = 0;
        for (int c = 0; c < 32; c++) if (g_cool[c].guid == e->guid && g_cool[c].next > t) { skip = 1; break; }
        if (skip) continue;
        if (d < bestd) { bestd = d; best = i; }
    }
    if (best < 0) {
        static long long lm = 0;
        long long n2 = mono_ms();
        if (n2 - lm > 3000) {
            lm = n2;
            int gn = 0, dn = 0;
            for (int i = 0; i < g_ec_n; i++) {
                EspEnt *e2 = &g_ec[i];
                if (!e2->have_pos) continue;
                float dx = e2->x - g_last_pos[0], dy = e2->y - g_last_pos[1], dz = e2->z - g_last_pos[2];
                float d = sqrtf(dx * dx + dy * dy + dz * dz);
                if (d <= g_auto_dist) { if (e2->kind == 'G') gn++; else if (e2->kind == 'D') dn++; }
            }
            LOGI("auto: no target (on=%d dist=%.1f ec_n=%d inrange G=%d D=%d)", (int)g_auto_on, (double)g_auto_dist, g_ec_n, gn, dn);
        }
        return;
    }
    EspEnt *e = &g_ec[best];
    unsigned char entc[16];
    memcpy(entc, e->ent, 16);
    if (0 && e->kind == 'G' && g_waterBenefit && g_waterFn) {
        void *bargs[1] = { entc };
        void *bex = NULL;
        void *br = invoke(g_waterBenefit, NULL, bargs, &bex);
        if (br && !bex && *(unsigned char *)unbox(br)) {
            do_water(pdata, e->guid);
            g_cool[g_cool_rr].guid = e->guid;
            g_cool[g_cool_rr].next = t + 1200;
            g_cool_rr = (g_cool_rr + 1) % 32;
            return;
        }
    }
    if ((e->kind == 'D' || e->kind == 'G') && g_pickupReq) {
        do_pickup(e->guid);
        g_cool[g_cool_rr].guid = e->guid;
        g_cool[g_cool_rr].next = t + 1200;
        g_cool_rr = (g_cool_rr + 1) % 32;
        return;
    }
    unsigned chosen = 0;
    if (g_hasSlot) {
        for (int a = 0; a < 8 && !chosen; a++) {
            if (!g_interTags[a]) continue;
            uint32_t tg = g_interTags[a];
            void *ha[2] = { entc, &tg };
            void *hx = NULL;
            void *rr = invoke(g_hasSlot, NULL, ha, &hx);
            if (rr && !hx && *(unsigned char *)unbox(rr)) chosen = g_interTags[a];
        }
    }
    if (!chosen) {
        static long long lmg = 0;
        long long now2 = mono_ms();
        if (now2 - lmg > 2000) { LOGI("auto: no action slot for kind=%c guid=%llu", e->kind, e->guid); lmg = now2; }
        return;
    }
    int slot = -1;
    {
        void *sa[3] = { pdata, entc, &chosen };
        void *sx = NULL;
        void *sr = invoke(g_bestSlot, NULL, sa, &sx);
        if (sr && !sx) slot = *(int *)unbox(sr);
    }
    if (slot < 0) {
        static long long lmS = 0;
        if (t - lmS > 2000) { lmS = t; LOGI("auto: bestSlot<0 kind=%c guid=%llu chosen=0x%x", e->kind, e->guid, chosen); }
    }
    int canOk = -1;
    if (g_canInteract) {
        float pos3[3] = { g_last_pos[0], g_last_pos[1], g_last_pos[2] };
        void *ia[4] = { pdata, pos3, entc, &chosen };
        void *ix = NULL;
        void *ir = invoke(g_canInteract, NULL, ia, &ix);
        if (ir && !ix) canOk = *(unsigned char *)unbox(ir) ? 1 : 0;
        LOGI("auto: canInteract=%d exc=%p", canOk, ix);
    }
    unsigned curTag = 0;
    if (g_currentTag) {
        void *ta[1] = { pdata };
        void *tx = NULL;
        void *tr = invoke(g_currentTag, NULL, ta, &tx);
        if (tr && !tx) curTag = *(uint32_t *)unbox(tr);
    }
    static int g_curlog = 0;
    if (g_curlog < 5) { g_curlog++; LOGI("auto: chosen=0x%x curTag=0x%x slot=%d kind=%c", chosen, curTag, slot, e->kind); }
    unsigned long long curTgt = 0;
    if (g_currentTarget) {
        void *tg0[1] = { pdata };
        void *tx0 = NULL;
        void *tr0 = invoke(g_currentTarget, NULL, tg0, &tx0);
        if (tr0 && !tx0) { unsigned char *d0 = (unsigned char *)unbox(tr0); memcpy(&curTgt, d0, 8); }
    }
    {
        static long long lmc = 0;
        if (t - lmc > 800) {
            lmc = t;
            LOGI("auto: curTarget=%llu curTag=0x%x chosen=0x%x guid=%llu slot=%d can=%d", curTgt, curTag, chosen, e->guid, slot, canOk);
        }
    }
    if (canOk == 0) {
        g_cool[g_cool_rr].guid = e->guid;
        g_cool[g_cool_rr].next = t + 400;
        g_cool_rr = (g_cool_rr + 1) % 32;
        return;
    }
    int mode = g_mode_seq++ % 5;
    g_watch_guid = e->guid;
    g_watch_time = t;
    g_watch_mode = mode;
    memcpy(g_watch_ent, entc, 16);
    g_watch_tag = chosen;
    g_watch_checked = 0;
    g_cool[g_cool_rr].guid = e->guid;
    g_cool[g_cool_rr].next = t + 900;
    g_cool_rr = (g_cool_rr + 1) % 32;
    if (mode == 0 && g_triggerInter) {
        void *ta3[3] = { pdata, entc, &chosen };
        void *tex = NULL;
        void *tret = invoke(g_triggerInter, NULL, ta3, &tex);
        LOGI("auto: mode0 trigger kind=%c guid=%llu dist=%.1f tag=0x%x slot=%d ret=%p exc=%p", e->kind, e->guid, (double)bestd, chosen, slot, tret, tex);
    } else if (mode == 1 && g_tryInter && slot >= 0) {
        void *ta4[4] = { pdata, entc, &chosen, &slot };
        void *tex = NULL;
        void *tret = invoke(g_tryInter, NULL, ta4, &tex);
        int rb = -1;
        if (tret && !tex) rb = *(unsigned char *)unbox(tret) ? 1 : 0;
        LOGI("auto: mode1 tryinteract kind=%c guid=%llu dist=%.1f tag=0x%x slot=%d ret=%p retb=%d exc=%p", e->kind, e->guid, (double)bestd, chosen, slot, tret, rb, tex);
    } else if (mode == 2) {
        int down = g_phaseDown;
        void *da[3] = { entc, &chosen, &down };
        void *dex = NULL;
        invoke(g_simPhase, NULL, da, &dex);
        memcpy(g_press.ent, entc, 16);
        g_press.tag = chosen;
        g_press.due = t + (g_auto_delay > 60 ? g_auto_delay : 60);
        g_press.active = 1;
        LOGI("auto: mode2 phaseDown kind=%c guid=%llu dist=%.1f tag=0x%x slot=%d exc=%p", e->kind, e->guid, (double)bestd, chosen, slot, dex);
    } else if (mode == 3) {
        bool opt = false;
        void *pressArgs[5] = { pdata, entc, &chosen, NULL, &opt };
        void *ex = NULL;
        void *pres = invoke(g_simPress, NULL, pressArgs, &ex);
        memcpy(g_press.ent, entc, 16);
        g_press.tag = chosen;
        g_press.due = t + (g_auto_delay > 60 ? g_auto_delay : 60);
        g_press.active = 1;
        LOGI("auto: mode3 press kind=%c guid=%llu dist=%.1f tag=0x%x slot=%d ret=%p exc=%p", e->kind, e->guid, (double)bestd, chosen, slot, pres, ex);
    } else if (mode == 4) {
        do_harvest(e->guid);
    }
}

/* ============================================================================
 *  Auto hunting: automatic reel, insect-net catching, and sea-hunting (beach)
 * ========================================================================== */
enum { HUNT_FISH = 0, HUNT_INSECT = 1, HUNT_BEACH = 2, HUNT_KINDS = 3 };
static volatile int g_hunt_on[HUNT_KINDS] = {0, 0, 0};
static volatile float g_hunt_dist[HUNT_KINDS] = {18.0f, 15.0f, 15.0f};
static volatile unsigned g_hunt_touch_count = 0, g_hunt_insect_count = 0, g_hunt_beach_count = 0;
static volatile int g_hunt_last_stage = -1;

static int g_hunt_ready = 0;
static void *g_hunt_tryRod = NULL, *g_hunt_rodState = NULL, *g_hunt_rodTouch = NULL, *g_hunt_enumToString = NULL;
static void *g_hunt_catchNet = NULL, *g_hunt_catchBeach = NULL, *g_hunt_beachCatchable = NULL;
static void *g_hunt_heldTool = NULL, *g_hunt_heldMake = NULL;
static void *g_hunt_playAttack = NULL, *g_hunt_entActive = NULL, *g_hunt_entCreated = NULL;
static void *g_hunt_fTagNet = NULL, *g_hunt_fTagPliers = NULL, *g_hunt_fTagRod = NULL;
static unsigned g_hunt_tagNet = 0, g_hunt_tagPliers = 0, g_hunt_tagRod = 0;

/* Capture requests that build GameplayEventData (insect net / sea hunting) use
 * Unity.Collections Allocator.Temp and must run on the Unity engine main
 * thread. nativePump runs on the Android UI thread, which is a different
 * thread in this title, so those requests are queued here and drained from a
 * raw updateFunction injected into Unity's PlayerLoop. */
typedef struct {
    int kind;
    unsigned char player[16];
    unsigned char target[16];
    unsigned long long target_guid;
} HuntMainTask;
static HuntMainTask g_hunt_main_q[4];
static int g_hunt_main_qn = 0;
static pthread_mutex_t g_hunt_main_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile int g_hunt_main_pending = 0;
static volatile int g_hunt_main_ready = 0;
static volatile long long g_hunt_main_last_ms = 0;
static long long g_hunt_main_try_at = 0;
static volatile long long g_hunt_action_until = 0;

/* Defined in the Auto operations section below; used by insect hunting to equip
 * an owned insect net when the player is not already holding one. */
static void autoop_init(void);
static int autoop_equip_tool_ex(const unsigned char pdata[16], unsigned tag,
                                const char *label, int announce);
static int autoop_try_equip_tool(const unsigned char pdata[16], unsigned tag,
                                 const char *label, int announce);

static void *hunt_call(void *method, void *self, void **args, void **exc) {
    if (exc) *exc = NULL;
    if (!g_invoke || !method) return NULL;
    return ((void *(*)(void *, void *, void **, void **))g_invoke)(method, self, args, exc);
}

static long long hunt_now_ms(void) {
    return now_ms();
}

static void hunt_log_every(const char **slot, long long now, long long gap, const char *fmt, ...) {
    if (slot && *slot) {
        long long last = (long long)(intptr_t)*slot;
        if (now - last < gap) return;
        *slot = (const char *)(intptr_t)now;
    }
    va_list ap;
    va_start(ap, fmt);
    __android_log_vprint(ANDROID_LOG_INFO, TAG, fmt, ap);
    va_end(ap);
}

static int hunt_read_cstr(void *so, char *out, int cap) {
    if (!so || !out || cap <= 0 || !g_t[176] || !g_t[177]) return 0;
    int len = ((int (*)(void *))g_t[176])(so);
    const uint16_t *ch = ((const uint16_t *(*)(void *))g_t[177])(so);
    if (!ch || len <= 0) { out[0] = 0; return 0; }
    if (len > cap - 1) len = cap - 1;
    utf16_to_utf8(ch, len, out, cap);
    return 1;
}

static void *hunt_try_methods(void *cls, const char *const *names, int n, int pc) {
    if (!cls || !g_t[45]) return NULL;
    void *(*gm)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
    for (int i = 0; i < n; i++) {
        void *m = gm(cls, names[i], pc);
        if (m) return m;
    }
    return NULL;
}

static int hunt_entity_is_world_target(const unsigned char ent[16]);

/* Runs on the Unity engine main thread every frame via PlayerLoop's raw
 * updateFunction hook. Allocator.Temp is legal here, so GameplayEventData
 * based capture requests can be dispatched safely. */
static void hunt_unity_main_tick(void) {
    g_hunt_main_last_ms = now_ms();
    g_hunt_main_ready = 1;
    for (;;) {
        HuntMainTask t;
        int have = 0;
        pthread_mutex_lock(&g_hunt_main_lock);
        if (g_hunt_main_qn > 0) {
            t = g_hunt_main_q[0];
            g_hunt_main_qn--;
            if (g_hunt_main_qn > 0)
                memmove(&g_hunt_main_q[0], &g_hunt_main_q[1], (size_t)g_hunt_main_qn * sizeof(HuntMainTask));
            have = 1;
        }
        pthread_mutex_unlock(&g_hunt_main_lock);
        if (!have) break;

        void *method = (t.kind == HUNT_INSECT) ? g_hunt_catchNet
                     : (t.kind == HUNT_BEACH) ? g_hunt_catchBeach : NULL;
        int ok = 0;
        void *exc = NULL, *ret = NULL;
        if (method && g_hunt_on[t.kind] && hunt_entity_is_world_target(t.target)) {
            void *args[2] = { t.player, t.target };
            ret = hunt_call(method, NULL, args, &exc);
            if (t.kind == HUNT_INSECT) g_hunt_insect_count++;
            else g_hunt_beach_count++;
            ok = 1;
        }
        LOGI("huntmain: %s target=%llu player=%llu ok=%d exc=%p ret=%p count=%u",
             t.kind == HUNT_INSECT ? "insect" : "beach", t.target_guid,
             (unsigned long long)*(const uint64_t *)t.player, ok, exc, ret,
             t.kind == HUNT_INSECT ? g_hunt_insect_count : g_hunt_beach_count);

        pthread_mutex_lock(&g_hunt_main_lock);
        if (g_hunt_main_qn == 0) g_hunt_main_pending = 0;
        pthread_mutex_unlock(&g_hunt_main_lock);
    }
}

static int hunt_main_post(int kind, const unsigned char pdata[16],
                          const unsigned char entc[16], unsigned long long guid) {
    int ok = 0;
    pthread_mutex_lock(&g_hunt_main_lock);
    if (g_hunt_main_qn < (int)(sizeof(g_hunt_main_q) / sizeof(g_hunt_main_q[0]))) {
        HuntMainTask *t = &g_hunt_main_q[g_hunt_main_qn++];
        t->kind = kind;
        memcpy(t->player, pdata, 16);
        memcpy(t->target, entc, 16);
        t->target_guid = guid;
        g_hunt_main_pending = 1;
        ok = 1;
    }
    pthread_mutex_unlock(&g_hunt_main_lock);
    return ok;
}

/* Installs (or detects) our raw updateFunction in Unity's current PlayerLoop.
 * Uses only metadata-driven field offsets and managed reflection APIs; any
 * mismatch logs and returns 0 instead of guessing memory layouts. */
static int hunt_main_install(long long now) {
    static const char *logslot = NULL;
    if (!g_t[42] || !g_t[84] || !g_t[170] || !g_t[161] || !g_t[157]) {
        hunt_log_every(&logslot, now, 6000, "huntmain: base metadata bindings unavailable");
        return 0;
    }
    void *loopCls = g_img_core ? fc_scan(g_img_core, "UnityEngine.LowLevel", "PlayerLoop", "GetCurrentPlayerLoop") : NULL;
    if (!loopCls) loopCls = find_class_all("PlayerLoop");
    void *sysCls = g_img_core ? fc_scan(g_img_core, "UnityEngine.LowLevel", "PlayerLoopSystem", NULL) : NULL;
    if (!sysCls) sysCls = find_class_all("PlayerLoopSystem");
    if (!loopCls || !sysCls) {
        hunt_log_every(&logslot, now, 6000, "huntmain: PlayerLoop classes missing loop=%p system=%p", loopCls, sysCls);
        return 0;
    }
    void *(*gf)(void *, const char *) = (void *(*)(void *, const char *))g_t[42];
    size_t o_type = 0, o_sub = 0, o_ud = 0, o_uf = 0, o_lc = 0;
    if (!compact_field_offset(gf(sysCls, "type"), &o_type) ||
        !compact_field_offset(gf(sysCls, "subSystemList"), &o_sub) ||
        !compact_field_offset(gf(sysCls, "updateDelegate"), &o_ud) ||
        !compact_field_offset(gf(sysCls, "updateFunction"), &o_uf) ||
        !compact_field_offset(gf(sysCls, "loopConditionFunction"), &o_lc) ||
        o_type != 0 || o_sub != 8 || o_ud != 16 || o_uf != 24 || o_lc != 32) {
        hunt_log_every(&logslot, now, 6000,
                       "huntmain: PlayerLoopSystem layout mismatch %zu/%zu/%zu/%zu/%zu",
                       o_type, o_sub, o_ud, o_uf, o_lc);
        return 0;
    }
    void *getLoop = find_method_exact(loopCls, "GetCurrentPlayerLoop", 1,
                                      "UnityEngine.LowLevel.PlayerLoopSystem", NULL, 0);
    static const char *const loopParam[1] = { "UnityEngine.LowLevel.PlayerLoopSystem" };
    void *setLoop = find_method_exact(loopCls, "SetPlayerLoop", 1, "System.Void", loopParam, 1);
    if (!getLoop || !setLoop) {
        hunt_log_every(&logslot, now, 6000, "huntmain: PlayerLoop methods missing get=%p set=%p", getLoop, setLoop);
        return 0;
    }
    void *ms = find_image_named("mscorlib");
    if (!ms) ms = find_image_named("System.Private.CoreLib");
    if (!ms) ms = find_image_named("CoreLib");
    void *arrCls = ms ? ((void *(*)(void *, const char *, const char *))g_t[33])(ms, "System", "Array") : NULL;
    static const char *const createParams[2] = { "System.Type", "System.Int32" };
    static const char *const copyParams[5] = { "System.Array", "System.Int32", "System.Array",
                                               "System.Int32", "System.Int32" };
    void *arrCreate = arrCls ? find_method_exact(arrCls, "CreateInstance", 1, "System.Array", createParams, 2) : NULL;
    void *arrCopy = arrCls ? find_method_exact(arrCls, "Copy", 1, "System.Void", copyParams, 5) : NULL;
    if (!arrCreate || !arrCopy) {
        hunt_log_every(&logslot, now, 6000, "huntmain: Array helpers missing create=%p copy=%p", arrCreate, arrCopy);
        return 0;
    }

    void *boxed = NULL;
    if (!try_call("hunt-main", getLoop, NULL, NULL, &boxed) || !boxed) {
        hunt_log_every(&logslot, now, 6000, "huntmain: GetCurrentPlayerLoop failed");
        return 0;
    }
    void *data = ((void *(*)(void *))g_t[161])(boxed);
    unsigned char root[40] __attribute__((aligned(16)));
    if (!data) {
        hunt_log_every(&logslot, now, 6000, "huntmain: GetCurrentPlayerLoop unbox failed");
        return 0;
    }
    memcpy(root, data, sizeof(root));
    void *oldSubs = NULL;
    memcpy(&oldSubs, root + o_sub, sizeof(oldSubs));
    if (!oldSubs) {
        hunt_log_every(&logslot, now, 6000, "huntmain: current PlayerLoop has no subSystemList");
        return 0;
    }
    int n = *(int *)((char *)oldSubs + 0x18);
    if (n < 1 || n > 256) {
        hunt_log_every(&logslot, now, 6000, "huntmain: unexpected PlayerLoop subSystemList length=%d", n);
        return 0;
    }
    unsigned char *oldElems = (unsigned char *)oldSubs + 0x20;
    void *callback = (void *)&hunt_unity_main_tick;
    for (int i = 0; i < n; i++) {
        void *uf = NULL;
        memcpy(&uf, oldElems + (size_t)i * 40 + o_uf, sizeof(uf));
        if (uf == callback) {
            hunt_log_every(&logslot, now, 6000,
                           "huntmain: updateFunction already present in PlayerLoop at %d/%d", i, n);
            return 1;
        }
    }
    void *typeObj = g_t[61] ? ((void *(*)(void *))g_t[61])(sysCls) : NULL;
    if (!typeObj) typeObj = sys_type_obj("UnityEngine.LowLevel.PlayerLoopSystem, UnityEngine.CoreModule");
    if (!typeObj) {
        hunt_log_every(&logslot, now, 6000, "huntmain: cannot obtain PlayerLoopSystem Type object");
        return 0;
    }
    int newLen = n + 1;
    void *createArgs[2] = { typeObj, &newLen };
    void *newArr = NULL;
    if (!try_call("hunt-main", arrCreate, NULL, createArgs, &newArr) || !newArr) {
        hunt_log_every(&logslot, now, 6000, "huntmain: Array.CreateInstance failed");
        return 0;
    }
    int zero = 0;
    void *copyArgs[5] = { oldSubs, &zero, newArr, &zero, &n };
    if (!try_call_void("hunt-main", arrCopy, NULL, copyArgs)) {
        hunt_log_every(&logslot, now, 6000, "huntmain: Array.Copy failed");
        return 0;
    }
    unsigned char *newElem = (unsigned char *)newArr + 0x20 + (size_t)n * 40;
    memset(newElem, 0, 40);
    void *elemType = NULL;
    if (n > 0) memcpy(&elemType, oldElems + o_type, sizeof(elemType));
    if (!elemType) elemType = typeObj;
    memcpy(newElem + o_type, &elemType, sizeof(elemType));
    memcpy(newElem + o_uf, &callback, sizeof(callback));
    memcpy(root + o_sub, &newArr, sizeof(newArr));
    void *setArgs[1] = { root };
    if (!try_call_void("hunt-main", setLoop, NULL, setArgs)) {
        hunt_log_every(&logslot, now, 6000, "huntmain: PlayerLoop.SetPlayerLoop failed");
        return 0;
    }
    LOGI("huntmain: PlayerLoop updateFunction installed cb=%p entries=%d->%d arr=%p", callback, n, n + 1, newArr);
    return 1;
}

static void hunt_main_ensure(long long now) {
    if (g_hunt_main_last_ms && now - g_hunt_main_last_ms < 2000) return;
    if (now < g_hunt_main_try_at) return;
    g_hunt_main_try_at = now + 3000;
    hunt_main_install(now);
}

static void hunt_init(void) {
    if (g_hunt_ready) return;
    if (!g_t[45] || !g_t[33] || !g_t[42] || !g_t[90] || !g_t[170] || !g_t[161] || !g_t[46] || !g_t[176] || !g_t[177]) return;
    if (!g_img_cs) return;
    void *util = find_class_all("EDCFF9A3AC2EA124");
    void *rodCls = find_class_all("FishingRod");
    void *netCls = find_class_all("InsectNet");
    void *seaCls = find_class_all("SeaHunting");
    void *creatureCls = find_class_all("Creature");
    void *toolCls = find_class_all("Tool");
    void *(*gm)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
    g_hunt_tryRod = util ? gm(util, "E3799273031C388E", 3) : NULL;
    g_hunt_rodState = rodCls ? gm(rodCls, "get_State", 0) : NULL;
    g_hunt_rodTouch = rodCls ? gm(rodCls, "OnTouch", 0) : NULL;
    {
        /* Exact static signatures: these two methods build managed event data
         * and must never be confused with same-name overloads. */
        static const char *const ent2[2] = { "miHoYo.HYG.Entities.Entity", "miHoYo.HYG.Entities.Entity" };
        g_hunt_catchNet = netCls ? find_method_exact(netCls, "GasSendCatchByNetReq", 1,
                                                     "System.Void", ent2, 2) : NULL;
        g_hunt_catchBeach = seaCls ? find_method_exact(seaCls, "SendSeaHuntingSucceededMsg", 1,
                                                       "System.Void", ent2, 2) : NULL;
    }
    g_hunt_beachCatchable = creatureCls ? gm(creatureCls, "IsBioBeachCatchable", 1) : NULL;
    g_hunt_heldTool = toolCls ? gm(toolCls, "GetCurrentHodingToolEntity", 1) : NULL;
    g_hunt_heldMake = toolCls ? gm(toolCls, "GetCurrentHodingToolMakeGuid", 1) : NULL;
    void *neCls = find_class_all("NetHandleExtension");
    g_hunt_playAttack = neCls ? gm(neCls, "Request_PlayAttackReq", 9) : NULL;
    {
        static const char *const catchReqParams[4] = {
                "miHoYo.HYG.Network.NetHandler", "System.UInt64", "System.UInt64",
                "System.Action<Proto.CatchInsectRsp>" };
        void *req = neCls ? find_method_exact(neCls, "Request_CatchInsectReq", 1,
                                              "System.Void", catchReqParams, 4) : NULL;
        LOGI("huntprobe: Request_CatchInsectReq=%p paramNameFn=%p", req, g_t[151]);
        if (req && g_t[151]) {
            for (int pi = 0; pi < 4; pi++) {
                const char *pn = ((const char *(*)(void *, uint32_t))g_t[151])(req, (uint32_t)pi);
                LOGI("huntprobe: Request_CatchInsectReq param[%d] name=%s", pi, pn ? pn : "?");
            }
        }
        const char *types[2] = { "CatchInsectReq", "CatchInsectRsp" };
        for (int ti = 0; ti < 2; ti++) {
            void *pc = find_class_all(types[ti]);
            const char *pn = (pc && g_t[48]) ? ((const char *(*)(void *))g_t[48])(pc) : "?";
            LOGI("huntprobe: class %s=%p ns=%s", types[ti], pc, pn ? pn : "?");
            if (!pc || !g_t[37] || !g_t[82] || !g_t[85] || !g_t[201]) continue;
            void *it = NULL;
            for (int fi = 0; fi < 50; fi++) {
                void *f = ((void *(*)(void *, void **))g_t[37])(pc, &it);
                if (!f) break;
                const char *fn = ((const char *(*)(void *))g_t[82])(f);
                void *ft = ((void *(*)(void *))g_t[85])(f);
                const char *tn = ft ? ((const char *(*)(void *))g_t[201])(ft) : "?";
                LOGI("huntprobe: %s field[%d] %s : %s", types[ti], fi, fn ? fn : "?", tn ? tn : "?");
            }
        }
    }
    void *entCls = fc_scan(g_img_cs, "miHoYo.HYG.Entities", "Entity", NULL);
    if (!entCls) entCls = find_class_all("Entity");
    if (entCls) {
        static const char *const activeNames[] = { "get_IsActive", "IsActive", "get_isActive" };
        static const char *const createdNames[] = { "get_IsCreatedByServer", "IsCreatedByServer", "get_isCreatedByServer" };
        g_hunt_entActive = hunt_try_methods(entCls, activeNames, 3, 0);
        g_hunt_entCreated = hunt_try_methods(entCls, createdNames, 3, 0);
    }
    void *ms = find_image_named("mscorlib");
    if (!ms) ms = find_image_named("CoreLib");
    void *enumCls = ms ? ((void *(*)(void *, const char *, const char *))g_t[33])(ms, "System", "Enum") : NULL;
    g_hunt_enumToString = enumCls ? gm(enumCls, "ToString", 0) : NULL;

    void *tagCls = g_tagCls;
    if (!tagCls) tagCls = find_class_all("EntityTagTags");
    g_tagCls = tagCls;
    if (tagCls) {
        void *(*gf)(void *, const char *) = (void *(*)(void *, const char *))g_t[42];
        void (*sget)(void *, void *) = (void (*)(void *, void *))g_t[90];
        g_hunt_fTagNet = gf(tagCls, "chandheldtool_handheldtool_tool_insectnet");
        g_hunt_fTagPliers = gf(tagCls, "chandheldtool_handheldtool_tool_pliers");
        g_hunt_fTagRod = gf(tagCls, "chandheldtool_handheldtool_tool_fishingrod");
        if (g_hunt_fTagNet) sget(g_hunt_fTagNet, &g_hunt_tagNet);
        if (g_hunt_fTagPliers) sget(g_hunt_fTagPliers, &g_hunt_tagPliers);
        if (g_hunt_fTagRod) sget(g_hunt_fTagRod, &g_hunt_tagRod);
    }
    g_hunt_ready = 1;
    LOGI("hunt: init tryRod=%p rodState=%p rodTouch=%p enumStr=%p net=%p beach=%p catchable=%p held=%p make=%p playAttack=%p active=%p created=%p tagsNet=0x%x tagsPliers=0x%x tagsRod=0x%x",
         g_hunt_tryRod, g_hunt_rodState, g_hunt_rodTouch, g_hunt_enumToString, g_hunt_catchNet, g_hunt_catchBeach,
         g_hunt_beachCatchable, g_hunt_heldTool, g_hunt_heldMake, g_hunt_playAttack, g_hunt_entActive, g_hunt_entCreated,
         g_hunt_tagNet, g_hunt_tagPliers, g_hunt_tagRod);
}

static int hunt_local_player(unsigned char out[16]) {
    if (!g_mPlayer || !g_invoke || !g_unbox) return 0;
    void *exc = NULL;
    void *po = hunt_call(g_mPlayer, NULL, NULL, &exc);
    if (!po || exc) return 0;
    unsigned char *data = (unsigned char *)((void *(*)(void *))g_unbox)(po);
    if (!data) return 0;
    uint64_t guid = 0;
    memcpy(&guid, data, 8);
    if (!guid) return 0;
    memcpy(out, data, 16);
    return 1;
}

/* Returns 1 when the held tool matches the requested tag (or tag is unknown and a
 * tool is held).  out_has_tool tells the caller whether anything is held at all. */
static int hunt_held_tool_match(const unsigned char pdata[16], unsigned tag,
                                unsigned long long *out_make, int *out_has_tool) {
    if (out_make) *out_make = 0;
    if (out_has_tool) *out_has_tool = 0;
    if (!g_hunt_ready || !g_hunt_heldTool || !g_unbox) return 0;
    void *exc = NULL;
    void *args[1] = { (void *)pdata };
    void *r = hunt_call(g_hunt_heldTool, NULL, args, &exc);
    if (!r || exc) return 0;
    unsigned char *tool = (unsigned char *)((void *(*)(void *))g_unbox)(r);
    if (!tool) return 0;
    unsigned long long tguid = 0;
    memcpy(&tguid, tool, 8);
    if (!tguid) return 0;
    if (out_has_tool) *out_has_tool = 1;
    unsigned long long make = 0;
    if (g_hunt_heldMake) {
        void *margs[1] = { (void *)pdata };
        void *mexc = NULL;
        void *mr = hunt_call(g_hunt_heldMake, NULL, margs, &mexc);
        if (mr && !mexc) make = *(unsigned long long *)((void *(*)(void *))g_unbox)(mr);
    }
    if (out_make) *out_make = make;
    if (!tag) return make ? 1 : 0;
    if (!make) return 0;
    if (g_qHasTag) {
        uint32_t t = tag;
        void *hargs[2] = { tool, &t };
        void *hexc = NULL;
        void *hr = hunt_call(g_qHasTag, NULL, hargs, &hexc);
        if (hr && !hexc && *(unsigned char *)((void *(*)(void *))g_unbox)(hr)) return 1;
    }
    if (g_getConfigId && g_configHasTag) {
        void *cexc = NULL;
        void *cr = hunt_call(g_getConfigId, tool, NULL, &cexc);
        if (cr && !cexc) {
            uint32_t cfg = *(uint32_t *)((void *(*)(void *))g_unbox)(cr);
            if (cfg) {
                uint32_t t = tag;
                void *a[2] = { &cfg, &t };
                void *x = NULL;
                void *rr = hunt_call(g_configHasTag, NULL, a, &x);
                if (rr && !x && *(unsigned char *)((void *(*)(void *))g_unbox)(rr)) return 1;
            }
        }
    }
    return 0;
}

static int hunt_parse_stage(const char *name) {
    static const char *names[11] = { "Unknown", "Idle", "Throw", "Wait", "Touch", "Eat",
                                     "Struggle", "Lose", "Success", "GetEmpty", "Perform" };
    if (!name || !name[0]) return -1;
    for (int i = 0; i < 11; i++) if (strcmp(name, names[i]) == 0) return i;
    return -1;
}

/* Approach and capture parameters.  The destination is placed this far from the
 * creature, toward the player's current position, so the player never lands
 * inside the target entity. */
#define HUNT_REACH_INSECT   2.8f
#define HUNT_REACH_BEACH    2.8f
#define HUNT_REACH_FISH     3.6f
#define HUNT_OFFSET_INSECT  1.15f
#define HUNT_OFFSET_BEACH   1.15f
#define HUNT_OFFSET_FISH    2.60f
#define HUNT_LIFT_FISH      0.50f
#define HUNT_MOVE_TRIES     3
#define HUNT_MOVE_SETTLE_MS 350

typedef struct {
    int active;
    unsigned long long guid;
    unsigned char ent[16];
    long long settle_at;
    int attempts;
} HuntMove;
static HuntMove g_hunt_move[HUNT_KINDS];

static unsigned long long g_hunt_cool_guid[32];
static long long g_hunt_cool_until[32];
static int g_hunt_cool_rr = 0;

static int hunt_is_cooling(unsigned long long guid, long long now) {
    for (int i = 0; i < 32; i++) if (g_hunt_cool_guid[i] == guid && g_hunt_cool_until[i] > now) return 1;
    return 0;
}

static void hunt_reserve(unsigned long long guid, long long now, long long ms) {
    g_hunt_cool_guid[g_hunt_cool_rr] = guid;
    g_hunt_cool_until[g_hunt_cool_rr] = now + ms;
    g_hunt_cool_rr = (g_hunt_cool_rr + 1) % 32;
}

static float hunt_dist_to(const EspEnt *e) {
    float dx = e->x - g_last_pos[0], dy = e->y - g_last_pos[1], dz = e->z - g_last_pos[2];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

static int hunt_entity_is_world_target(const unsigned char ent[16]) {
    if (!g_unbox) return 0;
    if (g_hunt_entActive) {
        void *exc = NULL;
        void *r = hunt_call(g_hunt_entActive, (void *)ent, NULL, &exc);
        if (!r || exc) return 0;
        if (!*(unsigned char *)((void *(*)(void *))g_unbox)(r)) return 0;
    }
    if (g_hunt_entCreated) {
        void *exc = NULL;
        void *r = hunt_call(g_hunt_entCreated, (void *)ent, NULL, &exc);
        if (r && !exc && !*(unsigned char *)((void *(*)(void *))g_unbox)(r)) return 0;
    }
    return 1;
}

static void hunt_approach_point(const EspEnt *e, float offset, float lift, float out[3]) {
    float px = g_last_pos[0], pz = g_last_pos[2];
    float dx = px - e->x, dz = pz - e->z;
    float len = sqrtf(dx * dx + dz * dz);
    if (len < 0.05f) { dx = 1.0f; dz = 0.0f; len = 1.0f; }
    out[0] = e->x + dx / len * offset;
    out[1] = e->y + lift;
    out[2] = e->z + dz / len * offset;
}

/* 1 = Locomotion.TryResolveAndSetPosition accepted, 2 = SetEntityPositionByGuid
 * fallback, 0 = both unavailable/rejected. */
static int hunt_teleport_to(const unsigned char pdata[16], float x, float y, float z, int *used_fallback) {
    if (used_fallback) *used_fallback = 0;
    if (g_teleport) {
        float dest[3] = { x, y, z };
        bool oa = false, ob = false;
        unsigned char placement[128] __attribute__((aligned(16)));
        memset(placement, 0, sizeof(placement));
        void *args[5] = { (void *)pdata, dest, &oa, &ob, placement };
        void *exc = NULL;
        void *r = hunt_call(g_teleport, NULL, args, &exc);
        int ok = (r && !exc) ? (*(unsigned char *)((void *(*)(void *))g_unbox)(r) ? 1 : 0) : 0;
        if (ok) return 1;
    }
    if (g_setPos) {
        unsigned long long guid = 0;
        memcpy(&guid, pdata, 8);
        if (!guid) return 0;
        void *args[4] = { &guid, &x, &y, &z };
        void *exc = NULL;
        hunt_call(g_setPos, NULL, args, &exc);
        if (!exc) {
            if (used_fallback) *used_fallback = 1;
            return 2;
        }
    }
    return 0;
}

/* Move next to e when needed.  Returns 1 when the capture/dispatch radius has
 * been reached, 0 while settling or after issuing a teleport, -1 when all
 * approach attempts were exhausted (caller should reserve a cooldown). */
static int hunt_move_step(int which, long long now, const unsigned char pdata[16], const EspEnt *e,
                          float reach, float offset, float lift, const char *label, const char **logslot) {
    HuntMove *mv = &g_hunt_move[which];
    float d = hunt_dist_to(e);
    if (d <= reach) {
        mv->active = 0;
        return 1;
    }
    if (!mv->active || mv->guid != e->guid) {
        mv->active = 1;
        mv->guid = e->guid;
        memcpy(mv->ent, e->ent, 16);
        mv->attempts = 1;
        float dest[3];
        hunt_approach_point(e, offset, lift, dest);
        int fb = 0;
        int route = hunt_teleport_to(pdata, dest[0], dest[1], dest[2], &fb);
        mv->settle_at = now + HUNT_MOVE_SETTLE_MS;
        LOGI("hunt%s: approach target=%llu dist=%.1f dest=(%.2f,%.2f,%.2f) attempt=1 route=%s",
             label, e->guid, (double)d, (double)dest[0], (double)dest[1], (double)dest[2],
             route == 1 ? "Locomotion" : route == 2 ? "SetPosFallback" : "none");
        if (route == 0 && logslot) hunt_log_every(logslot, now, 3000, "hunt%s: teleport unavailable/rejected", label);
        return 0;
    }
    if (now < mv->settle_at) return 0;
    if (mv->attempts >= HUNT_MOVE_TRIES) {
        mv->active = 0;
        LOGI("hunt%s: approach stalled target=%llu dist=%.1f after %d attempts", label, e->guid, (double)d, mv->attempts);
        return -1;
    }
    mv->attempts++;
    float dest[3];
    hunt_approach_point(e, offset * 0.85f, lift, dest);
    int fb = 0;
    int route = hunt_teleport_to(pdata, dest[0], dest[1], dest[2], &fb);
    mv->settle_at = now + HUNT_MOVE_SETTLE_MS;
    LOGI("hunt%s: approach target=%llu dist=%.1f dest=(%.2f,%.2f,%.2f) attempt=%d route=%s",
         label, e->guid, (double)d, (double)dest[0], (double)dest[1], (double)dest[2], mv->attempts,
         route == 1 ? "Locomotion" : route == 2 ? "SetPosFallback" : "none");
    return 0;
}

/* Direct fish capture: only while the local rod is idle.  Teleports next to the
 * nearest world fish, then issues the game's own RealGetFish attack payload:
 * Request_PlayAttackReq(handler, picker, toolMake, target, 1, 0, false, false, null). */
static void hunt_fish_direct_tick(long long now, const unsigned char pdata[16], int stage) {
    static const char *logslot = NULL;
    HuntMove *mv = &g_hunt_move[HUNT_FISH];
    if (stage != 1) { mv->active = 0; return; }
    if (!g_hunt_ready) return;
    if (!g_getInstance || !g_hunt_playAttack) {
        hunt_log_every(&logslot, now, 6000, "huntfish: direct bindings missing handler=%p playAttack=%p", g_getInstance, g_hunt_playAttack);
        return;
    }
    unsigned long long make = 0;
    int has_tool = 0;
    if (!hunt_held_tool_match(pdata, g_hunt_tagRod, &make, &has_tool) || !make) {
        mv->active = 0;
        hunt_log_every(&logslot, now, 4000, "huntfish: direct capture needs held fishing rod (hasTool=%d make=%llu tag=0x%x)", has_tool, make, g_hunt_tagRod);
        return;
    }
    float maxdist = g_hunt_dist[HUNT_FISH];
    int inrange = 0, best = -1;
    float bestd = 1e9f;
    for (int i = 0; i < g_ec_n; i++) {
        EspEnt *e = &g_ec[i];
        if (!e->have_pos || e->kind != 'F') continue;
        float d = hunt_dist_to(e);
        if (d > maxdist) continue;
        inrange++;
        if (hunt_is_cooling(e->guid, now)) continue;
        if (d < bestd) { bestd = d; best = i; }
    }
    if (best < 0) {
        mv->active = 0;
        if (now - (logslot ? (long long)(intptr_t)logslot : 0) >= 4000 && inrange == 0)
            hunt_log_every(&logslot, now, 4000, "huntfish: direct capture found no F fish within %.0fm (entities=%d)", (double)maxdist, g_ec_n);
        return;
    }
    EspEnt *e = &g_ec[best];
    if (!hunt_entity_is_world_target(e->ent)) {
        hunt_reserve(e->guid, now, 8000);
        if (mv->active && mv->guid == e->guid) mv->active = 0;
        hunt_log_every(&logslot, now, 3000, "huntfish: skip non-world/display fish target=%llu dist=%.1f", e->guid, (double)bestd);
        return;
    }
    int ready = hunt_move_step(HUNT_FISH, now, pdata, e, HUNT_REACH_FISH, HUNT_OFFSET_FISH, HUNT_LIFT_FISH, "fish", &logslot);
    if (ready < 0) { hunt_reserve(e->guid, now, 2500); return; }
    if (ready != 1) return;
    void *hexc = NULL;
    void *handler = hunt_call(g_getInstance, NULL, NULL, &hexc);
    if (!handler || hexc) {
        hunt_log_every(&logslot, now, 4000, "huntfish: NetHandler.get_instance failed exc=%p", hexc);
        return;
    }
    uint64_t picker = *(uint64_t *)pdata;
    uint64_t target = e->guid;
    int32_t operation = 1;      /* Attack_Type used by RealGetFish */
    uint32_t index = 0;
    bool enabled = false, npc = false;
    void *pa[9] = { handler, &picker, &make, &target, &operation, &index, &enabled, &npc, NULL };
    void *exc = NULL;
    void *ret = hunt_call(g_hunt_playAttack, NULL, pa, &exc);
    float dist_now = hunt_dist_to(e);
    hunt_reserve(e->guid, now, 1800);
    mv->active = 0;
    LOGI("huntfish: direct attack player=%llu target=%llu dist=%.1f tool=%llu op=1 exc=%p ret=%p",
         (unsigned long long)picker, (unsigned long long)target, (double)dist_now, (unsigned long long)make, exc, ret);
}

static void hunt_fish_tick(long long now, const unsigned char pdata[16]) {
    static long long next_retry = 0;
    static const char *logslot = NULL;
    static int last_stage = -2, logged_touch = 0;
    static long long eat_since = 0, next_touch = 0;
    static unsigned touch_n = 0;
    static int touch_failed = 0;
    if (!g_hunt_on[HUNT_FISH]) {
        if (last_stage != -2) { last_stage = -2; g_hunt_last_stage = -1; }
        g_hunt_move[HUNT_FISH].active = 0;
        return;
    }
    if (!g_hunt_ready) return;
    if (now < next_retry) return;
    if (!g_hunt_tryRod || !g_hunt_rodState || !g_hunt_rodTouch) {
        next_retry = now + 3000;
        hunt_log_every(&logslot, now, 4000, "huntfish: bindings missing tryRod=%p state=%p touch=%p",
                       g_hunt_tryRod, g_hunt_rodState, g_hunt_rodTouch);
        return;
    }
    void *rod = NULL;
    bool option = false;
    void *rargs[3] = { (void *)pdata, &rod, &option };
    void *rex = NULL;
    hunt_call(g_hunt_tryRod, NULL, rargs, &rex);
    if (!rod || rex) {
        next_retry = now + 1000;
        last_stage = -2; g_hunt_last_stage = -1; eat_since = 0;
        g_hunt_move[HUNT_FISH].active = 0;
        hunt_log_every(&logslot, now, 5000, "huntfish: no local FishingRod (exc=%p), hold the rod and cast", rex);
        return;
    }
    void *sexc = NULL;
    void *so = hunt_call(g_hunt_rodState, rod, NULL, &sexc);
    if (!so || sexc) {
        next_retry = now + 1500;
        g_hunt_move[HUNT_FISH].active = 0;
        hunt_log_every(&logslot, now, 5000, "huntfish: get_State failed exc=%p", sexc);
        return;
    }
    char sname[32];
    sname[0] = 0;
    if (g_hunt_enumToString) {
        void *texc = NULL;
        void *to = hunt_call(g_hunt_enumToString, so, NULL, &texc);
        if (to && !texc) hunt_read_cstr(to, sname, sizeof(sname));
    }
    int stage = hunt_parse_stage(sname);
    if (stage < 0) {
        int raw = *(int *)((void *(*)(void *))g_unbox)(so);
        stage = (raw >= 1 && raw <= 10) ? raw : 0;
        if (last_stage != stage) LOGI("huntfish: state numeric=%d (ToString='%s'), using numeric fallback", raw, sname);
        snprintf(sname, sizeof(sname), "%d", raw);
    }
    if (stage != last_stage) {
        last_stage = stage;
        g_hunt_last_stage = stage;
        eat_since = 0; next_touch = 0; logged_touch = 0;
        LOGI("huntfish: stage=%s(%d) rod=%p", sname, stage, rod);
    }
    if (stage == 5 /* Eat */ || stage == 6 /* Struggle */) {
        g_hunt_move[HUNT_FISH].active = 0;
        if (stage == 5 && eat_since == 0 && next_touch == 0 && logged_touch == 0) eat_since = now;
        if (stage == 5 && next_touch == 0) {
            if (now - eat_since < 100) return; /* short bite delay, like the PC helper */
        }
        if (now >= next_touch) {
            if (touch_failed && now < next_retry) return;
            void *iexc = NULL;
            hunt_call(g_hunt_rodTouch, rod, NULL, &iexc);
            next_touch = now + 100;
            touch_n++; g_hunt_touch_count = touch_n;
            if (iexc) {
                touch_failed = 1; next_retry = now + 1000;
                LOGI("huntfish: OnTouch exc=%p; backing off", iexc);
            } else {
                touch_failed = 0;
                if (!logged_touch || (touch_n % 20) == 0)
                    LOGI("huntfish: OnTouch #%u during %s", touch_n, sname);
                logged_touch = 1;
            }
        }
    } else {
        eat_since = 0; next_touch = 0; logged_touch = 0;
        if (stage == 1 /* Idle */) hunt_fish_direct_tick(now, pdata, stage);
        else g_hunt_move[HUNT_FISH].active = 0;
    }
}

/* Fully hands-free insect hunting: when the player is not holding the insect
 * net, look up an owned net by its gameplay tag and ask the game to equip it.
 * Attempts are throttled so each tool-switch has time to reach the server and
 * update the held-tool state read by hunt_held_tool_match(). */
static int hunt_auto_equip_net(const unsigned char pdata[16], long long now) {
    static long long next_try = 0;
    static const char *logslot = NULL;
    if (!g_hunt_tagNet) {
        hunt_log_every(&logslot, now, 6000, "huntinsect: net tag unavailable, cannot auto-equip");
        return 0;
    }
    if (now < next_try) return 0;
    next_try = now + 2500;
    int ok = autoop_try_equip_tool(pdata, g_hunt_tagNet, "\u6355\u866b\u7f51", 0);
    LOGI("huntinsect: auto-equip net ok=%d tag=0x%x", ok, g_hunt_tagNet);
    if (!ok) {
        hunt_log_every(&logslot, now, 4000,
                       "huntinsect: auto-equip failed (no owned net / bindings missing / call rejected) tag=0x%x",
                       g_hunt_tagNet);
    }
    return ok;
}

static void hunt_creature_tick(int which, long long now, const unsigned char pdata[16]) {
    static const char *logslot[HUNT_KINDS] = { NULL, NULL, NULL };
    const char want = (which == HUNT_INSECT) ? 'I' : 'B';
    const char *label = (which == HUNT_INSECT) ? "insect" : "beach";
    if (!g_hunt_on[which]) return;
    if (!g_hunt_ready) return;
    /* One capture at a time: never teleport away to the next creature while
     * the previous request is queued, executing, or awaiting its response. */
    if (g_hunt_main_pending || now < g_hunt_action_until) return;
    void *method = (which == HUNT_INSECT) ? g_hunt_catchNet : g_hunt_catchBeach;
    unsigned tag = (which == HUNT_INSECT) ? g_hunt_tagNet : g_hunt_tagPliers;
    if (!method) {
        hunt_log_every(&logslot[which], now, 6000, "hunt%s: managed method missing", label);
        return;
    }
    if (!g_hunt_main_ready || !g_hunt_main_last_ms || now - g_hunt_main_last_ms > 2000) {
        hunt_log_every(&logslot[which], now, 5000,
                       "hunt%s: Unity main-thread dispatcher not ready; capture skipped", label);
        return;
    }
    float maxdist = g_hunt_dist[which];
    long long last = logslot[which] ? (long long)(intptr_t)logslot[which] : 0;
    int inrange = 0;
    float bestd = 1e9f;
    int best = -1;
    for (int i = 0; i < g_ec_n; i++) {
        EspEnt *e = &g_ec[i];
        if (!e->have_pos || e->kind != want) continue;
        float dx = e->x - g_last_pos[0], dy = e->y - g_last_pos[1], dz = e->z - g_last_pos[2];
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d > maxdist) continue;
        inrange++;
        if (hunt_is_cooling(e->guid, now)) continue;
        if (d < bestd) { bestd = d; best = i; }
    }
    if (best < 0) {
        if (now - last >= 4000) {
            logslot[which] = (const char *)(intptr_t)now;
            if (inrange == 0) LOGI("hunt%s: no %c target within %.0fm (entities=%d)", label, want, (double)maxdist, g_ec_n);
            else LOGI("hunt%s: %d target(s) cooling down", label, inrange);
        }
        return;
    }
    EspEnt *e = &g_ec[best];
    unsigned char entc[16];
    memcpy(entc, e->ent, 16);
    unsigned long long make = 0;
    int has_tool = 0;
    int match = hunt_held_tool_match(pdata, tag, &make, &has_tool);
    if (!match) {
        if (which == HUNT_INSECT) {
            /* Hands-free mode: try to switch to an owned insect net, then wait
             * for the held tool to update before moving or sending the request. */
            int equip = hunt_auto_equip_net(pdata, now);
            if (now - last >= 3000) {
                logslot[which] = (const char *)(intptr_t)now;
                LOGI("huntinsect: net not held (hasTool=%d make=%llu tag=0x%x) autoEquip=%d target=%llu dist=%.1f",
                     has_tool, make, tag, equip, e->guid, (double)bestd);
            }
            return;
        }
        if (now - last >= 3000) {
            logslot[which] = (const char *)(intptr_t)now;
            LOGI("hunt%s: need held %s (hasTool=%d make=%llu tag=0x%x) target=%llu dist=%.1f",
                 label, which == HUNT_INSECT ? "insect net" : "pliers", has_tool, make, tag, e->guid, (double)bestd);
        }
        return;
    }
    if (!hunt_entity_is_world_target(entc)) {
        hunt_reserve(e->guid, now, 8000);
        if (g_hunt_move[which].active && g_hunt_move[which].guid == e->guid) g_hunt_move[which].active = 0;
        if (now - last >= 3000) {
            logslot[which] = (const char *)(intptr_t)now;
            LOGI("hunt%s: skip inactive/client-only target=%llu dist=%.1f", label, e->guid, (double)bestd);
        }
        return;
    }
    if (which == HUNT_BEACH && g_hunt_beachCatchable) {
        void *cargs[1] = { entc };
        void *cexc = NULL;
        void *cr = hunt_call(g_hunt_beachCatchable, NULL, cargs, &cexc);
        int catchable = (cr && !cexc) ? (*(unsigned char *)((void *(*)(void *))g_unbox)(cr) ? 1 : 0) : 0;
        if (!catchable) {
            hunt_reserve(e->guid, now, 1500);
            if (now - last >= 3000) {
                logslot[which] = (const char *)(intptr_t)now;
                LOGI("huntbeach: target=%llu not catchable now (cr=%p exc=%p)", e->guid, cr, cexc);
            }
            return;
        }
    }
    float reach = (which == HUNT_INSECT) ? HUNT_REACH_INSECT : HUNT_REACH_BEACH;
    float offset = (which == HUNT_INSECT) ? HUNT_OFFSET_INSECT : HUNT_OFFSET_BEACH;
    int ready = hunt_move_step(which, now, pdata, e, reach, offset, 0.0f, label, &logslot[which]);
    if (ready < 0) { hunt_reserve(e->guid, now, 2500); return; }
    if (ready != 1) return;
    float dist_now = hunt_dist_to(e);
    if (!hunt_main_post(which, pdata, entc, e->guid)) {
        hunt_reserve(e->guid, now, 2500);
        hunt_log_every(&logslot[which], now, 3000, "hunt%s: main-thread queue full target=%llu", label, e->guid);
        return;
    }
    g_hunt_action_until = now + 2200;
    hunt_reserve(e->guid, now, 2200);
    logslot[which] = (const char *)(intptr_t)now;
    LOGI("hunt%s: queued on Unity main target=%llu dist=%.1f tool=%llu", label, e->guid, (double)dist_now, make);
}

static void hunt_tick(void) {
    long long now = hunt_now_ms();
    if (!g_hunt_on[HUNT_FISH] && !g_hunt_on[HUNT_INSECT] && !g_hunt_on[HUNT_BEACH]) return;
    if (!g_invoke || !g_unbox) return;
    hunt_init();
    if (g_hunt_on[HUNT_INSECT] || g_hunt_on[HUNT_BEACH]) hunt_main_ensure(now);
    unsigned char pdata[16];
    if (!hunt_local_player(pdata)) return;
    if (g_hunt_on[HUNT_FISH]) hunt_fish_tick(now, pdata);
    if (g_hunt_on[HUNT_INSECT]) hunt_creature_tick(HUNT_INSECT, now, pdata);
    if (g_hunt_on[HUNT_BEACH]) hunt_creature_tick(HUNT_BEACH, now, pdata);
}

/* ============================================================================
 * Auto operations (AUTOOP): main-thread scheduler driven by nativePump.
 * Targets come from the ESP cache:
 *   trees   kind='T' and chop_remaining != 0
 *   flowers kind='G' trait_flower, fresh FlowerEntityInfo.IsHarvested == false
 *   crops   kind='G' trait_crop, neither growingcrop nor dyingcrop
 * Actions use the game's own entry points:
 *   trees   Axe.AttackTreeToServer(player, target)
 *   flowers Request_PlayAttackReq(handler, player, 0, target, 12, 0, true, false, null)
 *   crops   Interaction.SimulateButtonPress(harvest) + SimulateButtonPhase(ShortUp)
 * All results are UNCONFIRMED until entity/state readback changes.
 * ========================================================================== */
#define AUTOOP_TREE   1
#define AUTOOP_FLOWER 2
#define AUTOOP_CROP   4
#define AUTOOP_MASK_ALL (AUTOOP_TREE | AUTOOP_FLOWER | AUTOOP_CROP)
#define AUTOOP_COOL_N 32

static volatile int g_autoop_on = 0;
static volatile int g_autoop_mask = AUTOOP_MASK_ALL;
static volatile float g_autoop_dist = 20.0f;
static volatile int g_autoop_auto_tool = 1;
static char g_autoop_status_buf[192] = "\u81ea\u52a8\u4f5c\u4e1a\u672a\u542f\u7528";
static pthread_mutex_t g_autoop_status_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_autoop_ready = 0;
static long long g_autoop_retry_init = 0;
static void *g_autoop_attackTree = NULL, *g_autoop_attackMine = NULL;
static void *g_autoop_equipTool = NULL, *g_autoop_firstMake = NULL, *g_autoop_cfgIdsByTag = NULL;
static void *g_autoop_setRotation = NULL;
static void *g_autoop_listCls = NULL, *g_autoop_listCountM = NULL, *g_autoop_listItemM = NULL;
static unsigned g_autoop_tagAxe = 0;
static long long g_autoop_next_action = 0, g_autoop_next_log = 0, g_autoop_tool_retry = 0;
static long long g_autoop_no_axe_until = 0;
static int g_autoop_last_counts[3] = {0, 0, 0};
static struct { unsigned long long guid; long long until; } g_autoop_cool[AUTOOP_COOL_N];
static int g_autoop_cool_rr = 0;

typedef struct {
    int active;
    unsigned long long guid;
    unsigned serial;
    long long ready_at;
    int phase;
} AutoopFocus;
static AutoopFocus g_autoop_focus = {0, 0, 0, 0, 0};

typedef struct {
    unsigned long long guid;
    unsigned serial;
    int tries;
    long long next_try;
} AutoopMove;
static AutoopMove g_autoop_move = {0, 0, 0, 0};

typedef struct {
    int active;
    unsigned char ent[16];
    unsigned tag;
    long long release_at;
} AutoopPress;
static AutoopPress g_autoop_press = {0, {0}, 0, 0};

static void autoop_status_set(const char *s) {
    if (!s) return;
    pthread_mutex_lock(&g_autoop_status_lock);
    snprintf(g_autoop_status_buf, sizeof(g_autoop_status_buf), "%s", s);
    pthread_mutex_unlock(&g_autoop_status_lock);
}

static void autoop_statusf(const char *fmt, ...) {
    char b[192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    autoop_status_set(b);
}

static int autoop_cooling(unsigned long long guid, long long now) {
    for (int i = 0; i < AUTOOP_COOL_N; i++)
        if (g_autoop_cool[i].guid == guid && g_autoop_cool[i].until > now) return 1;
    return 0;
}

static void autoop_reserve(unsigned long long guid, long long now, long long ms) {
    if (!guid) return;
    g_autoop_cool[g_autoop_cool_rr].guid = guid;
    g_autoop_cool[g_autoop_cool_rr].until = now + ms;
    g_autoop_cool_rr = (g_autoop_cool_rr + 1) % AUTOOP_COOL_N;
}

static float autoop_dist_to(const EspEnt *e) {
    float dx = e->x - g_last_pos[0], dy = e->y - g_last_pos[1], dz = e->z - g_last_pos[2];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

static void autoop_init(void) {
    if (g_autoop_ready) return;
    if (!g_t[45] || !g_t[42] || !g_t[90] || !g_t[170] || !g_t[161] || !g_invoke || !g_unbox) return;
    hunt_init();
    void *(*gm)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
    void *axeCls = find_class_all("Axe");
    if (axeCls) {
        static const char *const ent2[2] = { "miHoYo.HYG.Entities.Entity", "miHoYo.HYG.Entities.Entity" };
        g_autoop_attackTree = find_method_exact(axeCls, "AttackTreeToServer", 1, "System.Void", ent2, 2);
        if (!g_autoop_attackTree) g_autoop_attackTree = gm(axeCls, "AttackTreeToServer", 2);
        g_autoop_attackMine = find_method_exact(axeCls, "AttackMineToServer", 1, "System.Void", ent2, 2);
        if (!g_autoop_attackMine) g_autoop_attackMine = gm(axeCls, "AttackMineToServer", 2);
    }
    void *toolCls = find_class_all("Tool");
    if (toolCls) {
        g_autoop_equipTool = gm(toolCls, "EquipToolByMakeGuid", 2);
        g_autoop_firstMake = gm(toolCls, "GetFirstToolMakeIdByConfigId", 2);
    }
    void *pkt = find_class_all("CsPacketModuleUtil");
    if (pkt) g_autoop_cfgIdsByTag = gm(pkt, "GetItemCfgIdsByTag", 1);
    void *uiCls = g_img_cs ? fc_scan(g_img_cs, "miHoYo.HYG.UI", "CsUIUtil", "GetFlowerInfoByGuid") : NULL;
    if (!uiCls) uiCls = find_class_all("CsUIUtil");
    if (uiCls) {
        static const char *const rotParams[5] = {
                "System.UInt64", "System.Single", "System.Single", "System.Single", "System.Single" };
        g_autoop_setRotation = find_method_exact(uiCls, "SetEntityRotationByGuid", 1, "System.Void", rotParams, 5);
        if (!g_autoop_setRotation) g_autoop_setRotation = gm(uiCls, "SetEntityRotationByGuid", 5);
    }
    void *tagCls = g_tagCls ? g_tagCls : find_class_all("EntityTagTags");
    if (tagCls) {
        void *f = ((void *(*)(void *, const char *))g_t[42])(tagCls, "chandheldtool_handheldtool_tool_axe");
        if (f) {
            uint32_t v = 0;
            ((void (*)(void *, void *))g_t[90])(f, &v);
            g_autoop_tagAxe = v;
        }
    }
    g_autoop_ready = 1;
    LOGI("autoop: init attackTree=%p attackMine=%p equip=%p firstMake=%p cfgIds=%p setRot=%p axeTag=0x%x simPress=%p simPhase=%p phases=%d/%d cutTag=0x%x harvestTag=0x%x kingTag=0x%x playAttack=%p",
         g_autoop_attackTree, g_autoop_attackMine, g_autoop_equipTool, g_autoop_firstMake,
         g_autoop_cfgIdsByTag, g_autoop_setRotation, g_autoop_tagAxe, g_simPress, g_simPhase,
         g_phaseDown, g_phaseUp, g_interTags[6], g_interTags[1], g_interTags[2], g_hunt_playAttack);
}

/* Returns 1 when a matching tool is held, 0 not held / failed. */
static int autoop_held_is(const unsigned char pdata[16], unsigned tag, unsigned long long *out_make, int *out_has) {
    unsigned long long make = 0;
    int has = 0;
    int ok = hunt_held_tool_match(pdata, tag, &make, &has);
    if (out_make) *out_make = make;
    if (out_has) *out_has = has;
    return ok && make;
}

/* Looks up owned tool configs by gameplay tag and equips the first usable one.
 * announce=1 also publishes UI status for the Auto operations card; insect
 * hunting passes 0 so it does not overwrite unrelated AutoOps status text. */
static int autoop_equip_tool_ex(const unsigned char pdata[16], unsigned tag,
                                const char *label, int announce) {
    if (!g_autoop_cfgIdsByTag || !g_autoop_firstMake || !g_autoop_equipTool || !tag) {
        LOGI("autoop-tool: bindings missing cfgIds=%p firstMake=%p equip=%p tag=0x%x",
             g_autoop_cfgIdsByTag, g_autoop_firstMake, g_autoop_equipTool, tag);
        return 0;
    }
    uint32_t tg = tag;
    void *args[1] = { &tg };
    void *list = NULL;
    if (!try_call("autoop-tool", g_autoop_cfgIdsByTag, NULL, args, &list) || !list) {
        if (announce) autoop_statusf("读取%s背包失败", label);
        return 0;
    }
    void *lcls = g_t[157] ? ((void *(*)(void *))g_t[157])(list) : NULL;
    if (!lcls) return 0;
    if (g_autoop_listCls != lcls) {
        g_autoop_listCls = lcls;
        void *(*gm)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
        g_autoop_listCountM = gm(lcls, "get_Count", 0);
        g_autoop_listItemM = gm(lcls, "get_Item", 1);
    }
    if (!g_autoop_listCountM || !g_autoop_listItemM) {
        LOGI("autoop-tool: list methods missing count=%p item=%p", g_autoop_listCountM, g_autoop_listItemM);
        return 0;
    }
    int n = 0;
    if (!try_call_i32("autoop-tool", g_autoop_listCountM, list, NULL, &n) || n <= 0) {
        LOGI("autoop: tool none owned label=%s tag=0x%x configs=%d", label, tag, n);
        if (announce) autoop_statusf("未持有%s", label);
        return 0;
    }
    unsigned long long playerGuid = 0;
    memcpy(&playerGuid, pdata, 8);
    int limit = n < 64 ? n : 64;
    for (int i = 0; i < limit; i++) {
        int idx = i;
        void *ia[1] = { &idx };
        void *iv = NULL;
        if (!try_call("autoop-tool", g_autoop_listItemM, list, ia, &iv) || !iv) continue;
        uint32_t cfg = *(uint32_t *)((void *(*)(void *))g_unbox)(iv);
        if (!cfg) continue;
        unsigned long long make = 0;
        void *ma[2] = { &playerGuid, &cfg };
        if (!try_call_u64("autoop-tool", g_autoop_firstMake, NULL, ma, &make) || !make) continue;
        void *ea[2] = { &playerGuid, &make };
        bool ok = try_call_void("autoop-tool", g_autoop_equipTool, NULL, ea);
        LOGI("autoop: tool equip label=%s tag=0x%x config=%u make=%llu call=%d", label, tag, cfg, make, ok ? 1 : 0);
        if (ok) {
            if (announce) autoop_statusf("切换工具 %s (cfg %u)", label, cfg);
            return 1;
        }
    }
    LOGI("autoop: tool equip failed for every owned config label=%s tag=0x%x configs=%d", label, tag, n);
    if (announce) autoop_statusf("切换%s失败", label);
    return 0;
}

static int autoop_equip_tool(const unsigned char pdata[16], unsigned tag, const char *label, long long now) {
    (void)now;
    return autoop_equip_tool_ex(pdata, tag, label, 1);
}

/* Lazy-init shared tool-equip bindings so hunting works even when the Auto
 * operations feature has never been enabled in this process. */
static int autoop_try_equip_tool(const unsigned char pdata[16], unsigned tag,
                                 const char *label, int announce) {
    if (!g_autoop_ready) autoop_init();
    if (!g_autoop_ready) {
        LOGI("autoop-tool: bindings not ready label=%s tag=0x%x ready=%d", label, tag, g_autoop_ready);
        return 0;
    }
    int ok = autoop_equip_tool_ex(pdata, tag, label, announce);
    LOGI("autoop-tool: equip result label=%s tag=0x%x ok=%d cfgIds=%p firstMake=%p equip=%p",
         label, tag, ok, g_autoop_cfgIdsByTag, g_autoop_firstMake, g_autoop_equipTool);
    return ok;
}

static int autoop_face_target(float tx, float tz, unsigned long long guid) {
    if (!g_autoop_setRotation) return 0;
    float dx = tx - g_last_pos[0], dz = tz - g_last_pos[2];
    if (fabsf(dx) + fabsf(dz) < 0.02f) return 0;
    float yaw = atan2f(dx, dz), half = yaw * 0.5f;
    float qx = 0.0f, qy = sinf(half), qz = 0.0f, qw = cosf(half);
    uint64_t g = guid;
    void *a[5] = { &g, &qx, &qy, &qz, &qw };
    void *exc = NULL;
    void *r = hunt_call(g_autoop_setRotation, NULL, a, &exc);
    LOGI("autoop: face target=%llu yaw=%.1f exc=%p ret=%p", (unsigned long long)guid,
         (double)(yaw * 57.29578f), exc, r);
    return !exc;
}

/* Teleport around target on a ring, toward the player's side first.  Returns
 * nonzero when Locomotion accepted / SetPos fallback was issued. */
static int autoop_move_near(const unsigned char pdata[16], const EspEnt *e, int kind, long long now) {
    float off = kind == AUTOOP_TREE ? 1.8f : 1.5f;
    if (g_autoop_move.guid != e->guid || g_autoop_move.serial != e->serial) {
        memset(&g_autoop_move, 0, sizeof(g_autoop_move));
        g_autoop_move.guid = e->guid;
        g_autoop_move.serial = e->serial;
    }
    if (now < g_autoop_move.next_try) return 0;
    if (g_autoop_move.tries >= 8 || g_autoop_move.tries < 0) {
        autoop_reserve(e->guid, now, 3000);
        autoop_statusf("无法靠近目标 %llu", e->guid);
        g_autoop_move.tries = 0;
        g_autoop_move.next_try = now + 500;
        return 0;
    }
    float base = atan2f(g_last_pos[0] - e->x, g_last_pos[2] - e->z);
    float ang = base + (float)g_autoop_move.tries * 0.7853982f;
    float dx = e->x + sinf(ang) * off;
    float dz = e->z + cosf(ang) * off;
    float dy = e->y;
    int fb = 0;
    int route = hunt_teleport_to(pdata, dx, dy, dz, &fb);
    g_autoop_move.tries++;
    g_autoop_move.next_try = now + (route ? 550 : 450);
    if (g_autoop_move.tries == 1 || route == 0) {
        LOGI("autoop: move target=%llu kind=0x%x try=%d dest=(%.2f,%.2f,%.2f) route=%s",
             (unsigned long long)e->guid, kind, g_autoop_move.tries, (double)dx, (double)dy, (double)dz,
             route == 1 ? "Locomotion" : route == 2 ? "SetPosFallback" : "rejected");
    }
    if (route) autoop_statusf("靠近目标 %llu (%s)", (unsigned long long)e->guid,
                              route == 1 ? "Locomotion" : "SetPos");
    return route;
}

static int autoop_flower_harvested(const EspEnt *e) {
    if (!e || !g_flowerInfo || !g_flowerHarvested) return -1;
    uint64_t guid = e->guid;
    void *args[1] = { &guid };
    void *info = NULL;
    if (!try_call("autoop-flower", g_flowerInfo, NULL, args, &info) || !info) return -1;
    if (g_flowerCls && g_t[157]) {
        void *cls = ((void *(*)(void *))g_t[157])(info);
        if (cls != g_flowerCls) return -1;
    }
    bool harvested = false;
    if (!try_call_bool("autoop-flower", g_flowerHarvested, info, NULL, &harvested)) return -1;
    return harvested ? 1 : 0;
}

/* 0 = mature (no growing/dying live tag), 1 = growing/dying, -1 = read failed. */
static int autoop_crop_growing(const EspEnt *e) {
    if (!e || !g_qHasTag) return -1;
    int known = 0;
    bool live = false;
    if (g_collectTags[3] && esp_entity_tag(e->ent, g_collectTags[3], &live)) {
        known = 1;
        if (live) return 1;
    }
    if (g_collectTags[4] && esp_entity_tag(e->ent, g_collectTags[4], &live)) {
        known = 1;
        if (live) return 1;
    }
    return known ? 0 : -1;
}

/* Nearest enabled, not-cooling target from the ESP cache. */
static int autoop_pick(long long now, EspEnt **out_e) {
    int best = -1, best_kind = 0;
    float bestd = 1e9f;
    int counts[3] = {0, 0, 0};
    int mask = g_autoop_mask;
    float maxd = g_autoop_dist;
    for (int i = 0; i < g_ec_n; i++) {
        EspEnt *e = &g_ec[i];
        if (!e->have_pos || !e->guid || e->kind == '?') continue;
        int kind = 0;
        if ((mask & AUTOOP_TREE) && e->kind == 'T') {
            if (e->chop_remaining == 0) continue;
            /* No axe owned / not held: let flowers and crops keep running
             * while the tree branch is skipped for a few seconds. */
            if (now < g_autoop_no_axe_until) continue;
            kind = AUTOOP_TREE;
        } else if ((mask & AUTOOP_FLOWER) && e->kind == 'G' && e->trait_flower) {
            if (e->flower_harvested) continue;
            kind = AUTOOP_FLOWER;
        } else if ((mask & AUTOOP_CROP) && e->kind == 'G' && e->trait_crop) {
            if (e->crop_growing) continue;
            kind = AUTOOP_CROP;
        } else {
            continue;
        }
        float d = autoop_dist_to(e);
        if (d > maxd) continue;
        if (kind == AUTOOP_TREE) counts[0]++;
        else if (kind == AUTOOP_FLOWER) counts[1]++;
        else counts[2]++;
        if (autoop_cooling(e->guid, now)) continue;
        if (d < bestd) {
            bestd = d;
            best = i;
            best_kind = kind;
        }
    }
    g_autoop_last_counts[0] = counts[0];
    g_autoop_last_counts[1] = counts[1];
    g_autoop_last_counts[2] = counts[2];
    *out_e = best >= 0 ? &g_ec[best] : NULL;
    return best_kind;
}

static int autoop_do_chop(const unsigned char pdata[16], const EspEnt *e, long long now) {
    unsigned long long make = 0;
    int has = 0;
    if (!autoop_held_is(pdata, g_autoop_tagAxe, &make, &has)) {
        LOGI("autoop: chop blocked no axe held target=%llu hasTool=%d make=%llu", (unsigned long long)e->guid, has, make);
        autoop_statusf("砍树需手持斧头");
        return 0;
    }
    if (!g_autoop_attackTree) {
        LOGI("autoop: chop blocked AttackTreeToServer missing");
        autoop_statusf("砍树绑定缺失");
        autoop_reserve(e->guid, now, 3000);
        return 0;
    }
    int slot = -1;
    if (g_bestSlot && g_interTags[6]) {
        uint32_t cut = g_interTags[6];
        void *sa[3] = { (void *)pdata, (void *)e->ent, &cut };
        void *sx = NULL;
        void *sr = hunt_call(g_bestSlot, NULL, sa, &sx);
        if (sr && !sx) slot = *(int *)((void *(*)(void *))g_unbox)(sr);
    }
    if (g_bestSlot && g_interTags[6] && slot < 0) {
        LOGI("autoop: chop blocked no cut slot target=%llu dist=%.1f make=%llu", (unsigned long long)e->guid,
             (double)autoop_dist_to(e), make);
        autoop_statusf("砍树点不可交互 (无 cut 槽位)");
        autoop_reserve(e->guid, now, 1600);
        return 0;
    }
    float d = autoop_dist_to(e);
    void *a[2] = { (void *)pdata, (void *)e->ent };
    void *exc = NULL;
    void *ret = hunt_call(g_autoop_attackTree, NULL, a, &exc);
    LOGI("autoop: chop target=%llu dist=%.1f slot=%d make=%llu exc=%p ret=%p; result UNCONFIRMED",
         (unsigned long long)e->guid, (double)d, slot, make, exc, ret);
    autoop_reserve(e->guid, now, 1600);
    autoop_statusf("已发送砍树 target=%llu", (unsigned long long)e->guid);
    return 1;
}

static int autoop_do_flower(const unsigned char pdata[16], const EspEnt *e, long long now) {
    if (!g_getInstance || !g_hunt_playAttack) {
        LOGI("autoop: flower blocked handler=%p playAttack=%p", g_getInstance, g_hunt_playAttack);
        autoop_statusf("采花绑定缺失");
        autoop_reserve(e->guid, now, 3000);
        return 0;
    }
    void *hexc = NULL;
    void *handler = hunt_call(g_getInstance, NULL, NULL, &hexc);
    if (!handler || hexc) {
        LOGI("autoop: flower get_instance failed exc=%p", hexc);
        autoop_reserve(e->guid, now, 2000);
        return 0;
    }
    unsigned long long picker = 0;
    memcpy(&picker, pdata, 8);
    unsigned long long tool = 0, target = e->guid;
    int32_t operation = 12, index = 0;
    bool enabled = true, npc = false;
    void *pa[9] = { handler, &picker, &tool, &target, &operation, &index, &enabled, &npc, NULL };
    void *exc = NULL;
    void *ret = hunt_call(g_hunt_playAttack, NULL, pa, &exc);
    float d = autoop_dist_to(e);
    LOGI("autoop: flower target=%llu dist=%.1f op=12 exc=%p ret=%p; result UNCONFIRMED",
         (unsigned long long)e->guid, (double)d, exc, ret);
    autoop_reserve(e->guid, now, 1800);
    autoop_statusf("已发送采花 op12 target=%llu", (unsigned long long)e->guid);
    return !exc;
}

static int autoop_has_slot(const unsigned char ent[16], unsigned tag) {
    if (!g_hasSlot || !tag) return 0;
    uint32_t t = tag;
    void *a[2] = { (void *)ent, &t };
    void *exc = NULL;
    void *r = hunt_call(g_hasSlot, NULL, a, &exc);
    return r && !exc && *(unsigned char *)((void *(*)(void *))g_unbox)(r) ? 1 : 0;
}

static int autoop_do_crop(const unsigned char pdata[16], const EspEnt *e, long long now) {
    if (!g_simPress || !g_simPhase) {
        LOGI("autoop: crop blocked simPress=%p simPhase=%p", g_simPress, g_simPhase);
        autoop_reserve(e->guid, now, 3000);
        return 0;
    }
    unsigned tag = 0;
    if (autoop_has_slot(e->ent, g_interTags[1])) tag = g_interTags[1];
    else if (autoop_has_slot(e->ent, g_interTags[2])) tag = g_interTags[2];
    if (!tag) {
        LOGI("autoop: crop blocked no harvest slot target=%llu harvestTag=0x%x kingTag=0x%x",
             (unsigned long long)e->guid, g_interTags[1], g_interTags[2]);
        autoop_statusf("作物无 harvest 槽位");
        autoop_reserve(e->guid, now, 1800);
        return 0;
    }
    bool opt = false;
    void *pa[5] = { (void *)pdata, (void *)e->ent, &tag, NULL, &opt };
    void *exc = NULL;
    void *ret = hunt_call(g_simPress, NULL, pa, &exc);
    float d = autoop_dist_to(e);
    LOGI("autoop: crop target=%llu dist=%.1f tag=0x%x exc=%p ret=%p; release scheduled",
         (unsigned long long)e->guid, (double)d, tag, exc, ret);
    autoop_reserve(e->guid, now, 1800);
    if (!exc) {
        memcpy(g_autoop_press.ent, e->ent, 16);
        g_autoop_press.tag = tag;
        g_autoop_press.release_at = now + 60;
        g_autoop_press.active = 1;
    }
    autoop_statusf("已发送作物收获 tag=0x%x target=%llu", tag, (unsigned long long)e->guid);
    return !exc;
}

static void autoop_release_press(long long now) {
    if (!g_autoop_press.active || now < g_autoop_press.release_at) return;
    if (g_simPhase) {
        unsigned char entc[16];
        memcpy(entc, g_autoop_press.ent, 16);
        unsigned tag = g_autoop_press.tag;
        int up = g_phaseUp;
        void *a[3] = { entc, &tag, &up };
        void *exc = NULL;
        void *r = hunt_call(g_simPhase, NULL, a, &exc);
        LOGI("autoop: crop release tag=0x%x exc=%p ret=%p", tag, exc, r);
    }
    g_autoop_press.active = 0;
}

/* Main-thread entry called from nativePump. */
static void autoop_tick(long long now) {
    autoop_release_press(now);
    if (!g_autoop_on) return;
    if (!g_invoke || !g_unbox || !g_mPlayer) return;
    if (!g_autoop_ready) {
        if (now < g_autoop_retry_init) return;
        g_autoop_retry_init = now + 2000;
        autoop_init();
        if (!g_autoop_ready) return;
    }
    static long long last_tick = 0;
    if (last_tick && now - last_tick < 60) return;
    last_tick = now;
    if (g_autoop_press.active) return;
    if (now < g_autoop_next_action) return;
    unsigned char pdata[16];
    if (!hunt_local_player(pdata)) {
        autoop_status_set("\u672a\u8fdb\u5165\u4e16\u754c");
        return;
    }
    if (!g_has_pos) return;

    EspEnt *e = NULL;
    int kind = autoop_pick(now, &e);
    if (!e || !kind) {
        if (now >= g_autoop_next_log) {
            g_autoop_next_log = now + 3000;
            LOGI("autoop: idle tree=%d flower=%d crop=%d range=%.0f mask=%d (no ready target)",
                 g_autoop_last_counts[0], g_autoop_last_counts[1], g_autoop_last_counts[2],
                 (double)g_autoop_dist, (int)g_autoop_mask);
            autoop_statusf("\u641c\u7d22\u4e2d \u00b7 \u6811%d \u82b1%d \u4f5c\u7269%d", g_autoop_last_counts[0],
                           g_autoop_last_counts[1], g_autoop_last_counts[2]);
        }
        return;
    }

    /* Fresh state gate before any movement/tool work. */
    if (kind == AUTOOP_TREE) {
        if (e->chop_remaining == 0) {
            autoop_reserve(e->guid, now, 2000);
            return;
        }
        unsigned long long make = 0;
        int has = 0;
        if (autoop_held_is(pdata, g_autoop_tagAxe, &make, &has)) {
            g_autoop_no_axe_until = 0;
        } else {
            int equip_ok = 0;
            if (g_autoop_auto_tool && now >= g_autoop_tool_retry) {
                g_autoop_tool_retry = now + 3000;
                equip_ok = autoop_equip_tool(pdata, g_autoop_tagAxe, "\u65a7\u5934", now);
            }
            if (!equip_ok) g_autoop_no_axe_until = now + 4000;
            if (now >= g_autoop_next_log) {
                g_autoop_next_log = now + 3000;
                LOGI("autoop: tree needs axe held=%d make=%llu tag=0x%x autoTool=%d target=%llu",
                     has, make, g_autoop_tagAxe, (int)g_autoop_auto_tool, (unsigned long long)e->guid);
                autoop_statusf("\u780d\u6811\u9700\u624b\u6301\u65a7\u5934");
            }
            return;
        }
    } else if (kind == AUTOOP_FLOWER) {
        int h = autoop_flower_harvested(e);
        if (h != 0) {
            autoop_reserve(e->guid, now, h > 0 ? 5000 : 1500);
            if (now >= g_autoop_next_log) {
                g_autoop_next_log = now + 3000;
                LOGI("autoop: skip flower target=%llu harvested=%d", (unsigned long long)e->guid, h);
            }
            return;
        }
    } else if (kind == AUTOOP_CROP) {
        int g = autoop_crop_growing(e);
        if (g != 0) {
            autoop_reserve(e->guid, now, g > 0 ? 5000 : 1500);
            if (now >= g_autoop_next_log) {
                g_autoop_next_log = now + 3000;
                LOGI("autoop: skip crop target=%llu growing=%d", (unsigned long long)e->guid, g);
            }
            return;
        }
    }

    if (g_autoop_move.guid == e->guid && now < g_autoop_move.next_try) return;
    float d = autoop_dist_to(e);
    float reach = kind == AUTOOP_TREE ? 2.8f : 2.45f;
    if (d > reach) {
        if (g_autoop_focus.active && g_autoop_focus.guid == e->guid) g_autoop_focus.active = 0;
        autoop_move_near(pdata, e, kind, now);
        return;
    }
    g_autoop_move.tries = 0;
    if (g_autoop_focus.active &&
        (g_autoop_focus.guid != e->guid || g_autoop_focus.serial != e->serial)) {
        g_autoop_focus.active = 0;
    }
    if (!g_autoop_focus.active) {
        g_autoop_focus.active = 1;
        g_autoop_focus.guid = e->guid;
        g_autoop_focus.serial = e->serial;
        g_autoop_focus.phase = 1;
        int faced = autoop_face_target(e->x, e->z, e->guid);
        g_autoop_focus.ready_at = now + (faced ? 320 : 160);
        if (now >= g_autoop_next_log) {
            g_autoop_next_log = now + 3000;
            LOGI("autoop: reached kind=0x%x target=%llu dist=%.1f face=%d; waiting before dispatch",
                 kind, (unsigned long long)e->guid, (double)d, faced);
        }
        return;
    }
    if (now < g_autoop_focus.ready_at) return;

    /* Re-check state right before the managed call. */
    if (kind == AUTOOP_TREE) {
        unsigned long long make = 0;
        int has = 0;
        if (!autoop_held_is(pdata, g_autoop_tagAxe, &make, &has)) {
            g_autoop_focus.active = 0;
            return;
        }
    } else if (kind == AUTOOP_FLOWER) {
        int h = autoop_flower_harvested(e);
        if (h != 0) {
            g_autoop_focus.active = 0;
            autoop_reserve(e->guid, now, h > 0 ? 5000 : 1500);
            return;
        }
    } else if (kind == AUTOOP_CROP) {
        int g = autoop_crop_growing(e);
        if (g != 0) {
            g_autoop_focus.active = 0;
            autoop_reserve(e->guid, now, g > 0 ? 5000 : 1500);
            return;
        }
    }
    g_autoop_focus.active = 0;
    if (kind == AUTOOP_TREE) autoop_do_chop(pdata, e, now);
    else if (kind == AUTOOP_FLOWER) autoop_do_flower(pdata, e, now);
    else if (kind == AUTOOP_CROP) autoop_do_crop(pdata, e, now);
    g_autoop_next_action = now + 150;
}

static int g_ec_scan = 0;
static int g_ec_tick = 0;
static unsigned g_sphere_ok = 0, g_sphere_fail = 0;
static int g_near_idx[ESP_CACHE_MAX];
static int g_near_n = 0;

static void ent_refresh_pos(void *(*invoke)(void *, void *, void **, void **), void *(*unbox)(void *),
                            EspEnt *e, float lx, float ly, float lz) {
    unsigned char entc[16];
    memcpy(entc, e->ent, 16);
    void *pargs[1] = { entc };
    void *pexc = NULL;
    void *pv = invoke(g_qGetRealPos, NULL, pargs, &pexc);
    if (!pv || pexc) { e->have_pos = 0; return; }
    float *f = (float *)unbox(pv);
    e->x = f[0]; e->y = f[1]; e->z = f[2];
    e->have_pos = 1;
    float dx = e->x - lx, dy = e->y - ly, dz = e->z - lz;
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);
    e->cx = e->x; e->cy = e->y; e->cz = e->z;
    if (dist <= g_esp_maxdist && g_spherePos) {
        float w3[3] = { e->x, e->y, e->z };
        void *spargs[1] = { w3 };
        void *sexc = NULL;
        void *sv = invoke(g_spherePos, NULL, spargs, &sexc);
        if (sv && !sexc) {
            float *q = (float *)unbox(sv);
            e->cx = q[0]; e->cy = q[1]; e->cz = q[2];
            g_sphere_ok++;
        } else {
            g_sphere_fail++;
        }
    }
}

static void esp_update2(void) {
    if (!g_mGetMgr || !g_mGetAll || !g_invoke || !g_unbox || !g_has_pos) return;
    if (!g_mGetMainCam || !g_mWorldToCam || !g_mProj) return;
    ensure_tags();
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    typedef void *(*InvokeFn)(void *, void *, void **, void **);
    InvokeFn invoke = (InvokeFn)g_invoke;
    void *(*unbox)(void *) = (void *(*)(void *))g_unbox;
    void *(*objClass)(void *) = (void *(*)(void *))g_t[157];
    void *(*getMethod)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
    void *exc = NULL;
    void *mgr = invoke(g_mGetMgr, NULL, NULL, &exc);
    if (!mgr || exc) return;
    void *list = invoke(g_mGetAll, mgr, NULL, &exc);
    if (!list || exc) return;
    void *lcls = objClass(list);
    void *mCount = getMethod(lcls, "get_Count", 0);
    void *mItem = getMethod(lcls, "get_Item", 1);
    if (!mCount || !mItem) return;
    void *cntObj = invoke(mCount, list, NULL, &exc);
    int cnt = (cntObj && !exc) ? *(int *)unbox(cntObj) : -1;
    if (cnt <= 0) { g_ec_n = 0; return; }
    g_esp_count = cnt;

    if (g_esp_heavy && (g_heavy_tick++ % 30) == 0) {
        int oldn = g_ec_n;
        int matched = 0;
        if (oldn > 0) memcpy(g_old, g_ec, sizeof(EspEnt) * (size_t)oldn);
        int n = 0;
        int maxn = cnt > ESP_CACHE_MAX ? ESP_CACHE_MAX : cnt;
        for (int i = 0; i < maxn; i++) {
            int idx = i;
            void *args[1] = { &idx };
            void *eexc = NULL;
            void *eo = invoke(mItem, list, args, &eexc);
            if (!eo || eexc) continue;
            unsigned char *ed = (unsigned char *)unbox(eo);
            unsigned char tmp[16];
            memcpy(tmp, ed, 16);
            unsigned long long g = 0;
            unsigned serial = 0;
            memcpy(&g, tmp, 8);
            memcpy(&serial, tmp + 8, 4);
            EspEnt *e = &g_ec[n];
            int found = -1;
            /* Classification identity is guid+serial; a new serial is a new entity. */
            for (int j = 0; j < oldn; j++)
                if (g_old[j].guid == g && g_old[j].serial == serial) { found = j; break; }
            if (found >= 0) {
                *e = g_old[found];
                matched++;
            } else {
                memset(e, 0, sizeof(*e));
                e->kind = '?';
                e->fruit_count = -1;
                e->chop_remaining = -1;
            }
            memcpy(e->ent, tmp, 16);
            e->guid = g;
            e->serial = serial;
            n++;
        }
        g_ec_n = n;
        g_ec_scan = 0;
        LOGI("rebuild: old=%d new=%d matched=%d", oldn, n, matched);
    }
    g_ec_tick++;
    /* Log the tree/flower binding summary after the initial classification
     * burst has passed; logging it inside esp_aux_bind() races that burst and
     * logd's chatty filter drops the line. */
    if (!g_aux_summary_logged && g_aux_bound_ms && now_ms() - g_aux_bound_ms >= 1500) {
        g_aux_summary_logged = 1;
        LOGI("esp aux: trees=? fruit=%p drop=%p treeTag=0x%x flowerInfo=%p flowerCls=%p harvested=%p",
             g_treesFruit, g_treesDrop, g_treeTag, g_flowerInfo, g_flowerCls, g_flowerHarvested);
    }

    void *cam = invoke(g_mGetMainCam, NULL, NULL, &exc);
    if (!cam || exc) return;
    void *vmo = invoke(g_mWorldToCam, cam, NULL, &exc);
    void *pmo = invoke(g_mProj, cam, NULL, &exc);
    if (!vmo || !pmo || exc) return;
    float vmcopy[16], pmcopy[16];
    memcpy(vmcopy, unbox(vmo), sizeof(vmcopy));
    memcpy(pmcopy, unbox(pmo), sizeof(pmcopy));
    const float *vm = vmcopy;
    const float *pm = pmcopy;
    float lx = g_last_pos[0], ly = g_last_pos[1], lz = g_last_pos[2];

    /* fast pass: keep near entities fresh every tick（鱼/生物在游动，位置不能等轮询） */
    if (g_esp_heavy) {
    int near_limit = g_near_n;
    for (int k = 0; k < near_limit; k++) {
        int ni = g_near_idx[k];
        if (ni < 0 || ni >= g_ec_n) continue;
        ent_refresh_pos(invoke, unbox, &g_ec[ni], lx, ly, lz);
    }

    int batch = 60;
    for (int k = 0; k < batch && g_ec_n > 0; k++) {
        int i = g_ec_scan++ % g_ec_n;
        EspEnt *e = &g_ec[i];
        ent_refresh_pos(invoke, unbox, e, lx, ly, lz);
        if (!e->have_pos) continue;
        unsigned char entc[16];
        memcpy(entc, e->ent, 16);
        if (!e->classified) {
            char kind = '?';
            if (g_qIsPlayer) {
                bool bv = false;
                void *ba[2] = { entc, &bv };
                void *bx = NULL;
                void *r = invoke(g_qIsPlayer, NULL, ba, &bx);
                if (r && !bx && *(unsigned char *)unbox(r)) kind = 'P';
            }
            if (kind == '?' && g_qIsNpc) {
                void *ba[1] = { entc };
                void *bx = NULL;
                void *r = invoke(g_qIsNpc, NULL, ba, &bx);
                if (r && !bx && *(unsigned char *)unbox(r)) kind = 'N';
            }
            /* ESP-03: tree identity before drop/gadget so chopped trees never become loot;
             * the guid+serial cache keeps an already-known tree pinned to kind 'T'. */
            if (kind == '?') {
                int tr = esp_tree_is(entc);
                if (tr > 0) kind = 'T';
            }
            if (kind == '?' && g_qIsDrop) {
                void *ba[1] = { entc };
                void *bx = NULL;
                void *r = invoke(g_qIsDrop, NULL, ba, &bx);
                if (r && !bx && *(unsigned char *)unbox(r)) kind = 'D';
            }
            if (kind == '?' && g_qIsGadget) {
                void *ba[1] = { entc };
                void *bx = NULL;
                void *r = invoke(g_qIsGadget, NULL, ba, &bx);
                if (r && !bx && *(unsigned char *)unbox(r)) kind = 'G';
            }
            unsigned char hit_flower = 0, hit_crop = 0;
            if (kind == 'G') {
                int is_coll = 0, excluded = 0;
                unsigned collect_hits = 0;
                if (g_qHasTag) {
                    unsigned ex[2] = { g_furnitureTag, g_specialTag };
                    for (int ei = 0; ei < 2 && !excluded; ei++) {
                        if (!ex[ei]) continue;
                        uint32_t tg = ex[ei];
                        void *ha[2] = { entc, &tg };
                        void *hx = NULL;
                        void *rr = invoke(g_qHasTag, NULL, ha, &hx);
                        if (rr && !hx && *(unsigned char *)unbox(rr)) excluded = 1;
                    }
                    for (int ci = 0; ci < COLLECT_TAG_N && !excluded; ci++) {
                        if (!g_collectTags[ci]) continue;
                        uint32_t tg = g_collectTags[ci];
                        void *ha[2] = { entc, &tg };
                        void *hx = NULL;
                        void *rr = invoke(g_qHasTag, NULL, ha, &hx);
                        if (rr && !hx && *(unsigned char *)unbox(rr)) {
                            is_coll = 1;
                            collect_hits |= (1u << ci);
                        }
                    }
                }
                if (excluded || !is_coll) {
                    kind = '?';
                } else {
                    /* ESP-09/10 identity: flower tags 0/1; crop tag 2 (or live growing/dying 3/4) not a flower. */
                    hit_flower = (collect_hits & ((1u << 0) | (1u << 1))) != 0;
                    hit_crop = !hit_flower && (collect_hits & ((1u << 2) | (1u << 3) | (1u << 4))) != 0;
                }
            }
            if (kind == '?' && g_qHasTag && g_fishTag) {
                uint32_t tg = g_fishTag;
                void *ha[2] = { entc, &tg };
                void *hx = NULL;
                void *rr = invoke(g_qHasTag, NULL, ha, &hx);
                if (rr && !hx && *(unsigned char *)unbox(rr)) kind = 'F';
            }
            if (kind == '?' && g_qHasTag && (g_beachTag || g_sealifeTag)) {
                int hitb = 0;
                unsigned tgs[2] = { g_beachTag, g_sealifeTag };
                for (int ti = 0; ti < 2 && !hitb; ti++) {
                    if (!tgs[ti]) continue;
                    uint32_t tg = tgs[ti];
                    void *ha[2] = { entc, &tg };
                    void *hx = NULL;
                    void *rr = invoke(g_qHasTag, NULL, ha, &hx);
                    if (rr && !hx && *(unsigned char *)unbox(rr)) hitb = 1;
                }
                if (hitb) {
                    kind = 'B';
                    if (g_catchable) {
                        void *ca[1] = { entc };
                        void *cx = NULL;
                        void *cr = invoke(g_catchable, NULL, ca, &cx);
                        if (!(cr && !cx && *(unsigned char *)unbox(cr))) kind = '?';
                    }
                }
            }
            if (kind == '?' && g_qHasTag && g_insectTag && g_hasSlot && g_insectSlotTag) {
                uint32_t tg = g_insectTag;
                void *ha[2] = { entc, &tg };
                void *hx = NULL;
                void *rr = invoke(g_qHasTag, NULL, ha, &hx);
                if (rr && !hx && *(unsigned char *)unbox(rr)) {
                    uint32_t st = g_insectSlotTag;
                    void *sa[2] = { entc, &st };
                    void *sx = NULL;
                    void *sr = invoke(g_hasSlot, NULL, sa, &sx);
                    if (sr && !sx && *(unsigned char *)unbox(sr)) kind = 'I';
                }
            }
            e->kind = kind;
            e->classified = (kind != '?') ? 1 : 0;
            e->star = 0;
            e->shiny = 0;
            e->trait_flower = hit_flower;
            e->trait_crop = hit_crop;
            e->flower_harvested = 0;
            e->crop_growing = 0;
            e->vis_checked = 0;
            if (hit_flower || hit_crop) {
                LOGI("esp-plant: guid=%llu flower=%d crop=%d kind=%c", e->guid, (int)hit_flower, (int)hit_crop, kind);
            }
            if (kind != 'T') {
                e->fruit_count = -1;
                e->chop_remaining = -1;
                e->tree_checked = 0;
            }
            {
                uint32_t cfgAll = 0;
                if (g_getConfigId) {
                    void *cexc = NULL;
                    void *r = invoke(g_getConfigId, entc, NULL, &cexc);
                    if (r && !cexc) cfgAll = *(uint32_t *)unbox(r);
                }
                if (cfgAll) {
                    int fishCfg = 0;
                    if (g_configHasTag && g_fishTag) {
                        uint32_t tg = g_fishTag;
                        void *a2[2] = { &cfgAll, &tg };
                        void *ex = NULL;
                        void *rr = invoke(g_configHasTag, NULL, a2, &ex);
                        if (rr && !ex && *(unsigned char *)unbox(rr)) fishCfg = 1;
                    }
                    if (fishCfg) {
                        e->star = 1;
                        if (g_tagRankGolden) {
                            uint32_t tg = g_tagRankGolden;
                            void *a2[2] = { &cfgAll, &tg };
                            void *ex = NULL;
                            void *rr = invoke(g_configHasTag, NULL, a2, &ex);
                            if (rr && !ex && *(unsigned char *)unbox(rr)) e->star = 2;
                        }
                        if (g_tagRankPurple) {
                            uint32_t tg = g_tagRankPurple;
                            void *a2[2] = { &cfgAll, &tg };
                            void *ex = NULL;
                            void *rr = invoke(g_configHasTag, NULL, a2, &ex);
                            if (rr && !ex && *(unsigned char *)unbox(rr)) e->star = 3;
                        }
                    }
                    if (kind == 'F' || kind == 'D') {
                        dump_fish_tags(invoke, unbox, cfgAll, entc, e->guid);
                    }
                }
                if (g_colorVariant) {
                    void *ca[1] = { entc };
                    void *cx = NULL;
                    void *r = invoke(g_colorVariant, NULL, ca, &cx);
                    if (r && !cx) {
                        int cv = *(int *)unbox(r);
                        e->shiny = (cv != 0) ? 1 : 0;
                        static int cv_logs = 0;
                        if (cv_logs < 20) { LOGI("cv: kind=%c cv=%d", kind, cv); cv_logs++; }
                    } else {
                        static int cvf = 0;
                        if (cvf < 5) { LOGI("cv call fail exc=%p", cx); cvf++; }
                    }
                }
            }
            if (kind == 'F' || kind == 'I') {
                LOGI("finfo: kind=%c star=%d shiny=%d name=x", kind, (int)e->star, (int)e->shiny);
            }
            if (!e->named && kind != '?' && g_qDisplayName) {
                void *diargs[1] = { entc };
                void *dexc = NULL;
                void *so = invoke(g_qDisplayName, NULL, diargs, &dexc);
                if (so && !dexc && g_t[176] && g_t[177]) {
                    int len = ((int (*)(void *))g_t[176])(so);
                    const uint16_t *ch = ((const uint16_t *(*)(void *))g_t[177])(so);
                    if (len > 0) {
                        if (len > 31) len = 31;
                        utf16_to_utf8(ch, len, e->name, 40);
                    }
                }
                e->named = 1;
            }
            float ddx = e->x - lx, ddy = e->y - ly, ddz = e->z - lz;
            float ddist = sqrtf(ddx * ddx + ddy * ddy + ddz * ddz);
            if (ddist <= 30.0f && g_qDisplayName) {
                void *diargs[1] = { entc };
                void *dexc = NULL;
                void *so = invoke(g_qDisplayName, NULL, diargs, &dexc);
                if (so && !dexc && g_t[176] && g_t[177]) {
                    int len = ((int (*)(void *))g_t[176])(so);
                    const uint16_t *ch = ((const uint16_t *(*)(void *))g_t[177])(so);
                    if (len > 0 && len < 64) {
                        char nb[160];
                        utf16_to_utf8(ch, len, nb, sizeof(nb));
                        LOGI("ent: guid=%llu kind=%c dist=%.1f pos=(%.1f,%.1f,%.1f) name=%s",
                             e->guid, kind, (double)ddist, (double)e->x, (double)e->y, (double)e->z, nb);
                    }
                }
            }
        }
    }
    }
    float ox[ESP_MAX], oy[ESP_MAX], od[ESP_MAX];
    char ok[ESP_MAX];
    char oname[ESP_MAX][40];
    unsigned char ostar[ESP_MAX], oshiny[ESP_MAX];
    unsigned long long oguid[ESP_MAX];
    int ofruit[ESP_MAX];
    int on = 0;
    int nidx[NEAR_MAX];
    float ndist[NEAR_MAX];
    int nn = 0;
    long long now_vis = now_ms();
    for (int i = 0; i < g_ec_n; i++) {
        EspEnt *e = &g_ec[i];
        if (!e->have_pos) continue;
        float dx = e->x - lx, dy = e->y - ly, dz = e->z - lz;
        float dist = sqrtf(dx * dx + dy * dy + dz * dz);
        if (dist <= 60.0f) {
            int p2 = nn;
            for (int j = 0; j < nn; j++) if (dist < ndist[j]) { p2 = j; break; }
            if (p2 < NEAR_MAX) {
                int lim = nn < NEAR_MAX ? nn : NEAR_MAX - 1;
                for (int j = lim; j > p2; j--) { nidx[j] = nidx[j - 1]; ndist[j] = ndist[j - 1]; }
                nidx[p2] = i; ndist[p2] = dist;
                if (nn < NEAR_MAX) nn++;
            }
        }
        if (e->kind == '?') continue;
        if (dist > g_esp_maxdist) continue;
        /* ESP-09/10: hide harvested flowers / growing crops (4Hz, cached for regrowth). */
        esp_plant_visibility_refresh(e, now_vis);
        if (esp_plant_hidden(e)) continue;
        /* ESP-07/08: fruit count + hide only when chops are confirmed 0 (250ms). */
        if (e->kind == 'T') {
            esp_tree_refresh(e, now_vis);
            if (e->chop_remaining == 0) continue;
        }
        float cx = e->x, cy = e->y, cz = e->z;
        if (g_spherePos) {
            float w3[3] = { e->x, e->y, e->z };
            void *spargs[1] = { w3 };
            void *sexc = NULL;
            void *sv = invoke(g_spherePos, NULL, spargs, &sexc);
            if (sv && !sexc) {
                float *q = (float *)unbox(sv);
                cx = q[0]; cy = q[1]; cz = q[2];
            }
        }
        float vx = 0, vy = 0;
        if (esp_clip_w(vm, pm, cx, cy, cz, &vx, &vy) < 0) continue;
        if (vx < 0 || vx > 1 || vy < 0 || vy > 1) continue;
        int pos = on;
        for (int j = 0; j < on; j++) if (dist < od[j]) { pos = j; break; }
        if (pos < ESP_MAX) {
            int lim = on < ESP_MAX ? on : ESP_MAX - 1;
            for (int j = lim; j > pos; j--) {
                ox[j] = ox[j - 1]; oy[j] = oy[j - 1]; od[j] = od[j - 1]; ok[j] = ok[j - 1];
                memcpy(oname[j], oname[j - 1], 40);
                ostar[j] = ostar[j - 1]; oshiny[j] = oshiny[j - 1]; oguid[j] = oguid[j - 1];
                ofruit[j] = ofruit[j - 1];
            }
            ox[pos] = vx; oy[pos] = vy; od[pos] = dist; ok[pos] = e->kind;
            memcpy(oname[pos], e->name, 40);
            ostar[pos] = e->star; oshiny[pos] = e->shiny; oguid[pos] = e->guid;
            ofruit[pos] = e->kind == 'T' ? e->fruit_count : -1;
            if (on < ESP_MAX) on++;
        }
    }
    for (int j = 0; j < nn; j++) g_near_idx[j] = nidx[j];
    g_near_n = nn;
    pthread_mutex_lock(&g_esp_lock);
    g_esp_n = on;
    for (int i = 0; i < on; i++) {
        g_esp_pts[i].vx = ox[i]; g_esp_pts[i].vy = oy[i]; g_esp_pts[i].dist = od[i]; g_esp_pts[i].kind = ok[i];
        memcpy(g_esp_pts[i].name, oname[i], 40);
        g_esp_pts[i].star = ostar[i]; g_esp_pts[i].shiny = oshiny[i]; g_esp_pts[i].guid = oguid[i];
        g_esp_pts[i].fruit = ofruit[i];
    }
    pthread_mutex_unlock(&g_esp_lock);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    g_esp_ms = (float)((t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1000000.0);
    if ((g_ec_tick % 100) == 0) LOGI("esp2: entities=%d shown=%d %.1fms sphere ok=%u fail=%u", cnt, on, (double)g_esp_ms, g_sphere_ok, g_sphere_fail);
}

static void esp_probe_once(void) {
    if (!g_mGetMgr || !g_mGetAll || !g_invoke || !g_unbox) return;
    typedef void *(*InvokeFn)(void *, void *, void **, void **);
    InvokeFn invoke = (InvokeFn)g_invoke;
    void *(*unbox)(void *) = (void *(*)(void *))g_unbox;
    void *(*objClass)(void *) = (void *(*)(void *))g_t[157];
    void *(*getMethod)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
    void *exc = NULL;
    void *mgr = invoke(g_mGetMgr, NULL, NULL, &exc);
    if (!mgr || exc) { LOGI("esp: no manager exc=%p", exc); return; }
    void *list = invoke(g_mGetAll, mgr, NULL, &exc);
    if (!list || exc) { LOGI("esp: no list exc=%p", exc); return; }
    void *lcls = objClass(list);
    void *mCount = getMethod(lcls, "get_Count", 0);
    if (!mCount) { LOGI("esp: no get_Count"); return; }
    void *cntObj = invoke(mCount, list, NULL, &exc);
    int cnt = (cntObj && !exc) ? *(int *)unbox(cntObj) : -1;
    g_esp_count = cnt;
    LOGI("esp: list=%p count=%d", list, cnt);
    if (cnt <= 0) return;
    void *mItem = getMethod(lcls, "get_Item", 1);
    if (!mItem) { LOGI("esp: no get_Item"); return; }
    int maxn = cnt > 15 ? 15 : cnt;
    for (int i = 0; i < maxn; i++) {
        int idx = i;
        void *args[1] = { &idx };
        void *eexc = NULL;
        void *eo = invoke(mItem, list, args, &eexc);
        if (!eo || eexc) continue;
        unsigned char *ed = (unsigned char *)unbox(eo);
        uint64_t guid = 0;
        memcpy(&guid, ed, 8);
        float px = 0, py = 0, pz = 0;
        if (g_qGetRealPos) {
            void *pargs[1] = { ed };
            void *pexc = NULL;
            void *pv = invoke(g_qGetRealPos, NULL, pargs, &pexc);
            if (pv && !pexc) {
                float *f = (float *)unbox(pv);
                px = f[0]; py = f[1]; pz = f[2];
            }
        }
        const char *kind = "?";
        bool b = false;
        if (g_qIsPlayer) {
            bool v = false;
            void *ba[2] = { ed, &v };
            void *bx = NULL;
            invoke(g_qIsPlayer, NULL, ba, &bx);
            if (!bx && v) kind = "player";
        }
        if (!strcmp(kind, "?") && g_qIsNpc) {
            bool v = false;
            void *ba[1] = { ed };
            void *bx = NULL;
            void *r = invoke(g_qIsNpc, NULL, ba, &bx);
            if (r && !bx) v = *(unsigned char *)unbox(r);
            if (v) kind = "npc";
        }
        if (!strcmp(kind, "?") && g_qIsDrop) {
            bool v = false;
            void *ba[1] = { ed };
            void *bx = NULL;
            void *r = invoke(g_qIsDrop, NULL, ba, &bx);
            if (r && !bx) v = *(unsigned char *)unbox(r);
            if (v) kind = "drop";
        }
        if (!strcmp(kind, "?") && g_qIsGadget) {
            bool v = false;
            void *ba[1] = { ed };
            void *bx = NULL;
            void *r = invoke(g_qIsGadget, NULL, ba, &bx);
            if (r && !bx) v = *(unsigned char *)unbox(r);
            if (v) kind = "gadget";
        }
        LOGI("esp[%d]: guid=%llu pos=(%.1f,%.1f,%.1f) %s", i, (unsigned long long)guid, (double)px, (double)py, (double)pz, kind);
        (void)b;
    }
}
static volatile int g_action = 0;
static volatile float g_action_value = 0.0f;
static char g_status[256] = "状态: 初始化中";
static pthread_mutex_t g_status_lock = PTHREAD_MUTEX_INITIALIZER;

static void set_status(const char *s) {
    pthread_mutex_lock(&g_status_lock);
    snprintf(g_status, sizeof(g_status), "%s", s);
    pthread_mutex_unlock(&g_status_lock);
}

/* ---- il2cpp api table (slots verified from PC il2cpp_table.hpp) ---- */

static void *fc_scan(void *img, const char *ns, const char *name, const char *anchor) {
    if (!img || !name) return NULL;
    size_t (*class_count)(void *) = (size_t (*)(void *))g_t[213];
    void *(*class_at)(void *, size_t) = (void *(*)(void *, size_t))g_t[214];
    const char *(*class_name)(void *) = (const char *(*)(void *))g_t[46];
    const char *(*class_ns)(void *) = (const char *(*)(void *))g_t[48];
    void *(*class_methods)(void *, void **) = (void *(*)(void *, void **))g_t[43];
    const char *(*method_name)(void *) = (const char *(*)(void *))g_t[139];
    void *found = NULL;
    size_t cc = class_count(img);
    for (size_t i = 0; i < cc; i++) {
        void *c = class_at(img, i);
        if (!c) continue;
        const char *cn = class_name(c);
        const char *cns = class_ns(c);
        if (!cn || !cns || strcmp(cn, name) != 0 || strcmp(cns, ns) != 0) continue;
        if (anchor) {
            int hit = 0;
            void *it = NULL;
            for (int k = 0; k < 500; k++) {
                void *m = class_methods(c, &it);
                if (!m) break;
                const char *mn = method_name(m);
                if (mn && !strcmp(mn, anchor)) { hit = 1; break; }
            }
            if (!hit) continue;
        }
        if (found && found != c) { LOGI("fc_scan: ambiguous %s.%s", ns, name); return NULL; }
        found = c;
    }
    return found;
}

static void dump_fields(void *cls, const char *label, int maxn) {
    void *(*get_fields)(void *, void **) = (void *(*)(void *, void **))g_t[37];
    const char *(*fname)(void *) = (const char *(*)(void *))g_t[82];
    size_t (*foffset)(void *) = (size_t (*)(void *))g_t[84];
    void *(*ftype)(void *) = (void *(*)(void *))g_t[85];
    const char *(*tname)(void *) = (const char *(*)(void *))g_t[201];
    if (!cls) return;
    void *it = NULL;
    int n = 0;
    while (n < maxn) {
        void *f = get_fields(cls, &it);
        if (!f) break;
        const char *tn = tname(ftype(f));
        LOGI("%s field[%d] %s : %s @0x%zx", label, n, fname(f), tn ? tn : "?", foffset(f));
        n++;
    }
}

static void find_self_dir(void *sym) {
    Dl_info info;
    if (dladdr(sym, &info) && info.dli_fname) {
        const char *p = strrchr(info.dli_fname, '/');
        if (p) {
            size_t n = (size_t)(p - info.dli_fname);
            if (n >= sizeof(g_dir)) n = sizeof(g_dir) - 1;
            memcpy(g_dir, info.dli_fname, n);
            g_dir[n] = 0;
        }
    }
}

/* ESP-03/07/08/09/10 bindings via BASE-01/02/03 exact signatures. */
static void esp_aux_bind(void) {
    if (!g_img_cs) return;
    void *trees = fc_scan(g_img_cs, "", "Trees", "GetFruitCount");
    const char *ent_param[1] = { "miHoYo.HYG.Entities.Entity" };
    if (trees) {
        g_treesFruit = find_method_exact(trees, "GetFruitCount", 1, "System.Int32", ent_param, 1);
        g_treesDrop = find_method_exact(trees, "GetDropCount", 1, "System.Int32", ent_param, 1);
    }
    void *tagCls = find_class_in_image(g_img_cs, "miHoYo.HYG.GameplayTags", "EntityTagTags");
    if (tagCls && g_t[42]) {
        g_fTree = ((void *(*)(void *, const char *))g_t[42])(tagCls, "organism_plant_tree");
        if (g_fTree) g_treeTag = static_tag(g_fTree);
    }
    void *ui = fc_scan(g_img_cs, "miHoYo.HYG.UI", "CsUIUtil", "SetEntityPositionByGuid");
    if (ui) {
        const char *guid_param[1] = { "System.UInt64" };
        g_flowerInfo = find_method_exact(ui, "GetFlowerInfoByGuid", 1, "Proto.FlowerEntityInfo", guid_param, 1);
    }
    void *common = find_image_named("Assembly-Common");
    g_flowerCls = common ? find_class_in_image(common, "Proto", "FlowerEntityInfo") : NULL;
    if (!g_flowerCls) g_flowerCls = find_class_all("FlowerEntityInfo");
    if (g_flowerCls) g_flowerHarvested = get_prop(g_flowerCls, "IsHarvested", "System.Boolean");
    g_aux_bound_ms = now_ms();
    g_aux_summary_logged = 0;
}

static void *probe_thread(void *arg) {
    (void)arg;
    void *il2 = NULL;
    for (int i = 0; i < 240; i++) {
        il2 = dlopen("libil2cpp.so", RTLD_NOLOAD | RTLD_NOW);
        if (il2) break;
        usleep(100 * 1000);
    }
    if (!il2) { LOGI("probe: libil2cpp not loaded"); return NULL; }
    LOGI("probe: libil2cpp loaded, waiting 10s for il2cpp init...");
    sleep(10);
    if (g_vm && g_overlay_cls && g_overlay_show) {
        JNIEnv *env = NULL;
        if ((*g_vm)->AttachCurrentThread(g_vm, &env, NULL) == JNI_OK && env) {
            (*env)->CallStaticVoidMethod(env, g_overlay_cls, g_overlay_show);
            if ((*env)->ExceptionCheck(env)) {
                LOGI("probe: overlay show threw:");
                (*env)->ExceptionDescribe(env);
                (*env)->ExceptionClear(env);
            }
            LOGI("probe: overlay show called");
        }
    } else {
        LOGI("probe: overlay class not found (cls=%p show=%p)", g_overlay_cls, g_overlay_show);
    }
    void *sym = dlsym(il2, "il2cpp_get_api_table");
    if (!sym) { LOGI("probe: get_api_table missing"); return NULL; }
    void (*get_tbl)(void *) = (void (*)(void *))sym;
    memset(g_t, 0, sizeof(g_t));
    get_tbl(g_t);
    int nonnull = 0;
    for (int i = 0; i < 240; i++) if (g_t[i]) nonnull++;
    LOGI("probe: table nonnull=%d", nonnull);

    void *(*domain_get)(void) = (void *(*)(void))g_t[71];
    void *dom = domain_get();
    if (!dom) { LOGI("probe: no domain"); return NULL; }
    void *(*thread_attach)(void *) = (void *(*)(void *))g_t[185];
    thread_attach(dom);

    void **(*get_asms)(void *, size_t *) = (void **(*)(void *, size_t *))g_t[73];
    size_t n = 0;
    void **asms = get_asms(dom, &n);
    LOGI("probe: assemblies count=%zu", n);
    void *(*asm_get_image)(void *) = (void *(*)(void *))g_t[24];
    const char *(*img_get_name)(void *) = (const char *(*)(void *))g_t[210];
    void *img_cs = NULL, *img_core = NULL;
    for (size_t i = 0; i < n; i++) {
        void *img = asm_get_image(asms[i]);
        const char *nm = img ? img_get_name(img) : NULL;
        if (nm && !strcmp(nm, "Assembly-CSharp.dll")) { img_cs = img; g_img_cs = img; }
        if (nm && !strcmp(nm, "UnityEngine.CoreModule.dll")) { img_core = img; g_img_core = img; }
    }
    LOGI("probe: img_cs=%p img_core=%p", img_cs, img_core);
    if (!img_cs) return NULL;

    /* 1) anchor-based class resolution */
    void *player = fc_scan(img_cs, "", "Player", "GetEntityControlledByLocalPlayer");
    LOGI("probe: Player(anchor)=%p", player);
    void *entity = fc_scan(img_cs, "miHoYo.HYG.Entities", "Entity", NULL);
    LOGI("probe: Entity=%p", entity);
    void *eqe = fc_scan(img_cs, "miHoYo.HYG.Entities", "EntityQueryExtension", NULL);
    LOGI("probe: EntityQueryExtension=%p", eqe);

    /* 2) value size + fields of Entity */
    if (entity) {
        uint32_t (*vsize)(void *, uint32_t *) = (uint32_t (*)(void *, uint32_t *))g_t[54];
        uint32_t align = 0;
        uint32_t sz = vsize(entity, &align);
        LOGI("probe: Entity valueSize=%u align=%u", sz, align);
        dump_fields(entity, "Entity", 12);
    }

    /* 3) methods */
    if (player) {
        void *(*get_method)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
        void *(*ret_type)(void *) = (void *(*)(void *))g_t[137];
        const char *(*tname)(void *) = (const char *(*)(void *))g_t[201];
        int (*pcount)(void *) = (int (*)(void *))g_t[145];
        void *m = get_method(player, "GetEntityControlledByLocalPlayer", 0);
        LOGI("probe: Player.GetEntityControlledByLocalPlayer=%p ret=%s params=%d", m,
             m ? tname(ret_type(m)) : "?", m ? pcount(m) : -1);
        g_mPlayerGet = m;
    }
    if (eqe) {
        void *(*get_method)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
        void *(*ret_type)(void *) = (void *(*)(void *))g_t[137];
        const char *(*tname)(void *) = (const char *(*)(void *))g_t[201];
        int (*pcount)(void *) = (int (*)(void *))g_t[145];
        void *m = get_method(eqe, "GetPosition", 1);
        void *m2 = get_method(eqe, "GetPosition", -1);
        LOGI("probe: EQE.GetPosition(1)=%p ret=%s params=%d ; (-1)=%p", m, m ? tname(ret_type(m)) : "?", m ? pcount(m) : -1, m2);
        g_mPos = m;
    }
    if (img_core) {
        void *time = fc_scan(img_core, "UnityEngine", "Time", NULL);
        LOGI("probe: Time=%p", time);
        if (time) {
            void *(*get_method)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
            void *gm = get_method(time, "get_timeScale", 0);
            void *sm = get_method(time, "set_timeScale", 1);
            LOGI("probe: Time.get_timeScale=%p set_timeScale=%p", gm, sm);
            g_timeGet = gm;
            g_timeSet = sm;
        }
    }
    {
        void *locomotion = fc_scan(img_cs, "", "Locomotion", NULL);
        if (locomotion) {
            void *(*get_method)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
            g_teleport = get_method(locomotion, "TryResolveAndSetPosition", 5);
            LOGI("probe: Locomotion=%p teleport=%p", locomotion, g_teleport);
        }
    }
    {
        void *(*get_method)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
        void *entitiesCls = fc_scan(img_cs, "", "Entities", "GetCurrentSceneEntityManager");
        if (entitiesCls) g_mGetMgr = get_method(entitiesCls, "GetCurrentSceneEntityManager", 0);
        void *emCls = fc_scan(img_cs, "miHoYo.HYG.Entities", "EntityManager", "DontUseThis_GetAllEntity");
        if (emCls) g_mGetAll = get_method(emCls, "DontUseThis_GetAllEntity", 0);
        if (eqe) {
            g_qGetRealPos = get_method(eqe, "GetRealPosition", 1);
            g_qIsPlayer = get_method(eqe, "IsPlayer", 2);
            g_qIsNpc = get_method(eqe, "IsNpc", 1);
            g_qIsDrop = get_method(eqe, "IsDropItem", 1);
            g_qIsGadget = get_method(eqe, "IsGadget", 1);
            g_qDisplayName = get_method(eqe, "GetDisplayName", 1);
            g_qHasTag = get_method(eqe, "HasTag", 2);
        }
        void *tagCls = fc_scan(img_cs, "miHoYo.HYG.GameplayTags", "EntityTagTags", NULL);
        if (tagCls) {
            g_tagCls = tagCls;
            void *(*get_field)(void *, const char *) = (void *(*)(void *, const char *))g_t[42];
            void (*static_get)(void *, void *) = (void (*)(void *, void *))g_t[90];
            void *fFish = get_field(tagCls, "organism_animal_fish");
            void *fBeach = get_field(tagCls, "organism_animal_sealife_ctidalcreaturecategory");
            if (!fBeach) fBeach = get_field(tagCls, "organism_animal_sealife");
            if (fFish) static_get(fFish, &g_fishTag);
            if (fBeach) static_get(fBeach, &g_beachTag);
            g_fFish = fFish;
            g_fBeach = fBeach;
            void *fSealife = get_field(tagCls, "organism_animal_sealife");
            void *fInsect = get_field(tagCls, "organism_animal_landcreature_insect");
            g_fSealife = fSealife;
            g_fInsect = fInsect;
            for (int ck = 0; ck < COLLECT_TAG_N; ck++) {
                g_collectFields[ck] = get_field(tagCls, kCollectTagNames[ck]);
            }
            g_fFurniture = get_field(tagCls, "furniture");
            g_fSpecial = get_field(tagCls, "specialitem");
            g_fCrare = get_field(tagCls, "crare");
            g_fCrareRare = get_field(tagCls, "crare_rare");
            g_fCrareEpic = get_field(tagCls, "crare_epic");
            g_fCrareLegend = get_field(tagCls, "crare_legendary");
            g_fRankBase = get_field(tagCls, "ingredients_ingredients_rank");
            g_fRankGolden = get_field(tagCls, "ingredients_ingredients_rank_ingredients_golden");
            g_fRankPurple = get_field(tagCls, "ingredients_ingredients_rank_ingredients_purple");
            void *actCls = fc_scan(img_cs, "miHoYo.HYG.GameplayTags", "InteractionTags", NULL);
            if (actCls) g_fInsectSlot = get_field(actCls, "interaction_avatar_tool_catch_insectnet");
            void *interCls = fc_scan(img_cs, "", "Interaction", "HasSlot");
            g_interCls = interCls;
            if (interCls) {
                g_hasSlot = get_method(interCls, "HasSlot", 2);
                g_simPress = get_method(interCls, "SimulateButtonPress", 5);
                g_simPhase = get_method(interCls, "SimulateButtonPhase", 3);
                g_bestSlot = get_method(interCls, "GetBestSlotByTag", 3);
                g_canInteract = get_method(interCls, "CanInteractFrom", 4);
                g_currentTag = get_method(interCls, "GetCurrentInteractTag", 1);
                g_triggerInter = get_method(interCls, "TriggerInteraction", 3);
                g_tryInter = get_method(interCls, "TryInteract", 4);
                g_currentTarget = get_method(interCls, "GetCurrentInteractTarget", 1);
            }
            if (actCls) {
                for (int a = 0; a < 8; a++) g_interTagFields[a] = get_field(actCls, kInterTagNames[a]);
            }
            void *phCls = fc_scan(img_cs, "miHoYo.HYG.Entities", "InteractionButtonPhase", NULL);
            if (phCls) {
                void (*sget)(void *, void *) = (void (*)(void *, void *))g_t[90];
                void *fd = get_field(phCls, "Down");
                void *fu = get_field(phCls, "ShortUp");
                if (fd) sget(fd, &g_phaseDown);
                if (fu) sget(fu, &g_phaseUp);
            }
            LOGI("probe: auto bindings press=%p phase=%p bestSlot=%p phases=%d/%d", g_simPress, g_simPhase, g_bestSlot, g_phaseDown, g_phaseUp);
            if (interCls) {
                void *mitI = NULL;
                int mcI = 0;
                void *(*gmI)(void *, void **) = (void *(*)(void *, void **))g_t[43];
                const char *(*mnI)(void *) = (const char *(*)(void *))g_t[139];
                int (*pcI)(void *) = (int (*)(void *))g_t[145];
                for (int k = 0; k < 600 && mcI < 300; k++) {
                    void *m = gmI(interCls, &mitI);
                    if (!m) break;
                    const char *n = mnI(m);
                    if (n && 1) {
                        LOGI("im: %s/%d", n, pcI ? pcI(m) : -1);
                        if (!strcmp(n, "TryInteract") || !strcmp(n, "TriggerInteraction") || !strcmp(n, "SimulateButtonPress") ||
                            !strcmp(n, "GetCurrentInteractTarget")) {
                            void *(*gp)(void *, int) = (void *(*)(void *, int))g_t[146];
                            const char *(*tn)(void *) = (const char *(*)(void *))g_t[201];
                            int np = pcI ? pcI(m) : 0;
                            for (int pi = 0; pi < np && pi < 8; pi++) {
                                const char *ptn = tn ? tn(gp(m, pi)) : "?";
                                LOGI("   p%d: %s", pi, ptn ? ptn : "?");
                            }
                        }
                        mcI++;
                    }
                }
            }
            LOGI("probe: sealife=%p insect=%p insectSlot=%p hasSlot=%p", fSealife, fInsect, g_fInsectSlot, g_hasSlot);
            ensure_tags();
            LOGI("probe: tagCls=%p fFish=%p fBeach=%p fish=0x%x beach=0x%x", tagCls, fFish, fBeach, g_fishTag, g_beachTag);
            void *(*fields_fn)(void *, void **) = (void *(*)(void *, void **))g_t[37];
            const char *(*fname_fn)(void *) = (const char *(*)(void *))g_t[82];
            void *fit = NULL;
            int fn_total = 0, fn_shown = 0;
            for (int k = 0; k < 4000; k++) {
                void *f = fields_fn(tagCls, &fit);
                if (!f) break;
                fn_total++;
                const char *fn = fname_fn(f);
                if (fn && fn_shown < 120 && (strstr(fn, "fish") || strstr(fn, "Fish") || strstr(fn, "sealife") || strstr(fn, "animal")
                        || strstr(fn, "star") || strstr(fn, "shiny") || strstr(fn, "Shiny") || strstr(fn, "rainbow")
                        || strstr(fn, "color") || strstr(fn, "variant") || strstr(fn, "rare") || strstr(fn, "quality")
                        || strstr(fn, "grade") || strstr(fn, "brilliant") || strstr(fn, "rank"))) {
                    LOGI("tagfield: %s", fn);
                    fn_shown++;
                }
            }
            LOGI("probe: tagCls fields total=%d", fn_total);
            {
                void *fit4 = NULL;
                for (int k = 0; k < 4000; k++) {
                    void *f = fields_fn(tagCls, &fit4);
                    if (!f) break;
                    const char *fn = fname_fn(f);
                    if (fn && strstr(fn, "ingredients_ingredients_rank_ingredients_")) {
                        LOGI("ranktag: %s", fn);
                    }
                }
            }
            void *fit2 = NULL;
            for (int k = 0; k < 4000; k++) {
                void *f = fields_fn(tagCls, &fit2);
                if (!f) break;
                const char *fn = fname_fn(f);
                if (fn && (strstr(fn, "crare") || strstr(fn, "rainbow") || strstr(fn, "variant") || strstr(fn, "shiny") || strstr(fn, "crare_"))) {
                    LOGI("tag2: %s", fn);
                }
            }
            if (eqe) {
                void *(*class_methods)(void *, void **) = (void *(*)(void *, void **))g_t[43];
                const char *(*mname_fn)(void *) = (const char *(*)(void *))g_t[139];
                void *mit = NULL;
                int mcnt = 0;
                for (int k = 0; k < 3000; k++) {
                    void *m = class_methods(eqe, &mit);
                    if (!m) break;
                    const char *mn = mname_fn(m);
                    if (mn && (strstr(mn, "Fish") || strstr(mn, "Creature") || strstr(mn, "Rare") || strstr(mn, "Star") ||
                               strstr(mn, "Variant") || strstr(mn, "Color") || strstr(mn, "Quality") || strstr(mn, "Grade") ||
                               strstr(mn, "Rank") || strstr(mn, "Size"))) {
                        if (mcnt < 120) { LOGI("eqem: %s", mn); mcnt++; }
                    }
                }
                LOGI("eqem scan done shown=%d", mcnt);
            }
        }
        void *creatureCls = fc_scan(img_cs, "", "Creature", "IsBioBeachCatchable");
        if (creatureCls) {
            g_catchable = get_method(creatureCls, "IsBioBeachCatchable", 1);
            g_colorVariant = get_method(creatureCls, "GetCreatureColorVariantId", 1);
        }
        LOGI("probe: colorVariant=%p rareTags=%x/%x/%x/%x", g_colorVariant, g_tagCrare, g_tagCrareRare, g_tagCrareEpic, g_tagCrareLegend);
        if (entity) g_getConfigId = get_method(entity, "get_ConfigId", 0);
        void *cfgCls = fc_scan(img_cs, "", "B153BE934122BE77", "B0C1769E23BB48C5");
        if (cfgCls) g_configHasTag = get_method(cfgCls, "B0C1769E23BB48C5", 2);
        if (entity) {
            void *cfgProp = get_prop(entity, "ConfigId", "System.UInt32");
            if (cfgProp) g_getConfigId = cfgProp;
        }
        if (cfgCls) {
            const char *cfgParams[2] = { "System.UInt32", "miHoYo.HYG.GameplayTags.GameplayTag" };
            void *cfgExact = find_method_exact(cfgCls, "B0C1769E23BB48C5", 1, "System.Boolean", cfgParams, 2);
            if (cfgExact) g_configHasTag = cfgExact;
        }
        void *uiUtil = fc_scan(img_cs, "miHoYo.HYG.UI", "CsUIUtil", "SetEntityPositionByGuid");
        if (uiUtil) g_setPos = get_method(uiUtil, "SetEntityPositionByGuid", 4);
        LOGI("probe: getConfigId=%p configHasTag=%p setPos=%p", g_getConfigId, g_configHasTag, g_setPos);
        esp_aux_bind();
        LOGI("probe: creature tags fish=0x%x beach=0x%x hasTag=%p catchable=%p", g_fishTag, g_beachTag, g_qHasTag, g_catchable);
        {
            size_t cc = ((size_t (*)(void *))g_t[213])(img_cs);
            void *(*cat)(void *, size_t) = (void *(*)(void *, size_t))g_t[214];
            const char *(*cname_fn)(void *) = (const char *(*)(void *))g_t[46];
            int shown = 0;
            for (size_t i = 0; i < cc; i++) {
                void *c = cat(img_cs, i);
                if (!c) continue;
                const char *nm = cname_fn(c);
                if (!nm) continue;
                if (strstr(nm, "Fish") || strstr(nm, "Shiny") || strstr(nm, "Rainbow") || strstr(nm, "Rarity") ||
                    strstr(nm, "Variant") || strstr(nm, "Brilliant") || strstr(nm, "Colorful") || strstr(nm, "Star")) {
                    if (shown < 120) { LOGI("cls2: %s", nm); shown++; }
                }
            }
            LOGI("cls2 scan done shown=%d", shown);
            int fshown = 0, cshown = 0;
            for (size_t i = 0; i < cc; i++) {
                void *c = cat(img_cs, i);
                if (!c) continue;
                const char *nm = cname_fn(c);
                if (!nm) continue;
                if (strstr(nm, "Fish") && fshown < 200) { LOGI("fishcls: %s", nm); fshown++; }
                if (strstr(nm, "Creature") && cshown < 200) { LOGI("crcls: %s", nm); cshown++; }
                if (!strcmp(nm, "CodexCreatureData") || !strcmp(nm, "CsCreatureUtil") || !strcmp(nm, "Creature") ||
                    !strcmp(nm, "FishingPrivateUtil") || !strcmp(nm, "GetBCodexCreatureStarScoreCfgNode") ||
                    !strcmp(nm, "CreatureResource")) {
                    LOGI("class2: %s", nm);
                    void *(*fields_fn2)(void *, void **) = (void *(*)(void *, void **))g_t[37];
                    const char *(*fname_fn2)(void *) = (const char *(*)(void *))g_t[82];
                    void *fit3 = NULL;
                    int fc = 0;
                    for (int k = 0; k < 300; k++) {
                        void *f = fields_fn2(c, &fit3);
                        if (!f) break;
                        const char *fn = fname_fn2(f);
                        if (fn && fc < 80) { LOGI("  f: %s", fn); fc++; }
                    }
                    void *(*class_methods2)(void *, void **) = (void *(*)(void *, void **))g_t[43];
                    const char *(*mname_fn2)(void *) = (const char *(*)(void *))g_t[139];
                    void *mit2 = NULL;
                    int mc = 0;
                    for (int k = 0; k < 300; k++) {
                        void *m = class_methods2(c, &mit2);
                        if (!m) break;
                        const char *mn = mname_fn2(m);
                        if (mn && mc < 80) { LOGI("  m: %s", mn); mc++; }
                    }
                }
            }
            LOGI("fishcls=%d crcls=%d", fshown, cshown);
            int diag = 0;
            void *(*fields_fn3)(void *, void **) = (void *(*)(void *, void **))g_t[37];
            const char *(*fname_fn3)(void *) = (const char *(*)(void *))g_t[82];
            void *(*methods_fn3)(void *, void **) = (void *(*)(void *, void **))g_t[43];
            const char *(*mname_fn3)(void *) = (const char *(*)(void *))g_t[139];
            for (size_t i = 0; i < cc && diag < 200; i++) {
                void *c = cat(img_cs, i);
                if (!c) continue;
                const char *nm = cname_fn(c);
                if (!nm) continue;
                if (!(strstr(nm, "Fish") || strstr(nm, "Fishing"))) continue;
                void *it = NULL;
                for (int k = 0; k < 300; k++) {
                    void *f = fields_fn3(c, &it);
                    if (!f) break;
                    const char *fn = fname_fn3(f);
                    if (fn && (strstr(fn, "Star") || strstr(fn, "Score") || strstr(fn, "Size") || strstr(fn, "Color") ||
                               strstr(fn, "Rare") || strstr(fn, "Quality") || strstr(fn, "Grade") || strstr(fn, "Variant"))) {
                        if (diag < 200) { LOGI("fdiag: %s.%s", nm, fn); diag++; }
                    }
                }
                it = NULL;
                for (int k = 0; k < 400; k++) {
                    void *m = methods_fn3(c, &it);
                    if (!m) break;
                    const char *mn = mname_fn3(m);
                    if (mn && (strstr(mn, "Star") || strstr(mn, "Score") || strstr(mn, "Size") || strstr(mn, "Color") ||
                               strstr(mn, "Rare") || strstr(mn, "Quality") || strstr(mn, "Grade") || strstr(mn, "Variant"))) {
                        if (diag < 200) { LOGI("mdiag: %s.%s", nm, mn); diag++; }
                    }
                }
            }
            LOGI("diag done=%d", diag);
            {
                int icn = 0;
                for (size_t i = 0; i < cc && icn < 150; i++) {
                    void *c = cat(img_cs, i);
                    if (!c) continue;
                    const char *nm = cname_fn(c);
                    if (nm && (strstr(nm, "Interact") || strstr(nm, "Gather") || strstr(nm, "Harvest"))) {
                        LOGI("icls: %s", nm);
                        icn++;
                    }
                }
                for (size_t i = 0; i < cc; i++) {
                    void *c = cat(img_cs, i);
                    if (!c) continue;
                    const char *nm = cname_fn(c);
                    if (nm && (!strcmp(nm, "InteractionManager") || !strcmp(nm, "InteractionButtonSlot") ||
                               !strcmp(nm, "InteractionUIKey") || !strcmp(nm, "miHoYoHYGLuaBridgeCsInteractionManagerUtilWrap"))) {
                        LOGI("imcls: %s", nm);
                        if (!strcmp(nm, "InteractionManager")) {
                            void *fit5 = NULL;
                            int k5 = 0;
                            int (*fflags5)(void *) = (int (*)(void *))g_t[81];
                            void *(*ftype5)(void *) = (void *(*)(void *))g_t[85];
                            const char *(*tname5)(void *) = (const char *(*)(void *))g_t[201];
                            for (int k = 0; k < 200 && k5 < 80; k++) {
                                void *f = fields_fn3(c, &fit5);
                                if (!f) break;
                                const char *fn2 = fname_fn3(f);
                                int fl5 = fflags5 ? fflags5(f) : 0;
                                const char *tn5 = (tname5 && ftype5) ? tname5(ftype5(f)) : "?";
                                if (fn2) { LOGI("  IMF: %s %s %s", (fl5 & 0x10) ? "ST" : "IN", tn5 ? tn5 : "?", fn2); k5++; }
                            }
                        }
                        void *it = NULL;
                        int k2 = 0;
                        void *(*gmi)(void *, void **) = (void *(*)(void *, void **))g_t[43];
                        const char *(*mni)(void *) = (const char *(*)(void *))g_t[139];
                        int (*pci)(void *) = (int (*)(void *))g_t[145];
                        for (int k = 0; k < 300 && k2 < 120; k++) {
                            void *m = gmi(c, &it);
                            if (!m) break;
                            const char *n = mni(m);
                            if (n) { LOGI("  IM: %s/%d", n, pci ? pci(m) : -1); k2++; }
                        }
                    }
                }
            }
            for (size_t i = 0; i < cc; i++) {
                void *c = cat(img_cs, i);
                if (!c) continue;
                const char *nm = cname_fn(c);
                if (!nm) continue;
                if (!strcmp(nm, "FishCfg") || !strcmp(nm, "FishByIdExtension") || !strcmp(nm, "FishByTagExtension") ||
                    !strcmp(nm, "Fish")) {
                    LOGI("fclass2: %s", nm);
                    void *it = NULL;
                    int fc2 = 0;
                    for (int k = 0; k < 200 && fc2 < 80; k++) {
                        void *f = fields_fn3(c, &it);
                        if (!f) break;
                        const char *fn = fname_fn3(f);
                        if (fn) { LOGI("  ff: %s", fn); fc2++; }
                    }
                    it = NULL;
                    for (int k = 0; k < 300 && fc2 < 120; k++) {
                        void *m = methods_fn3(c, &it);
                        if (!m) break;
                        const char *mn = mname_fn3(m);
                        if (mn) { LOGI("  fm: %s", mn); fc2++; }
                    }
                }
            }
            if (eqe) {
                void *it = NULL;
                int mc2 = 0;
                for (int k = 0; k < 2000 && mc2 < 60; k++) {
                    void *m = methods_fn3(eqe, &it);
                    if (!m) break;
                    const char *mn = mname_fn3(m);
                    if (mn && (strstr(mn, "Component") || strstr(mn, "Get") || strstr(mn, "Try") || strstr(mn, "Config"))) {
                        LOGI("  eqem2: %s", mn); mc2++;
                    }
                }
            }
            for (size_t i = 0; i < cc; i++) {
                void *c = cat(img_cs, i);
                if (!c) continue;
                const char *nm = cname_fn(c);
                if (!nm) continue;
                if (!strcmp(nm, "Fish")) {
                    LOGI("FishAllFields:");
                    void *it = NULL;
                    int nf = 0;
                    int (*fflags)(void *) = (int (*)(void *))g_t[81];
                    void *(*ftype)(void *) = (void *(*)(void *))g_t[85];
                    const char *(*tname)(void *) = (const char *(*)(void *))g_t[201];
                    for (int k = 0; k < 600 && nf < 200; k++) {
                        void *f = fields_fn3(c, &it);
                        if (!f) break;
                        const char *fn = fname_fn3(f);
                        int fl = fflags ? fflags(f) : 0;
                        const char *tn = (tname && ftype) ? tname(ftype(f)) : "?";
                        if (fn) { LOGI("  F: %s %s %s", (fl & 0x10) ? "ST" : "IN", tn ? tn : "?", fn); nf++; }
                    }
                }
                if (!strcmp(nm, "Entities")) {
                    LOGI("EntitiesMethods:");
                    void *it = NULL;
                    int nmc = 0;
                    for (int k = 0; k < 600 && nmc < 200; k++) {
                        void *m = methods_fn3(c, &it);
                        if (!m) break;
                        const char *mn = mname_fn3(m);
                        if (mn) { LOGI("  EM: %s", mn); nmc++; }
                    }
                }
            }
        }
        void *camCls = fc_scan(img_cs, "", "Camera", "GetMainCamera");
        if (camCls) g_mGetMainCam = get_method(camCls, "GetMainCamera", 0);
        void *ucam = fc_scan(img_core, "UnityEngine", "Camera", NULL);
        if (ucam) {
            g_mWorldToCam = get_method(ucam, "get_worldToCameraMatrix", 0);
            g_mProj = get_method(ucam, "get_projectionMatrix", 0);
        }
        LOGI("probe: esp bindings mgr=%p getAll=%p realPos=%p isPlayer=%p npc=%p drop=%p gadget=%p",
             g_mGetMgr, g_mGetAll, g_qGetRealPos, g_qIsPlayer, g_qIsNpc, g_qIsDrop, g_qIsGadget);
        LOGI("probe: cam GetMainCamera=%p w2c=%p proj=%p", g_mGetMainCam, g_mWorldToCam, g_mProj);
        void *sphereCls = fc_scan(img_cs, "", "SphereLandCharacter", "GetSpherePosition");
        if (sphereCls) g_spherePos = get_method(sphereCls, "GetSpherePosition", 1);
        LOGI("probe: spherePos=%p", g_spherePos);
        /* heavy probe-time scans disabled for stability */
        (void)0;
        {
            void *farmCls = find_class_all("Farming");
            if (farmCls) g_callHarvest = ((void *(*)(void *, const char *, int))g_t[45])(farmCls, "CallHarvestToTarget", 3);
            LOGI("probe: callHarvest=%p", g_callHarvest);
        }
    }
    g_invoke = g_t[170];
    g_unbox = g_t[161];
    g_threadAttach = g_t[185];
    g_domain = dom;

    /* 4) continuous loop: poll position + handle UI actions */
    if (player && eqe && g_t[170] && g_t[161]) {
        void *(*get_method)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
        void *(*invoke)(void *, void *, void **, void **) = (void *(*)(void *, void *, void **, void **))g_t[170];
        void *(*unbox)(void *) = (void *(*)(void *))g_t[161];
        void *mPlayer = get_method(player, "GetEntityControlledByLocalPlayer", 0);
        g_mPlayer = mPlayer;
        void *mPos = get_method(eqe, "GetPosition", 1);
        uint64_t last_guid = 0;
        for (int iter = 0; ; iter++) {
            if (g_action != 0) {
                int act = g_action;
                float val = g_action_value;
                g_action = 0;
                LOGI("action %d value=%.2f", act, (double)val);
                if (act == 100 && g_timeSet) {
                    float v = val;
                    void *args[1] = { &v };
                    void *aexc = NULL;
                    invoke(g_timeSet, NULL, args, &aexc);
                    LOGI("set_timeScale(%.2f) exc=%p", (double)v, aexc);
                    char b[128];
                    snprintf(b, sizeof(b), "时间倍率: %.2f", (double)v);
                    set_status(b);
                }
                if (act == 203) {
                    g_fly_on = 0;
                    LOGI("fly hover off");
                }
                if (act == 101 && g_teleport) {
                    float tx = g_ax, ty = g_ay, tz = g_az;
                    void *excT = NULL;
                    void *entT = invoke(mPlayer, NULL, NULL, &excT);
                    if (entT && !excT) {
                        unsigned char *edata = (unsigned char *)unbox(entT);
                        float target[3] = { tx, ty, tz };
                        bool optionA = false, optionB = false;
                        unsigned char placement[128] __attribute__((aligned(16)));
                        memset(placement, 0, sizeof(placement));
                        void *targs[5] = { edata, target, &optionA, &optionB, placement };
                        void *exc3 = NULL;
                        void *ret = invoke(g_teleport, NULL, targs, &exc3);
                        int accepted = 0;
                        if (ret && !exc3) accepted = *(unsigned char *)unbox(ret);
                        LOGI("teleport target=(%.1f, %.1f, %.1f) accepted=%d exc=%p", (double)tx, (double)ty, (double)tz, accepted, exc3);
                    } else {
                        LOGI("teleport: no entity exc=%p", excT);
                    }
                }
                if ((act == 201 || act == 202) && (g_setPos || g_teleport)) {
                    void *excF = NULL;
                    void *entF = invoke(mPlayer, NULL, NULL, &excF);
                    if (entF && !excF) {
                        unsigned char *edF = (unsigned char *)unbox(entF);
                        uint64_t fguid = 0;
                        memcpy(&fguid, edF, 8);
                        void *pargsF[1] = { edF };
                        void *pexcF = NULL;
                        void *pvF = invoke(g_qGetRealPos, NULL, pargsF, &pexcF);
                        if (pvF && !pexcF) {
                            float *pf = (float *)unbox(pvF);
                            float nx = pf[0], ny = pf[1] + (act == 201 ? 1.0f : -1.0f), nz = pf[2];
                            if (g_setPos) {
                                void *a4[4] = { &fguid, &nx, &ny, &nz };
                                void *ex4 = NULL;
                                void *r4 = invoke(g_setPos, NULL, a4, &ex4);
                                g_fly_on = 1;
                                g_fly_y = ny;
                                LOGI("fly setpos guid=%llu y=%.1f ret=%p exc=%p", (unsigned long long)fguid, (double)ny, r4, ex4);
                            } else {
                                float target[3] = { nx, ny, nz };
                                bool oa = false, ob = false;
                                unsigned char placement[128] __attribute__((aligned(16)));
                                memset(placement, 0, sizeof(placement));
                                void *targs[5] = { edF, target, &oa, &ob, placement };
                                void *exc3 = NULL;
                                void *ret = invoke(g_teleport, NULL, targs, &exc3);
                                int accepted = 0;
                                if (ret && !exc3) accepted = *(unsigned char *)unbox(ret);
                                LOGI("fly step %d target=(%.1f,%.1f,%.1f) accepted=%d exc=%p", act, (double)target[0], (double)target[1], (double)target[2], accepted, exc3);
                            }
                        }
                    }
                }
            }
            void *exc = NULL;
            void *ent_obj = invoke(mPlayer, NULL, NULL, &exc);
            if (ent_obj && !exc) {
                unsigned char *data = (unsigned char *)unbox(ent_obj);
                uint64_t guid = 0; uint32_t serial = 0;
                memcpy(&guid, data, 8); memcpy(&serial, data + 8, 4);
                if (guid != 0) {
                    void *args[1] = { data };
                    void *exc2 = NULL;
                    void *v3 = invoke(mPos, NULL, args, &exc2);
                    if (v3 && !exc2) {
                        float *p = (float *)unbox(v3);
                        g_last_pos[0] = p[0]; g_last_pos[1] = p[1]; g_last_pos[2] = p[2];
                        g_local_guid = guid;
                        g_has_pos = 1;
                        if (iter % 12 == 0 || guid != last_guid) {
                            LOGI("live[%d]: guid=%llu serial=%u pos=(%.1f, %.1f, %.1f)", iter,
                                 (unsigned long long)guid, serial, p[0], p[1], p[2]);
                        }
                        char b[220];
                        snprintf(b, sizeof(b), "位置 %.1f, %.1f, %.1f", (double)p[0], (double)p[1], (double)p[2]);
                        set_status(b);
                    } else {
                        set_status("位置获取失败");
                    }
                    last_guid = guid;
                } else {
                    set_status("未进入世界");
                }
            } else {
                set_status("无本地玩家");
            }
            if (g_fly_on && g_setPos && g_has_pos && g_local_guid) {
                float fx = g_last_pos[0], fy = g_fly_y, fz = g_last_pos[2];
                unsigned long long fg = g_local_guid;
                void *fa[4] = { &fg, &fx, &fy, &fz };
                void *fex = NULL;
                invoke(g_setPos, NULL, fa, &fex);
            }
            /* auto_collect_tick runs on the Android main thread via nativePump */
            g_esp_heavy = ((iter % 4) == 0) ? 1 : 0;
            esp_update2();
            usleep(16 * 1000);
        }
    }
    LOGI("probe: done");
    return NULL;
}

__attribute__((constructor)) static void naiwa_ctor(void) {
    find_self_dir((void *)&naiwa_ctor);
}

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved) {
    char path[640];
    snprintf(path, sizeof(path), "%s/libmain_orig.so", g_dir);
    void *h = dlopen(path, RTLD_NOW);
    if (!h) { LOGI("dlopen %s failed: %s", path, dlerror()); return JNI_VERSION_1_6; }
    typedef jint (*OnLoadFn)(JavaVM *, void *);
    OnLoadFn fn = (OnLoadFn)dlsym(h, "JNI_OnLoad");
    jint v = JNI_VERSION_1_6;
    if (fn) v = fn(vm, reserved);
    g_vm = vm;
    JNIEnv *env = NULL;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) == JNI_OK && env) {
        jclass c = (*env)->FindClass(env, "naiwa/Overlay");
        if (c) {
            g_overlay_cls = (jclass)(*env)->NewGlobalRef(env, c);
            g_overlay_show = (*env)->GetStaticMethodID(env, c, "show", "()V");
        }
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    }
    LOGI("JNI_OnLoad: overlay cls=%p show=%p", g_overlay_cls, g_overlay_show);
    pthread_t th;
    if (pthread_create(&th, NULL, probe_thread, NULL) == 0) pthread_detach(th);
    return v;
}

/* Legacy one-shot action bridge (100/101/201/202/203). New features must add their
 * own nativeSetXxx/nativeGetXxx/nativeDoXxx entry instead of allocating action ids. */
JNIEXPORT void JNICALL Java_naiwa_Overlay_nativeAction(JNIEnv *env, jclass cls, jint action, jfloat value) {
    (void)env; (void)cls;
    g_action = (int)action;
    g_action_value = (float)value;
    LOGI("Java->native action=%d value=%.2f", (int)action, (double)value);
}

JNIEXPORT void JNICALL Java_naiwa_Overlay_nativeAction3(JNIEnv *env, jclass cls, jint action, jfloat a, jfloat b, jfloat c) {
    (void)env; (void)cls;
    g_ax = a; g_ay = b; g_az = c;
    g_action_value = 0.0f;
    g_action = (int)action;
    LOGI("Java->native action=%d xyz=(%.1f,%.1f,%.1f)", (int)action, (double)a, (double)b, (double)c);
}

JNIEXPORT jstring JNICALL Java_naiwa_Overlay_nativeGetPos(JNIEnv *env, jclass cls) {
    (void)cls;
    char buf[128];
    if (g_has_pos) snprintf(buf, sizeof(buf), "%.2f %.2f %.2f", (double)g_last_pos[0], (double)g_last_pos[1], (double)g_last_pos[2]);
    else buf[0] = 0;
    return (*env)->NewStringUTF(env, buf);
}

JNIEXPORT void JNICALL Java_naiwa_Overlay_nativeSetEspMask(JNIEnv *env, jclass cls, jint mask) {
    (void)env; (void)cls;
    g_esp_mask = (int)mask;
}

JNIEXPORT void JNICALL Java_naiwa_Overlay_nativeSetEspDist(JNIEnv *env, jclass cls, jfloat d) {
    (void)env; (void)cls;
    if (d < 25.0f) d = 25.0f;
    if (d > 500.0f) d = 500.0f;
    g_esp_maxdist = (float)d;
}

JNIEXPORT void JNICALL Java_naiwa_Overlay_nativeSetAuto(JNIEnv *env, jclass cls, jint on, jfloat dist, jint delay) {
    (void)env; (void)cls;
    g_auto_on = (int)on;
    if (dist < 1.0f) dist = 1.0f;
    if (dist > 300.0f) dist = 300.0f;
    g_auto_dist = (float)dist;
    if (delay < 0) delay = 0;
    if (delay > 2000) delay = 2000;
    g_auto_delay = (int)delay;
    LOGI("setAuto on=%d dist=%.1f delay=%d", (int)g_auto_on, (double)g_auto_dist, g_auto_delay);
}

/* Independent auto-drop bridge (AUT-26~33): default off, 0.5-60s interval. */
JNIEXPORT void JNICALL Java_naiwa_Overlay_nativeSetAutoDrop(JNIEnv *env, jclass cls, jint on, jint interval_ms) {
    (void)env; (void)cls;
    g_autodrop_on = on ? 1 : 0;
    if (interval_ms < 500) interval_ms = 500;
    if (interval_ms > 60000) interval_ms = 60000;
    g_autodrop_interval_ms = (int)interval_ms;
    LOGI("setAutoDrop on=%d intervalMs=%d", (int)g_autodrop_on, g_autodrop_interval_ms);
}

JNIEXPORT void JNICALL Java_naiwa_Overlay_nativeSetHuntKind(JNIEnv *env, jclass cls, jint kind, jint on, jfloat dist) {
    (void)env; (void)cls;
    if (kind < 0 || kind >= HUNT_KINDS) return;
    g_hunt_on[kind] = on ? 1 : 0;
    if (dist < 2.0f) dist = 2.0f;
    if (dist > 60.0f) dist = 60.0f;
    g_hunt_dist[kind] = (float)dist;
    LOGI("setHuntKind kind=%d on=%d dist=%.1f", (int)kind, (int)on, (double)dist);
}

JNIEXPORT void JNICALL Java_naiwa_Overlay_nativeSetAutoOp(JNIEnv *env, jclass cls,
                                                           jint on, jint mask, jfloat dist, jint auto_tool) {
    (void)env; (void)cls;
    g_autoop_on = on ? 1 : 0;
    g_autoop_mask = ((int)mask) & AUTOOP_MASK_ALL;
    if (dist < 2.0f) dist = 2.0f;
    if (dist > 60.0f) dist = 60.0f;
    g_autoop_dist = (float)dist;
    g_autoop_auto_tool = auto_tool ? 1 : 0;
    if (!g_autoop_on) {
        g_autoop_focus.active = 0;
        g_autoop_move.next_try = 0;
        g_autoop_next_action = 0;
        autoop_status_set("\u81ea\u52a8\u4f5c\u4e1a\u5df2\u5173\u95ed");
    } else {
        autoop_status_set("\u81ea\u52a8\u4f5c\u4e1a\u542f\u52a8\u4e2d");
    }
    LOGI("setAutoOp on=%d mask=%d dist=%.1f autoTool=%d",
         (int)g_autoop_on, (int)g_autoop_mask, (double)g_autoop_dist, (int)g_autoop_auto_tool);
}

JNIEXPORT jstring JNICALL Java_naiwa_Overlay_nativeGetAutoOpStatus(JNIEnv *env, jclass cls) {
    (void)cls;
    char buf[192];
    pthread_mutex_lock(&g_autoop_status_lock);
    snprintf(buf, sizeof(buf), "%s", g_autoop_status_buf);
    pthread_mutex_unlock(&g_autoop_status_lock);
    return (*env)->NewStringUTF(env, buf);
}

static void *g_rodObjScene = NULL;

static void find_rod_obj_scene(void) {
    if (g_rodObjScene) return;
    if (!g_t[170] || !g_t[161] || !g_t[33] || !g_t[45] || !g_t[42] || !g_t[84] || !g_t[157] || !g_t[46]) return;
    void *(*inv)(void *, void *, void **, void **) = (void *(*)(void *, void *, void **, void **))g_t[170];
    void *(*unbox)(void *) = (void *(*)(void *))g_t[161];
    void *(*cfrom)(void *, const char *, const char *) = (void *(*)(void *, const char *, const char *))g_t[33];
    void *(*gmeth)(void *, const char *, int) = (void *(*)(void *, const char *, int))g_t[45];
    void *(*getf)(void *, const char *) = (void *(*)(void *, const char *))g_t[42];
    int (*foff)(void *) = (int (*)(void *))g_t[84];
    void *(*getcls)(void *) = (void *(*)(void *))g_t[157];
    const char *(*cname)(void *) = (const char *(*)(void *))g_t[46];

    void *typeObj = sys_type_obj("miHoYo.HYG.Entities.FishingRodObj, Assembly-CSharp");
    if (!typeObj) { static int c0 = 0; if (c0 < 3) { c0++; LOGI("scene: no FishingRodObj type"); } return; }
    void *core = find_image_named("UnityEngine.CoreModule");
    if (!core) return;
    void *sm = cfrom(core, "UnityEngine.SceneManagement", "SceneManager");
    if (!sm) return;
    void *mSceneCount = gmeth(sm, "get_sceneCount", 0);
    void *mGetSceneAt = gmeth(sm, "GetSceneAt", 1);
    if (!mSceneCount || !mGetSceneAt) return;
    void *exc = NULL;
    void *scr = inv(mSceneCount, NULL, NULL, &exc);
    int sceneCount = (scr && !exc) ? *(int *)unbox(scr) : 0;
    void *sceneCls = cfrom(core, "UnityEngine.SceneManagement", "Scene");
    if (!sceneCls) return;
    void *mGetRoots = gmeth(sceneCls, "GetRootGameObjects", 0);
    if (!mGetRoots) return;
    static int logged = 0;
    for (int si = 0; si < sceneCount && si < 16; si++) {
        int sidx = si;
        void *sargs[1] = { &sidx };
        void *sexc = NULL;
        void *sc = inv(mGetSceneAt, NULL, sargs, &sexc);
        if (!sc || sexc) continue;
        void *ex2 = NULL;
        void *roots = inv(mGetRoots, unbox(sc), NULL, &ex2);
        if (!roots || ex2) continue;
        int n = *(int *)((char *)roots + 0x18);
        if (logged < 12) { logged++; LOGI("scene: scene=%d roots=%d", si, n); }
        void **items = (void **)((char *)roots + 0x20);
        for (int i = 0; i < n && i < 64; i++) {
            void *go = items[i];
            if (!go) continue;
            void *gocl = getcls(go);
            void *mComp = gmeth(gocl, "GetComponentsInChildren", 1);
            if (!mComp) { static int c4 = 0; if (c4 < 5) { c4++; LOGI("scene: go=%p no GetComponentsInChildren", go); } continue; }
            void *args[1] = { typeObj };
            void *ex3 = NULL;
            void *comps = inv(mComp, go, args, &ex3);
            if (!comps || ex3) { static int c5 = 0; if (c5 < 8) { c5++; LOGI("scene: go=%p comps=%p exc=%p", go, comps, ex3); } continue; }
            static int c6 = 0;
            if (c6 < 5) { c6++; LOGI("scene: go=%p comps len=%d", go, *(int *)((char *)comps + 0x18)); }
            int cn = *(int *)((char *)comps + 0x18);
            void **ci = (void **)((char *)comps + 0x20);
            for (int j = 0; j < cn && j < 64; j++) {
                void *comp = ci[j];
                if (!comp) continue;
                void *ccl = getcls(comp);
                const char *cnm = cname(ccl);
                if (cnm && strcmp(cnm, "FishingRodObj") == 0) {
                    g_rodObjScene = comp;
                    LOGI("scene: FOUND FishingRodObj=%p", comp);
                    void *f = getf(ccl, "_rod");
                    if (f) {
                        int off = foff(f);
                        void *rod = *(void **)((char *)comp + off);
                        LOGI("scene: rod=%p", rod);
                    }
                    return;
                }
            }
        }
    }
    static int c3 = 0;
    if (c3 < 3) { c3++; LOGI("scene: scan done scenes=%d no rodobj", sceneCount); }
}

static void probe_player_entitydata(void) {
    static int done = 0;
    if (done) return;
    if (!g_t[170] || !g_t[161] || !g_t[46] || !g_t[157]) return;
    void *(*inv)(void *, void *, void **, void **) = (void *(*)(void *, void *, void **, void **))g_t[170];
    void *ec = find_class_all("Entities");
    if (!ec) return;
    void *mGetPlayer = ((void *(*)(void *, const char *, int))g_t[45])(ec, "GetPlayerEntity", 0);
    if (!mGetPlayer) return;
    void *exc = NULL;
    void *pr = inv(mGetPlayer, NULL, NULL, &exc);
    if (!pr || exc) return;
    void *pe = ((void *(*)(void *))g_t[161])(pr);
    void *mGetData = NULL;
    {
        void *itm = NULL;
        for (int k = 0; k < 400; k++) {
            void *m = ((void *(*)(void *, void **))g_t[43])(ec, &itm);
            if (!m) break;
            const char *mn = ((const char *(*)(void *))g_t[139])(m);
            if (!mn || strcmp(mn, "GetEntityData") != 0) continue;
            int pc = ((int (*)(void *))g_t[145])(m);
            if (pc != 1) continue;
            void *pt = ((void *(*)(void *, int))g_t[146])(m, 0);
            const char *ptn = pt ? ((const char *(*)(void *))g_t[201])(pt) : NULL;
            if (ptn && strstr(ptn, "miHoYo.HYG.Entities.Entity")) { mGetData = m; break; }
            if (!mGetData) mGetData = m;
        }
    }
    if (!mGetData) return;
    void *a1[1] = { pe };
    void *ex2 = NULL;
    void *ed = inv(mGetData, NULL, a1, &ex2);
    if (!ed || ex2) { LOGI("edata: failed exc=%p", ex2); return; }
    done = 1;
    void *cls = ((void *(*)(void *))g_t[157])(ed);
    const char *cn = ((const char *(*)(void *))g_t[46])(cls);
    LOGI("edata: obj=%p class=%s", ed, cn ? cn : "?");
    void *it = NULL;
    for (int k = 0; k < 60; k++) {
        void *f = ((void *(*)(void *, void **))g_t[37])(cls, &it);
        if (!f) break;
        const char *fn = ((const char *(*)(void *))g_t[82])(f);
        void *ft = ((void *(*)(void *))g_t[85])(f);
        const char *tn = ft ? ((const char *(*)(void *))g_t[201])(ft) : "?";
        LOGI("edata: field %s : %s", fn ? fn : "?", tn ? tn : "?");
    }
}

/* Read-only startup probe for BASE-01..04 slots (PC il2cpp_table.hpp ordering). */
static void base_verify_slots(void) {
    LOGI("base: slots method(43=%d 139=%d 145=%d 146=%d 137=%d 201=%d 142=%d 149=%d) "
         "property(40=%d 155=%d 153=%d 154=%d) static(37=%d 42=%d 81=%d 82=%d 85=%d 90=%d) call(161=%d 170=%d)",
         g_t[43] != NULL, g_t[139] != NULL, g_t[145] != NULL, g_t[146] != NULL,
         g_t[137] != NULL, g_t[201] != NULL, g_t[142] != NULL, g_t[149] != NULL,
         g_t[40] != NULL, g_t[155] != NULL, g_t[153] != NULL, g_t[154] != NULL,
         g_t[37] != NULL, g_t[42] != NULL, g_t[81] != NULL, g_t[82] != NULL,
         g_t[85] != NULL, g_t[90] != NULL, g_t[161] != NULL, g_t[170] != NULL);
    if (!g_img_core) {
        LOGI("base: verify deferred (CoreModule image missing)");
        return;
    }
    void *timeCls = fc_scan(g_img_core, "UnityEngine", "Time", NULL);
    if (!timeCls) {
        LOGI("base: verify time class missing");
        return;
    }
    const char *single[1] = { "System.Single" };
    void *mGet = find_method_exact(timeCls, "get_timeScale", 1, "System.Single", NULL, 0);
    void *mSet = find_method_exact(timeCls, "set_timeScale", 1, "System.Void", single, 1);
    int propHits = 0;
    if (g_t[40] && g_t[155] && g_t[153]) {
        void *it = NULL;
        for (int guard = 0; guard < 4096; guard++) {
            void *p = ((void *(*)(void *, void **))g_t[40])(timeCls, &it);
            if (!p) break;
            const char *pn = ((const char *(*)(void *))g_t[155])(p);
            if (!pn || strcmp(pn, "timeScale") != 0) continue;
            if (((void *(*)(void *))g_t[153])(p)) propHits++;
        }
    }
    void *propGet = get_prop(timeCls, "timeScale", "System.Single");
    LOGI("base: verify method_exact get=%p(expect=%p ok=%d) set=%p(expect=%p ok=%d) property=%p(propHits=%d ok=%d)",
         mGet, g_timeGet, mGet && mGet == g_timeGet, mSet, g_timeSet, mSet && mSet == g_timeSet,
         propGet, propHits, propGet && propGet == g_timeGet);
    void *bagCls = find_class_all("BackPackType");
    int enumVal = -1;
    bool enumOk = bagCls ? static_enum(bagCls, "Normal", "Proto.BackPackType", &enumVal) : false;
    uint32_t tag = g_fFish ? static_tag(g_fFish) : 0;
    float ts = -1.0f;
    bool callOk = g_timeGet ? try_call_f32("base", g_timeGet, NULL, NULL, &ts) : false;
    LOGI("base: verify static_enum ok=%d val=%d(expect=%d) static_tag=0x%x(expect=0x%x) try_call ok=%d timeScale=%.3f",
         enumOk ? 1 : 0, enumVal, g_bagNormal, tag, g_fishTag, callOk ? 1 : 0, (double)ts);
}

/* ===== netdiag: read-only runtime class enumeration (trigger: /data/local/tmp/pp_netdiag) ===== */
static int g_netdiag_done = 0;
static int g_netdiag_m_done = 0;
static int nd_ci_contains(const char *hay, const char *needle) {
    size_t n = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < n && p[i] && tolower((unsigned char)p[i]) == (unsigned char)needle[i]) i++;
        if (i == n) return 1;
    }
    return 0;
}
static void netdiag_dump_classes(void) {
    if (!g_t[71] || !g_t[73] || !g_t[24] || !g_t[213] || !g_t[214] || !g_t[46] || !g_t[48] || !g_t[210]) {
        LOGI("netdiag: slots missing");
        return;
    }
    static const char *kws[] = {"kcp","crypt","cipher","network","netmanager","netmgr","nethandler","netclient",
        "netcore","packet","codec","compress","socket","channel","connection","transport","security","session",
        "protocol","serializ","msghandler","message"};
    void *dom = ((void *(*)(void))g_t[71])();
    size_t n = 0;
    void **asms = ((void **(*)(void *, size_t *))g_t[73])(dom, &n);
    size_t total = 0, matched = 0;
    for (size_t ai = 0; ai < n; ai++) {
        void *img = ((void *(*)(void *))g_t[24])(asms[ai]);
        if (!img) continue;
        const char *imgn = ((const char *(*)(void *))g_t[210])(img);
        size_t cc = ((size_t (*)(void *))g_t[213])(img);
        LOGI("netdiag: image %s classes=%zu", imgn ? imgn : "?", cc);
        for (size_t i = 0; i < cc; i++) {
            void *c = ((void *(*)(void *, size_t))g_t[214])(img, i);
            if (!c) continue;
            const char *cn = ((const char *(*)(void *))g_t[46])(c);
            const char *ns = ((const char *(*)(void *))g_t[48])(c);
            if (!cn) continue;
            total++;
            char full[256];
            snprintf(full, sizeof(full), "%s%s%s", ns && *ns ? ns : "", ns && *ns ? "." : "", cn);
            int hit = 0;
            for (size_t k = 0; k < sizeof(kws) / sizeof(kws[0]); k++) if (nd_ci_contains(full, kws[k])) { hit = 1; break; }
            if (hit) { matched++; LOGI("netdiag: cls %s", full); }
        }
    }
    LOGI("netdiag: done images=%zu classes=%zu matched=%zu", n, total, matched);
}

/* pass 2: dump methods/fields of classes named in /data/local/tmp/pp_netdiag_classes */
static FILE *g_ndfp = NULL;
static void nd_out(const char *fmt, ...) {
    if (!g_ndfp) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_ndfp, fmt, ap);
    va_end(ap);
    fputc('\n', g_ndfp);
    fflush(g_ndfp);
}
static void netdiag_dump_methods(void) {
    if (!g_t[71] || !g_t[73] || !g_t[24] || !g_t[213] || !g_t[214] || !g_t[46] || !g_t[48] ||
        !g_t[43] || !g_t[139] || !g_t[145] || !g_t[146] || !g_t[137] || !g_t[201] || !g_t[149]) {
        LOGI("netdiag2: slots missing");
        return;
    }
    FILE *fp = fopen("/data/local/tmp/pp_netdiag_classes", "r");
    if (!fp) { LOGI("netdiag2: no class list"); return; }
    g_ndfp = fopen("/data/user/0/com.miHoYo.Planet/files/pp_netdiag_out.txt", "w");
    LOGI("netdiag2: out file opened=%d", g_ndfp != NULL);
    void *dom = ((void *(*)(void))g_t[71])();
    size_t n = 0;
    void **asms = ((void **(*)(void *, size_t *))g_t[73])(dom, &n);
    char line[160];
    int targets = 0;
    while (fgets(line, sizeof(line), fp)) {
        char *s = line;
        while (*s == ' ' || *s == '\t') s++;
        size_t l = strlen(s);
        while (l && (s[l-1] == '\n' || s[l-1] == '\r' || s[l-1] == ' ')) s[--l] = 0;
        if (!*s || *s == '#') continue;
        targets++;
        const char *dot = strrchr(s, '.');
        const char *want = dot ? dot + 1 : s;
        const char *wantns = dot ? s : NULL;
        int found = 0;
        for (size_t ai = 0; ai < n; ai++) {
            void *img = ((void *(*)(void *))g_t[24])(asms[ai]);
            if (!img) continue;
            size_t cc = ((size_t (*)(void *))g_t[213])(img);
            for (size_t i = 0; i < cc; i++) {
                void *c = ((void *(*)(void *, size_t))g_t[214])(img, i);
                if (!c) continue;
                const char *cn = ((const char *(*)(void *))g_t[46])(c);
                const char *ns = ((const char *(*)(void *))g_t[48])(c);
                if (!cn || strcmp(cn, want) != 0) continue;
                if (wantns) {
                    size_t nl = (size_t)(dot - s);
                    if (!ns || strlen(ns) != nl || strncmp(ns, s, nl) != 0) continue;
                }
                found++;
                nd_out("class %s.%s", ns ? ns : "", cn);
                void *it = NULL;
                int mc = 0;
                for (int guard = 0; guard < 600; guard++) {
                    void *m = ((void *(*)(void *, void **))g_t[43])(c, &it);
                    if (!m) break;
                    mc++;
                    const char *mn = ((const char *(*)(void *))g_t[139])(m);
                    uint32_t ifl = 0, fl = ((uint32_t (*)(void *, uint32_t *))g_t[149])(m, &ifl);
                    void *rt = ((void *(*)(void *))g_t[137])(m);
                    int pc = ((int (*)(void *))g_t[145])(m);
                    char sig[256];
                    int pos = snprintf(sig, sizeof(sig), "%s %s(", (fl & 0x10) ? "static" : "inst",
                                       rt ? ((const char *(*)(void *))g_t[201])(rt) : "?");
                    for (int k = 0; k < pc && k < 8 && pos < 200; k++) {
                        void *pt = ((void *(*)(void *, int))g_t[146])(m, k);
                        pos += snprintf(sig + pos, sizeof(sig) - (size_t)pos, "%s%s", k ? "," : "",
                                        pt ? ((const char *(*)(void *))g_t[201])(pt) : "?");
                    }
                    snprintf(sig + pos, sizeof(sig) - (size_t)pos, ")");
                    unsigned long long *qq = (unsigned long long *)m;
                    nd_out("m %s m=%p q=%llx,%llx,%llx,%llx,%llx,%llx,%llx,%llx %s", mn ? mn : "?", m,
                           qq[0], qq[1], qq[2], qq[3], qq[4], qq[5], qq[6], qq[7], sig);
                }
                nd_out("class %s.%s methods=%d", ns ? ns : "", cn, mc);
                if (g_t[37] && g_t[82] && g_t[85]) {
                    void *fit = NULL;
                    int fc = 0;
                    for (int guard = 0; guard < 256; guard++) {
                        void *f = ((void *(*)(void *, void **))g_t[37])(c, &fit);
                        if (!f) break;
                        fc++;
                        const char *fn = ((const char *(*)(void *))g_t[82])(f);
                        void *ft = ((void *(*)(void *))g_t[85])(f);
                        const char *ftn = ft ? ((const char *(*)(void *))g_t[201])(ft) : "?";
                        size_t foff = (g_t[84] && f) ? ((size_t (*)(void *))g_t[84])(f) : (size_t)-1;
                        nd_out("f %s : %s @0x%zx", fn ? fn : "?", ftn ? ftn : "?", foff);
                    }
                    nd_out("class %s.%s fields=%d", ns ? ns : "", cn, fc);
                }
            }
        }
        if (!found) nd_out("class-not-found %s", s);
    }
    fclose(fp);
    nd_out("done targets=%d", targets);
    if (g_ndfp) { fclose(g_ndfp); g_ndfp = NULL; }
    LOGI("netdiag2: done targets=%d", targets);
}

/* ===== kcptap: observe libkcpnet boundary, capture live client, inject one datagram ===== */
static int g_kcptap_done = 0;
static void *(*g_real_pktcreate)(const char *, int) = NULL;
static int (*g_real_send_packet)(void *, void *) = NULL;
static void *g_kcp_client = NULL;
static int g_kcptap_count = 0;
static int g_send_done = 0;
static void *kcptap_packet_create(const char *data, int len) {
    if (g_kcptap_count < 24 && data && len > 0) {
        int n = len < 40 ? len : 40;
        char hex[128];
        int p = 0;
        for (int i = 0; i < n && p < 120; i++) p += snprintf(hex + p, sizeof(hex) - (size_t)p, "%02x", (unsigned char)data[i]);
        hex[p] = 0;
        LOGI("kcptap: create#%d len=%d lr=%p data=%s", g_kcptap_count, len, __builtin_return_address(0), hex);
    }
    g_kcptap_count++;
    return g_real_pktcreate(data, len);
}
static int kcptap_send_packet(void *client, void *pkt) {
    if (!g_kcp_client) { g_kcp_client = client; LOGI("kcptap: captured client=%p pkt=%p", client, pkt); }
    return g_real_send_packet(client, pkt);
}
static int kcptap_install(void) {
    void *h = dlopen("libkcpnet.so", RTLD_NOLOAD | RTLD_NOW);
    if (!h) { LOGI("kcptap: libkcpnet not loaded"); return 0; }
    void *thunk = dlsym(h, "kcp_packet_create");
    void *cave = dlsym(h, "kcp_client_test_byte_check");
    if (!thunk || !cave) { LOGI("kcptap: sym missing thunk=%p cave=%p", thunk, cave); return 0; }
    uintptr_t t = (uintptr_t)thunk;
    uint32_t insn = *(uint32_t *)t;
    if ((insn & 0xFC000000u) != 0x14000000u) { LOGI("kcptap: thunk not b insn=%08x", insn); return 0; }
    int32_t imm = (int32_t)(insn << 6) >> 6;
    uintptr_t real = (uintptr_t)((intptr_t)t + (intptr_t)imm * 4);
    g_real_pktcreate = (void *(*)(const char *, int))real;
    uintptr_t pages[2] = { t & ~(uintptr_t)0xFFF, (uintptr_t)cave & ~(uintptr_t)0xFFF };
    for (int i = 0; i < 2; i++) {
        if (i == 1 && pages[1] == pages[0]) continue;
        if (mprotect((void *)pages[i], 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
            LOGI("kcptap: mprotect page[%d]=%p fail errno=%d", i, (void *)pages[i], errno);
            return 0;
        }
    }
    uint32_t stub[4];
    stub[0] = 0x58000050u; /* ldr x16, #8 */
    stub[1] = 0xD61F0200u; /* br x16 */
    *(uint64_t *)&stub[2] = (uint64_t)(uintptr_t)kcptap_packet_create;
    memcpy(cave, stub, 16);
    int64_t delta = ((int64_t)(uintptr_t)cave - (int64_t)t) / 4;
    if (delta < -(1 << 25) || delta >= (1 << 25)) { LOGI("kcptap: branch out of range"); return 0; }
    uint32_t b = 0x14000000u | ((uint32_t)delta & 0x03FFFFFFu);
    __builtin___clear_cache((char *)cave, (char *)cave + 16);
    *(uint32_t *)t = b;
    __builtin___clear_cache((char *)t, (char *)t + 4);
    LOGI("kcptap: installed thunk=%p real=%p cave=%p hook=%p", thunk, (void *)real, cave, (void *)kcptap_packet_create);
    /* second stub (cave+0x20) for kcp_client_send_packet: records the live client pointer */
    void *thunk2 = dlsym(h, "kcp_client_send_packet");
    uint32_t insn2 = thunk2 ? *(uint32_t *)thunk2 : 0;
    if (thunk2 && (insn2 & 0xFC000000u) == 0x14000000u) {
        uintptr_t t2 = (uintptr_t)thunk2;
        int32_t imm2 = (int32_t)(insn2 << 6) >> 6;
        uintptr_t real2 = (uintptr_t)((intptr_t)t2 + (intptr_t)imm2 * 4);
        g_real_send_packet = (int (*)(void *, void *))real2;
        uint32_t *stub2 = (uint32_t *)((char *)cave + 0x20);
        stub2[0] = 0x58000050u;
        stub2[1] = 0xD61F0200u;
        *(uint64_t *)&stub2[2] = (uint64_t)(uintptr_t)kcptap_send_packet;
        __builtin___clear_cache((char *)cave + 0x20, (char *)cave + 0x30);
        int64_t delta2 = ((int64_t)(uintptr_t)stub2 - (int64_t)t2) / 4;
        if (delta2 >= -(1 << 25) && delta2 < (1 << 25)) {
            *(uint32_t *)t2 = 0x14000000u | ((uint32_t)delta2 & 0x03FFFFFFu);
            __builtin___clear_cache((char *)t2, (char *)t2 + 4);
            LOGI("kcptap: send hook installed thunk=%p real=%p stub=%p", thunk2, (void *)real2, (void *)stub2);
        } else {
            LOGI("kcptap: send stub out of range");
        }
    } else {
        LOGI("kcptap: send thunk missing/not-b thunk2=%p insn2=%08x", thunk2, insn2);
    }
    return 1;
}

/* read /data/local/tmp/pp_send_hex (hex string), build a KcpPacket and push it through the live KCP client */
static void kcptap_send_file(void) {
    if (!g_real_pktcreate || !g_real_send_packet || !g_kcp_client) {
        LOGI("kcptap: send skipped client=%p create=%p send=%p", g_kcp_client, (void *)g_real_pktcreate, (void *)g_real_send_packet);
        return;
    }
    FILE *fp = fopen("/data/local/tmp/pp_send_hex", "r");
    if (!fp) { LOGI("kcptap: send file open fail"); return; }
    static char hex[1 << 17];
    size_t n = fread(hex, 1, sizeof(hex) - 1, fp);
    fclose(fp);
    hex[n] = 0;
    static unsigned char bin[1 << 16];
    size_t len = 0;
    int hi = -1;
    for (size_t i = 0; i < n; i++) {
        char c = hex[i];
        int v;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
        else continue;
        if (hi < 0) hi = v;
        else { bin[len++] = (unsigned char)((hi << 4) | v); hi = -1; }
    }
    LOGI("kcptap: send file bytes=%zu client=%p", len, g_kcp_client);
    if (!len) return;
    void *pkt = g_real_pktcreate((const char *)bin, (int)len);
    LOGI("kcptap: send packet_create -> %p", pkt);
    if (!pkt) return;
    int r = g_real_send_packet(g_kcp_client, pkt);
    LOGI("kcptap: send_packet ret=%d", r);
}

JNIEXPORT void JNICALL Java_naiwa_Overlay_nativePump(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    static int thread_attached = 0;
    if (!thread_attached && g_t[71] && g_t[185]) {
        thread_attached = 1;
        void *dom = ((void *(*)(void))g_t[71])();
        ((void *(*)(void *))g_t[185])(dom);
        LOGI("pump: il2cpp thread attached dom=%p", dom);
    }
    if (!g_pump_init) {
        g_pump_init = 1;
        net_probe_init();
    }
    if (!g_base_verified && thread_attached && g_img_core && g_timeGet && g_timeSet && g_t[170]) {
        g_base_verified = 1;
        base_verify_slots();
    }
    long long now = now_ms();
    {
        static long long t_netdiag = 0;
        if (every_ms(&t_netdiag, now, 1000)) {
            if (access("/data/local/tmp/pp_netdiag", F_OK) == 0) {
                if (!g_netdiag_done) { g_netdiag_done = 1; LOGI("netdiag: trigger"); netdiag_dump_classes(); }
            } else {
                g_netdiag_done = 0;
            }
            if (access("/data/local/tmp/pp_netdiag_m", F_OK) == 0) {
                if (!g_netdiag_m_done) { g_netdiag_m_done = 1; LOGI("netdiag2: trigger"); netdiag_dump_methods(); }
            } else {
                g_netdiag_m_done = 0;
            }
            if (access("/data/local/tmp/pp_kcptap", F_OK) == 0) {
                if (!g_kcptap_done) { g_kcptap_done = 1; LOGI("kcptap: trigger"); kcptap_install(); }
            } else {
                g_kcptap_done = 0;
            }
            if (access("/data/local/tmp/pp_send_hex", F_OK) == 0) {
                if (!g_send_done) { g_send_done = 1; LOGI("kcptap: send trigger"); kcptap_send_file(); }
            } else {
                g_send_done = 0;
            }
        }
    }
    static long long t_lua = 0, t_drop = 0, t_edata = 0, t_scene = 0;
    if (!g_imMgr && every_ms(&t_lua, now, 1000)) lua_find_im();
    if (g_autodrop_on && every_ms(&t_drop, now, (long long)g_autodrop_interval_ms)) do_autodrop();
    if (every_ms(&t_edata, now, 2000)) probe_player_entitydata();
    if (every_ms(&t_scene, now, 2000)) find_rod_obj_scene();
    if (g_auto_on && g_invoke && g_unbox && g_mPlayer) {
        auto_collect_tick((void *(*)(void *, void *, void **, void **))g_invoke, (void *(*)(void *))g_unbox, g_mPlayer);
    }
    hunt_tick();
    autoop_tick(now);
}

JNIEXPORT jstring JNICALL Java_naiwa_Overlay_nativeGetEsp(JNIEnv *env, jclass cls) {
    (void)cls;
    char buf[16384];
    int pos = 0;
    pthread_mutex_lock(&g_esp_lock);
    for (int i = 0; i < g_esp_n && pos < (int)sizeof(buf) - 128; i++) {
        int n = snprintf(buf + pos, sizeof(buf) - pos, "%.4f %.4f %c %.1f %d %d %llu %d %s\n",
                         (double)g_esp_pts[i].vx, (double)g_esp_pts[i].vy, g_esp_pts[i].kind,
                         (double)g_esp_pts[i].dist, (int)g_esp_pts[i].star, (int)g_esp_pts[i].shiny,
                         g_esp_pts[i].guid, g_esp_pts[i].fruit, g_esp_pts[i].name);
        if (n > 0) pos += n;
    }
    pthread_mutex_unlock(&g_esp_lock);
    buf[pos] = 0;
    return (*env)->NewStringUTF(env, buf);
}

JNIEXPORT jstring JNICALL Java_naiwa_Overlay_nativeStatus(JNIEnv *env, jclass cls) {
    (void)cls;
    char buf[256];
    pthread_mutex_lock(&g_status_lock);
    snprintf(buf, sizeof(buf), "%s", g_status);
    pthread_mutex_unlock(&g_status_lock);
    return (*env)->NewStringUTF(env, buf);
}
