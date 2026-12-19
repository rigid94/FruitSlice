// test_menu.c - the menu reader against a saved menu (testdata/menu.json, a real store's on 2026-12-15).
#include <stdlib.h>
#include "t.h"
#include "menu.h"

static char *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)l + 1); *n = fread(b, 1, (size_t)l, f); b[*n] = 0; fclose(f); return b;
}
int main(void) {
    size_t n; char *t = slurp("testdata/menu.json", &n);
    CHECK(t != NULL); if (!t) T_END();
    menu *m = menu_parse(t, n);
    CHECK(m != NULL); if (!m) T_END();
    CHECK_INT(m->nprod, 69); CHECK_INT(m->nvar, 214); CHECK_INT(m->ncoup, 24);
    CHECK(m->ncat >= 9);
    int spec = -1, drinks = -1;
    for (int i = 0; i < m->ncat; i++) {
        CHECK(m->cat[i].n > 0); CHECK(m->cat[i].name[0] != 0);
        if (!strcmp(m->cat[i].name, "Specialty Pizzas")) spec = i;
        if (!strcmp(m->cat[i].name, "Drinks")) drinks = i;
    }
    CHECK(spec >= 0); CHECK(drinks >= 0);
    if (spec >= 0) { CHECK_INT(m->cat[spec].n, 12); CHECK_STR(m->prod[m->cat[spec].prod[0]].name, "Sweet Heat Smokehouse"); }
    if (drinks >= 0) CHECK_INT(m->cat[drinks].n, 6);
    int v = menu_variant(m, "14SCREEN");
    CHECK(v >= 0);
    if (v >= 0) {
        CHECK_INT(m->var[v].cents, 1699); CHECK_STR(m->var[v].name, "Large (14\") Hand Tossed Pizza");
        CHECK_STR(m->prod[m->var[v].prod].code, "S_PIZZA"); CHECK_STR(m->var[v].deftop, "X=1,C=1,GOB=1");
        CHECK_INT(m->prod[m->var[v].prod].nvar, 10);
    }
    v = menu_variant(m, "2LCOKE"); CHECK(v >= 0);
    if (v >= 0) { CHECK_INT(m->var[v].cents, 349); CHECK(strstr(m->var[v].name, "\xC2\xAE") == NULL); CHECK_STR(m->prod[m->var[v].prod].avail, ""); }
    const m_topping *x = menu_topping(m, "Pizza", "X"), *p = menu_topping(m, "Pizza", "P");
    CHECK(x && x->sauce); CHECK(p && !p->sauce); if (p) CHECK_STR(p->name, "Pepperoni");
    CHECK(menu_topping(m, "Pizza", "nope") == NULL);
    int del = 0; for (int i = 0; i < m->ncoup; i++) del += m->coup[i].delivery;
    CHECK_INT(del, 22);
    for (int i = 0; i < m->ncoup; i++) if (!strcmp(m->coup[i].code, "2519")) { CHECK_INT(m->coup[i].cents, 899); CHECK_STR(m->coup[i].name, "Small 1-Topping Pizza & 20oz Soda"); }
    menu_free(m);

    m_opt o[8];
    CHECK_INT(menu_opts("X=0:0.5:1:1.5,Bq,Xw=0:0.5:1:1.5,C", o, 8, 0), 4); CHECK_STR(o[1].code, "Bq"); CHECK_INT(o[1].q10, 0); CHECK_STR(o[2].code, "Xw");
    CHECK_INT(menu_opts("X=1,C=1.5,P=0.5", o, 8, 10), 3); CHECK_INT(o[0].q10, 10); CHECK_INT(o[1].q10, 15); CHECK_INT(o[2].q10, 5);
    CHECK_INT(menu_opts("", o, 8, 10), 0); CHECK_INT(menu_opts("A,B,C", o, 2, 10), 2);
    char s[64] = "Coke\xC2\xAE Zero~Sugar\xE2\x84\xA2 "; menu_clean(s); CHECK_STR(s, "Coke Zero-Sugar");

    CHECK(menu_parse("{\"Products\":{}}", 15) == NULL);
    CHECK(menu_parse("not json", 8) == NULL);
    t[n / 2] = 0; CHECK(menu_parse(t, n / 2) == NULL);   // cut off half way
    free(t);
    T_END();
}
