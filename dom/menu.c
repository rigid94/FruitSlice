// menu.c - reads a store's menu JSON (a few hundred KB) into the tables of menu.h.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "json.h"
#include "menu.h"

void menu_clean(char *s) {
    unsigned char *r = (unsigned char *)s, *w = r;
    while (*r) {
        if (r[0] == 0xC2 && r[1] == 0xAE) { r += 2; continue; }                      // (R)
        if (r[0] == 0xE2 && r[1] == 0x84 && r[2] == 0xA2) { r += 3; continue; }      // TM
        if (r[0] == 0xC2 && r[1] == 0xA9) { r += 2; continue; }                      // (C)
        if (*r == '~') { *w++ = '-'; r++; continue; }
        if (*r < 0x20) { *w++ = ' '; r++; continue; }
        *w++ = *r++;
    }
    *w = 0;
    while (w > (unsigned char *)s && w[-1] == ' ') *--w = 0;
}

int menu_opts(const char *list, m_opt *out, int max, int dflt_q10) {
    int n = 0;
    for (const char *p = list; p && *p && n < max; ) {
        const char *e = strchr(p, ','); if (!e) e = p + strlen(p);
        const char *eq = memchr(p, '=', (size_t)(e - p));
        size_t cl = (size_t)((eq ? eq : e) - p);
        if (cl && cl < sizeof out[n].code) {
            memcpy(out[n].code, p, cl); out[n].code[cl] = 0;
            out[n].q10 = eq ? (int)(strtod(eq + 1, NULL) * 10 + 0.5) : dflt_q10;
            n++;
        }
        p = *e ? e + 1 : e;
    }
    return n;
}

int menu_product(const menu *m, const char *code) { for (int i = 0; i < m->nprod; i++) if (!strcmp(m->prod[i].code, code)) return i; return -1; }
int menu_variant(const menu *m, const char *code) { for (int i = 0; i < m->nvar; i++) if (!strcmp(m->var[i].code, code)) return i; return -1; }
const m_topping *menu_topping(const menu *m, const char *type, const char *code) {
    for (int i = 0; i < m->ntop; i++) if (!strcmp(m->top[i].code, code) && !strcmp(m->top[i].type, type)) return &m->top[i];
    return NULL;
}
void menu_free(menu *m) { if (m) { free(m->prod); free(m->var); free(m->top); free(m->cat); free(m->coup); free(m); } }

// one more element in a growing table (zeroed); NULL: no memory
static void *grow(void **tab, int *n, size_t size) {
    if (*n % 16 == 0) {   // room is kept in steps of 16
        void *nt = realloc(*tab, (size_t)(*n + 16) * size); if (!nt) return NULL;
        *tab = nt;
    }
    void *e = (char *)*tab + (size_t)*n * size; memset(e, 0, size); (*n)++;
    return e;
}

// while the menu is read: each category's product codes (the products themselves may come later in the text)
typedef struct { char (*codes)[M_CODE]; int *n; int ncat; } catcodes;

static int cents(js *j) { double v = js_num(j); return v > 0 ? (int)(v * 100 + 0.5) : 0; }

static void category(js *j, menu *m, catcodes *cc, int depth) {   // the cursor is on a category object
    if (!js_obj(j)) return;
    int at = m->ncat;
    m_category *c = grow((void **)&m->cat, &m->ncat, sizeof *c);
    void *nc = realloc(cc->codes, (size_t)m->ncat * M_CATPRODS * M_CODE), *nn = nc ? realloc(cc->n, (size_t)m->ncat * sizeof(int)) : NULL;
    if (nc) cc->codes = nc;
    if (nn) cc->n = nn;
    if (!c || !nc || !nn) { j->err = 1; return; }
    cc->n[at] = 0;
    char k[32], code[M_NAME] = "", name[M_NAME] = "";
    while (js_key(j, k, sizeof k)) {
        if (!strcmp(k, "Code")) js_str(j, code, sizeof code);
        else if (!strcmp(k, "Name")) js_str(j, name, sizeof name);
        else if (!strcmp(k, "Products")) {
            if (js_arr(j)) while (js_elem(j)) {
                char pc[M_CODE]; js_str(j, pc, sizeof pc);
                if (pc[0] && cc->n[at] < M_CATPRODS) memcpy(cc->codes[at * M_CATPRODS + cc->n[at]++], pc, M_CODE);
            }
        }
        else if (!strcmp(k, "Categories") && depth < 6) { if (js_arr(j)) while (js_elem(j)) category(j, m, cc, depth + 1); }
        else js_skip(j);
    }
    c = &m->cat[at];   // (the table may have moved while the sub-categories were read)
    snprintf(c->name, sizeof c->name, "%s", name[0] ? name : code); menu_clean(c->name);
}

static void products(js *j, menu *m) {
    char k[40];
    if (js_obj(j)) while (js_key(j, k, sizeof k)) {
        m_product *p = grow((void **)&m->prod, &m->nprod, sizeof *p);
        if (!p) { j->err = 1; return; }
        char f[32];
        if (js_obj(j)) while (js_key(j, f, sizeof f)) {
            if (!strcmp(f, "Code")) js_str(j, p->code, sizeof p->code);
            else if (!strcmp(f, "Name")) js_str(j, p->name, sizeof p->name);
            else if (!strcmp(f, "Description")) js_str(j, p->desc, sizeof p->desc);
            else if (!strcmp(f, "ProductType")) js_str(j, p->type, sizeof p->type);
            else if (!strcmp(f, "AvailableToppings")) js_str(j, p->avail, sizeof p->avail);
            else if (!strcmp(f, "DefaultToppings")) js_str(j, p->deftop, sizeof p->deftop);
            else js_skip(j);
        }
        if (!p->code[0]) snprintf(p->code, sizeof p->code, "%s", k);
        menu_clean(p->name); menu_clean(p->desc);
    }
}

static void variants(js *j, menu *m) {
    char k[40];
    if (js_obj(j)) while (js_key(j, k, sizeof k)) {
        m_variant *v = grow((void **)&m->var, &m->nvar, sizeof *v);
        if (!v) { j->err = 1; return; }
        char f[32]; v->prod = -1;
        if (js_obj(j)) while (js_key(j, f, sizeof f)) {
            if (!strcmp(f, "Code")) js_str(j, v->code, sizeof v->code);
            else if (!strcmp(f, "Name")) js_str(j, v->name, sizeof v->name);
            else if (!strcmp(f, "Price")) v->cents = cents(j);
            else if (!strcmp(f, "ProductCode")) js_str(j, v->prod_code, sizeof v->prod_code);
            else if (!strcmp(f, "Tags")) {
                char t[32];
                if (js_obj(j)) while (js_key(j, t, sizeof t)) { if (!strcmp(t, "DefaultToppings")) js_str(j, v->deftop, sizeof v->deftop); else js_skip(j); }
            }
            else js_skip(j);
        }
        if (!v->code[0]) snprintf(v->code, sizeof v->code, "%s", k);
        menu_clean(v->name);
    }
}

static void toppings(js *j, menu *m) {
    char type[24], k[40];
    if (js_obj(j)) while (js_key(j, type, sizeof type)) {
        if (js_obj(j)) while (js_key(j, k, sizeof k)) {
            m_topping *t = grow((void **)&m->top, &m->ntop, sizeof *t);
            if (!t) { j->err = 1; return; }
            char f[32]; snprintf(t->type, sizeof t->type, "%s", type);
            if (js_obj(j)) while (js_key(j, f, sizeof f)) {
                if (!strcmp(f, "Code")) js_str(j, t->code, sizeof t->code);
                else if (!strcmp(f, "Name")) js_str(j, t->name, sizeof t->name);
                else if (!strcmp(f, "Tags")) {
                    char g[32];
                    if (js_obj(j)) while (js_key(j, g, sizeof g)) { if (!strcmp(g, "Sauce")) t->sauce = js_bool(j); else js_skip(j); }
                }
                else js_skip(j);
            }
            if (!t->code[0]) snprintf(t->code, sizeof t->code, "%.11s", k);
            menu_clean(t->name);
        }
    }
}

static void coupons(js *j, menu *m) {
    char k[40];
    if (js_obj(j)) while (js_key(j, k, sizeof k)) {
        m_coupon *c = grow((void **)&m->coup, &m->ncoup, sizeof *c);
        if (!c) { j->err = 1; return; }
        char f[32]; int said = 0;
        if (js_obj(j)) while (js_key(j, f, sizeof f)) {
            if (!strcmp(f, "Code")) js_str(j, c->code, sizeof c->code);
            else if (!strcmp(f, "Name")) js_str(j, c->name, sizeof c->name);
            else if (!strcmp(f, "Price")) c->cents = cents(j);
            else if (!strcmp(f, "Tags")) {
                char g[32], s[32];
                if (js_obj(j)) while (js_key(j, g, sizeof g)) {
                    if (strcmp(g, "ValidServiceMethods")) { js_skip(j); continue; }
                    said = 1;
                    if (js_type(j) == '[') { js_arr(j); while (js_elem(j)) { js_str(j, s, sizeof s); if (!strcmp(s, "Delivery")) c->delivery = 1; } }
                    else { js_str(j, s, sizeof s); if (strstr(s, "Delivery")) c->delivery = 1; }
                }
            }
            else js_skip(j);
        }
        if (!said) c->delivery = 1;   // no list of service methods: good for all of them
        if (!c->code[0]) snprintf(c->code, sizeof c->code, "%.11s", k);
        menu_clean(c->name);
    }
}

menu *menu_parse(const char *json, size_t n) {
    menu *m = calloc(1, sizeof *m); if (!m) return NULL;
    catcodes cc = {0};
    js j; js_init(&j, json, n);
    char k[40];
    if (js_obj(&j)) while (js_key(&j, k, sizeof k)) {
        if (!strcmp(k, "Categorization")) {
            char f[32];
            if (js_obj(&j)) while (js_key(&j, f, sizeof f)) { if (!strcmp(f, "Food")) category(&j, m, &cc, 0); else js_skip(&j); }
        }
        else if (!strcmp(k, "Products")) products(&j, m);
        else if (!strcmp(k, "Variants")) variants(&j, m);
        else if (!strcmp(k, "Toppings")) toppings(&j, m);
        else if (!strcmp(k, "Coupons")) coupons(&j, m);
        else js_skip(&j);
    }
    if (j.err || !m->nprod || !m->nvar) { free(cc.codes); free(cc.n); menu_free(m); return NULL; }
    // each size knows its product; a size without its own "comes with" list takes the product's
    for (int i = 0; i < m->nvar; i++) {
        m_variant *v = &m->var[i]; v->prod = menu_product(m, v->prod_code);
        if (v->prod >= 0) { m->prod[v->prod].nvar++; if (!v->deftop[0]) memcpy(v->deftop, m->prod[v->prod].deftop, sizeof v->deftop); }
    }
    // categories: codes to products (only those with a size to order), then drop the empty ones
    int w = 0;
    for (int c = 0; c < m->ncat; c++) {
        m_category *cat = &m->cat[c]; cat->n = 0;
        for (int i = 0; i < cc.n[c]; i++) { int p = menu_product(m, cc.codes[c * M_CATPRODS + i]); if (p >= 0 && m->prod[p].nvar) cat->prod[cat->n++] = p; }
        if (cat->n) m->cat[w++] = *cat;
    }
    m->ncat = w;
    free(cc.codes); free(cc.n);
    if (!m->ncat) { menu_free(m); return NULL; }
    return m;
}
