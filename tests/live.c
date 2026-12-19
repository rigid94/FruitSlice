// live.c - "make live": the real hosts, read-only. Checks the certificates against the built-in roots, then looks up
// the store for a landmark's address (the Empire State Building), reads its menu, prices one item and asks the
// tracker about a fictional number. Nothing is ordered and no personal details are sent.
#include <stdio.h>
#include <string.h>
#include "api.h"

int main(void) {
    d_customer c = {0}; d_store s; char why[200]; int bad = 0;
    strcpy(c.street, "350 5th Ave"); strcpy(c.city, "New York"); strcpy(c.region, "NY"); strcpy(c.zip, "10118");
    int e = dom_find_store(&c, &s, why, sizeof why);
    printf("store lookup: %d %s\n", e, e ? why : s.addr); if (e) return 1;
    printf("  open %d online %d wait %d-%d cash %d limit %d min %d exact %d\n", s.open, s.online, s.wait_min, s.wait_max, s.cash, s.cash_limit, s.min_order, s.exact);
    menu *m = NULL; e = dom_menu(s.id, &m, why, sizeof why);
    printf("menu: %d %s\n", e, e ? why : ""); if (e) return 1;
    printf("  %d categories, %d products, %d sizes, %d toppings, %d coupons\n", m->ncat, m->nprod, m->nvar, m->ntop, m->ncoup);
    d_cart cart = {0}; d_quote q;
    int v = menu_variant(m, "14SCREEN"); if (v < 0) v = 0;
    strcpy(cart.item[0].code, m->var[v].code); cart.item[0].qty = 1; cart.n = 1;
    e = dom_price(&c, s.id, &cart, &q, why, sizeof why);
    printf("price: %d status %d total %d.%02d codes [%s] %s\n  %s\n", e, q.status, q.total / 100, q.total % 100, q.codes, e ? why : q.text, q.lines); bad |= e != 0;
    strcpy(c.unit, "7900"); e = dom_price(&c, s.id, &cart, &q, why, sizeof why);
    printf("price with a unit: %d status %d codes [%s] %s\n", e, q.status, q.codes, e ? why : q.text); bad |= e != 0 || q.status < 0;
    d_track t; e = dom_track("2125550100", &t, why, sizeof why);
    printf("tracker: %d %s\n", e, e == DOM_ENONE ? "(no order for a fictional number: as expected)" : why); bad |= e != DOM_ENONE;
    menu_free(m);
    return bad;
}
