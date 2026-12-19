// FruitSlice - order Domino's delivery from the GTA VI phone (unofficial), pay cash at the door, watch the tracker.
// Screens: layout.py. Domino's calls: dom/api.c, always on the SDK's worker (one at a time: g_busy). Nothing here
// places an order by itself: only two presses of "Place order" on the Checkout page do. The log never holds the
// player's name, phone, e-mail or address.
#include <ctype.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "phone.h"
#include "app_gen.h"
#include "api.h"

enum { PG_HOME, PG_DETAILS, PG_MENU, PG_PRODUCTS, PG_SIZES, PG_TOPPINGS, PG_CART, PG_CHECKOUT, PG_TRACK, PG_N };
enum { T_STATUS = 0, T_LINES = 1, T_TOTALS = 2, T_DETAILS = 4, T_STORE = 5, T_CART = 6, T_ORDER = 7, T_TRACKHEAD = 8, T_TRACKBODY = 9 };
#define IS_LIST(p) ((p) >= PG_DETAILS && (p) <= PG_CART)

// ---- what the app knows
static d_customer g_me;
static d_store g_store; static int g_have_store;
static menu *g_menu;
static d_cart g_cart;
static d_quote g_quote; static int g_quoted;       // the cart as it is now has been priced
static int g_page, g_busy, g_want_menu;
static int g_cat = -1, g_prod = -1, g_var = -1;     // the category (-1: deals), product and size being looked at
static m_opt g_top[64]; static int g_topdef[64], g_ntop;   // the toppings of the size being built, and what it comes with
static int g_edit = -1;                             // the details line the keyboard is open for
static double g_page_at;                            // when the app last moved to another page
static double g_arm;                                // when "Place order" was pressed the first time
static double g_track_until, g_track_next; static char g_track_status[40];
static double g_msg_until;                          // a message that a page's own hint shouldn't replace yet

static const struct { const char *key, *label; size_t off, size; int max, need, addr; } F[] = {
#define FIELD(k, l, m, max, need, addr) {k, l, offsetof(d_customer, m), sizeof ((d_customer *)0)->m, max, need, addr}
    FIELD("first", "First name", first, 30, 1, 0), FIELD("last", "Last name", last, 30, 1, 0),
    FIELD("phone", "Phone number", phone, 20, 1, 0), FIELD("email", "E-mail (for the receipt)", email, 80, 1, 0),
    FIELD("street", "Street address", street, 80, 1, 1), FIELD("unit", "Apartment or unit", unit, 12, 0, 1),
    FIELD("city", "City", city, 50, 1, 1), FIELD("region", "State (two letters)", region, 2, 1, 1),
    FIELD("zip", "ZIP code", zip, 10, 1, 1), FIELD("note", "Note for the driver", note, 100, 0, 0),
};
#define NF ((int)(sizeof F / sizeof F[0]))
static char *field(int f) { return (char *)&g_me + F[f].off; }
static int missing(char *out, size_t n) {   // how many needed lines are empty; out: their names
    int k = 0; size_t o = 0; if (n) out[0] = 0;
    for (int f = 0; f < NF; f++) if (F[f].need && !field(f)[0]) {
        if (out && o < n) o += (size_t)snprintf(out + o, n - o, "%s%s", k ? ", " : "", F[f].key);
        k++;
    }
    return k;
}
static int address_set(void) { return g_me.street[0] && g_me.city[0] && g_me.region[0] && g_me.zip[0]; }

static const char *usd(int cents) {
    static char b[4][24]; static int at; char *s = b[at++ & 3];
    snprintf(s, sizeof b[0], "$%d.%02d", cents / 100, cents % 100); return s;
}
static void say(const char *fmt, ...) {      // a message the next page's hint leaves alone for a few seconds
    char b[400]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    phone_text(T_STATUS, b); g_msg_until = phone_now() + 4;
}
static void hint(const char *fmt, ...) {
    if (phone_now() < g_msg_until) return;
    char b[400]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    phone_text(T_STATUS, b);
}

// ---- the list: any number of lines, shown a window at a time through the phone's 32 rows
typedef struct { char title[128], sub[224]; int tag; } lrow;
#define L_MAX 220
#ifndef L_ROWS
#define L_ROWS PHONE_ROWS_MAX   // (a test builds with fewer, to page through a short list)
#endif
#define L_WIN (L_ROWS - 2)
enum { L_PREV = -100, L_NEXT = -101, L_NONE = -102 };
static lrow g_rows[L_MAX]; static int g_n, g_off[PG_N], g_focus[PG_N];
static void l_add(int tag, const char *title, const char *fmt, ...) {
    if (g_n >= L_MAX) return;
    lrow *r = &g_rows[g_n++]; r->tag = tag;
    snprintf(r->title, sizeof r->title, "%s", title);
    va_list a; va_start(a, fmt); vsnprintf(r->sub, sizeof r->sub, fmt, a); va_end(a);
}
// Never no rows: the first row always shows (layout.py: first_row_stays), it is what the selector lands on when a list
// page opens. With no lines it says so, and Cross on it does nothing (l_item: L_NONE).
static void l_show(void) {
    int r = 0, *off = &g_off[g_page];
    if (!g_n) { *off = 0; phone_list_row(0, r++, 0, "Nothing here yet", ""); }
    else if (g_n <= L_ROWS) { *off = 0; for (int i = 0; i < g_n; i++) phone_list_row(0, r++, 0, g_rows[i].title, g_rows[i].sub); }
    else {
        char b[64];
        if (*off >= g_n || *off < 0) *off = 0;
        if (*off > 0) phone_list_row(0, r++, 0, "Previous lines", "");
        for (int i = *off; i < g_n && i < *off + L_WIN; i++) phone_list_row(0, r++, 0, g_rows[i].title, g_rows[i].sub);
        if (*off + L_WIN < g_n) { snprintf(b, sizeof b, "%d more", g_n - *off - L_WIN); phone_list_row(0, r++, 0, "More lines", b); }
    }
    phone_list_count(0, r);
}
static int l_item(int row) {   // the line behind a row: its index, or L_PREV / L_NEXT / L_NONE
    int off = g_off[g_page];
    if (g_n <= L_ROWS) return row < g_n ? row : L_NONE;
    if (off > 0) { if (!row) return L_PREV; row--; }
    if (row < L_WIN && off + row < g_n) return off + row;
    return row == L_WIN && off + L_WIN < g_n ? L_NEXT : L_NONE;
}

// ---- Home's values
static int cart_count(void) { int k = 0; for (int i = 0; i < g_cart.n; i++) k += g_cart.item[i].qty; return k; }
static int cart_cents(void) { int k = 0; for (int i = 0; i < g_cart.n; i++) k += g_cart.item[i].qty * g_cart.item[i].cents; return k; }
static void refresh_home(void) {
    char b[96]; int miss = missing(NULL, 0);
    if (miss) snprintf(b, sizeof b, "%d to fill in", miss); else snprintf(b, sizeof b, "Ready");
    phone_text(T_DETAILS, b);
    if (!g_have_store) snprintf(b, sizeof b, " ");
    else if (!g_store.open || !g_store.online) snprintf(b, sizeof b, "Closed now");
    else if (g_store.wait_max) snprintf(b, sizeof b, "%d-%d min", g_store.wait_min, g_store.wait_max);
    else snprintf(b, sizeof b, "Open");
    phone_text(T_STORE, b);
    int n = cart_count();
    if (n) snprintf(b, sizeof b, "%d item%s", n, n == 1 ? "" : "s"); else snprintf(b, sizeof b, g_cart.ncoupon ? "A deal" : "Empty");
    phone_text(T_CART, b);
    phone_text(T_ORDER, g_track_status[0] && g_track_until > 0 ? dom_status_text(g_track_status) : " ");
}
static void cart_changed(void) { g_quoted = 0; g_arm = 0; refresh_home(); }

// ---- the pages' lines
static void build_details(void) {
    g_n = 0;
    for (int f = 0; f < NF; f++) l_add(f, F[f].label, "%s", field(f)[0] ? field(f) : F[f].need ? "Needed" : "Optional");
    hint("Cross on a line to type it. Domino's gets the address when you look for a store, and the rest only when you place an order.");
}
static void build_menu(void) {
    g_n = 0;
    if (!g_menu) { l_add(L_NONE, "The menu isn't loaded", "Go back and choose Menu"); return; }
    int deals = 0; for (int i = 0; i < g_menu->ncoup; i++) deals += g_menu->coup[i].delivery;
    if (deals) l_add(-1, "Deals", "%d coupon%s for delivery", deals, deals == 1 ? "" : "s");
    for (int i = 0; i < g_menu->ncat; i++) l_add(i, g_menu->cat[i].name, "%d item%s", g_menu->cat[i].n, g_menu->cat[i].n == 1 ? "" : "s");
    hint("Your store: %s.", g_store.addr[0] ? g_store.addr : "found");
}
static int in_cart(const char *coupon) { for (int i = 0; i < g_cart.ncoupon; i++) if (!strcmp(g_cart.coupon[i], coupon)) return i; return -1; }
static void build_products(void) {
    g_n = 0;
    if (!g_menu) return;
    if (g_cat < 0) {
        for (int i = 0; i < g_menu->ncoup; i++) {
            const m_coupon *c = &g_menu->coup[i]; if (!c->delivery) continue;
            char price[32] = ""; if (c->cents) snprintf(price, sizeof price, ", %s", usd(c->cents));
            l_add(i, c->name, "Code %s%s%s", c->code, price, in_cart(c->code) >= 0 ? ", in the cart" : "");
        }
        hint("Cross puts a deal in the cart, Cross again takes it out. Add the items it names, then check out.");
    } else if (g_cat < g_menu->ncat) {
        const m_category *c = &g_menu->cat[g_cat];
        for (int i = 0; i < c->n; i++) l_add(c->prod[i], g_menu->prod[c->prod[i]].name, "%s", g_menu->prod[c->prod[i]].desc);
        hint("%s", c->name);
    }
}
static void build_sizes(void) {
    g_n = 0;
    if (!g_menu || g_prod < 0 || g_prod >= g_menu->nprod) return;
    for (int i = 0; i < g_menu->nvar; i++) if (g_menu->var[i].prod == g_prod) l_add(i, g_menu->var[i].name, "%s", usd(g_menu->var[i].cents));
    const m_product *p = &g_menu->prod[g_prod];
    hint("%s%s%s", p->name, p->desc[0] ? ": " : "", p->desc);
}
static const char *amount(int q10) { return q10 <= 0 ? "None" : q10 <= 5 ? "Light" : q10 <= 10 ? "Normal" : "Extra"; }
static const char *top_name(int i) {
    const m_topping *t = g_menu && g_prod >= 0 ? menu_topping(g_menu, g_menu->prod[g_prod].type, g_top[i].code) : NULL;
    return t && t->name[0] ? t->name : g_top[i].code;
}
static void build_toppings(void) {
    g_n = 0;
    if (!g_menu || g_var < 0 || g_var >= g_menu->nvar) return;
    l_add(-1, "Add to cart", "%s, from %s", g_menu->var[g_var].name, usd(g_menu->var[g_var].cents));
    for (int i = 0; i < g_ntop; i++) l_add(i, top_name(i), "%s%s", amount(g_top[i].q10), g_top[i].q10 == g_topdef[i] && g_topdef[i] ? " (comes with it)" : "");
    hint("Cross changes an amount: none, normal, extra, light. Whole pizza only.");
}
static void build_cart(void) {
    g_n = 0;
    if (!g_cart.n && !g_cart.ncoupon) { l_add(L_NONE, "The cart is empty", "Open the menu to add something"); hint(" "); return; }
    if (g_cart.n) l_add(-1, "Checkout", "%d item%s, about %s before fees and tax", cart_count(), cart_count() == 1 ? "" : "s", usd(cart_cents()));
    for (int i = 0; i < g_cart.n; i++) {
        const d_item *it = &g_cart.item[i]; char t[160];
        snprintf(t, sizeof t, "%d x %s", it->qty, it->name);
        l_add(i, t, "%s%s%s", usd(it->cents), it->what[0] ? ", " : "", it->what);
    }
    for (int i = 0; i < g_cart.ncoupon; i++) {
        char t[40]; const char *name = "";
        snprintf(t, sizeof t, "Deal %s", g_cart.coupon[i]);
        if (g_menu) for (int k = 0; k < g_menu->ncoup; k++) if (!strcmp(g_menu->coup[k].code, g_cart.coupon[i])) name = g_menu->coup[k].name;
        l_add(1000 + i, t, "%s", name);
    }
    l_add(-2, "Empty the cart", "");
    hint("Cross on an item or a deal takes one out.");
}

static void show_quote(void) {
    char b[512];
    if (!g_quoted) { phone_text(T_LINES, " "); phone_text(T_TOTALS, " "); return; }
    snprintf(b, sizeof b, "%s", g_quote.lines);
    if (strlen(g_quote.lines) >= sizeof b) { char *cut = b + sizeof b - 8, *nl = NULL; for (char *p = b; (p = strstr(p, "~n~")) && p < cut; p += 3) nl = p; if (nl) strcpy(nl, "~n~..."); }
    phone_text(T_LINES, b[0] ? b : " ");
    if (g_quote.status < 0) { phone_text(T_TOTALS, " "); return; }
    int o = snprintf(b, sizeof b, "Food %s~n~Delivery fee %s~n~Tax %s", usd(g_quote.food), usd(g_quote.fee), usd(g_quote.tax));
    if (g_quote.savings > 0) o += snprintf(b + o, sizeof b - (size_t)o, "~n~Deals saved %s", usd(g_quote.savings));
    o += snprintf(b + o, sizeof b - (size_t)o, "~n~~COLOR_PURE_WHITE~Total %s, in cash to the driver~s~", usd(g_quote.total));
    if (g_quote.wait[0] && (size_t)o < sizeof b) o += snprintf(b + o, sizeof b - (size_t)o, "~n~About %s minutes", g_quote.wait);
    if ((size_t)o < sizeof b) snprintf(b + o, sizeof b - (size_t)o, "~n~To %.150s%s%.20s", g_store.to, g_me.unit[0] ? ", unit " : "", g_me.unit);
    phone_text(T_TOTALS, b);
}
static void show_track(const char *head, const char *fmt, ...) {
    char b[500]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    phone_text(T_TRACKHEAD, head); phone_text(T_TRACKBODY, b[0] ? b : " ");
}

static void fill(int page) {
    switch (page) {
    case PG_HOME: {
        char m[120];
        if (missing(m, sizeof m)) hint("Start with Your details: Domino's needs a name, a phone number, an e-mail and the address.");
        else if (!g_have_store) hint("Find my store checks which Domino's delivers to you.");
        else if (!g_cart.n) hint("Open the menu and add something.");
        else hint("Open the cart to check out.");
        break; }
    case PG_DETAILS: build_details(); break;
    case PG_MENU: build_menu(); break;
    case PG_PRODUCTS: build_products(); break;
    case PG_SIZES: build_sizes(); break;
    case PG_TOPPINGS: build_toppings(); break;
    case PG_CART: build_cart(); break;
    case PG_CHECKOUT: show_quote(); break;
    }
    if (IS_LIST(page)) { l_show(); phone_list_focus(0, g_focus[page]); }
    refresh_home();
}
static void go(int page) {   // forward to a page: its list starts at the top
    g_page = page; g_focus[page] = 0; g_off[page] = 0;
    g_page_at = phone_now(); g_arm = 0;
    fill(page); phone_page(page);
}

// ---- the cart
static void add_item(int var, const char *opts, const char *what) {
    const m_variant *v = &g_menu->var[var];
    for (int i = 0; i < g_cart.n; i++) if (!strcmp(g_cart.item[i].code, v->code) && !strcmp(g_cart.item[i].opts, opts)) {
        if (g_cart.item[i].qty < 25) g_cart.item[i].qty++;
        say("Another %s is in the cart.", v->name); cart_changed(); return;
    }
    if (g_cart.n >= D_ITEMS) { say("The cart is full."); return; }
    d_item *it = &g_cart.item[g_cart.n++]; memset(it, 0, sizeof *it);
    snprintf(it->code, sizeof it->code, "%s", v->code); snprintf(it->name, sizeof it->name, "%s", v->name);
    snprintf(it->opts, sizeof it->opts, "%s", opts); snprintf(it->what, sizeof it->what, "%s", what);
    it->qty = 1; it->cents = v->cents;
    say("%s is in the cart.", v->name); cart_changed();
}
static void add_built(void) {   // the size on the Toppings page, with what was chosen there
    m_opt o[64]; int n = 0; char opts[640], what[200] = ""; size_t w = 0;
    for (int i = 0; i < g_ntop; i++) {
        int q = g_top[i].q10, d = g_topdef[i];
        if (q <= 0 && d <= 0) continue;
        o[n++] = g_top[i];
        if (q == d) continue;   // as it comes: not worth a word
        if (w < sizeof what) w += (size_t)snprintf(what + w, sizeof what - w, "%s%s%s", w ? ", " : "", q <= 0 ? "No " : q <= 5 ? "Light " : q > 10 ? "Extra " : "", top_name(i));
    }
    if (dom_options_json(o, n, opts, sizeof opts) >= sizeof opts) { say("Too many toppings for one item."); return; }
    add_item(g_var, opts, what);
}
static void start_toppings(int var) {
    const m_variant *v = &g_menu->var[var]; const m_product *p = &g_menu->prod[v->prod];
    m_opt def[64]; int nd = menu_opts(v->deftop, def, 64, 10);
    g_ntop = menu_opts(p->avail, g_top, 64, 0);
    for (int i = 0; i < g_ntop; i++) {
        g_top[i].q10 = g_topdef[i] = 0;
        for (int k = 0; k < nd; k++) if (!strcmp(def[k].code, g_top[i].code)) g_top[i].q10 = g_topdef[i] = def[k].q10 > 15 ? 15 : def[k].q10;
    }
}
static void cycle_topping(int i) {
    static const int next[] = {10, 15, 5, 0};   // none -> normal -> extra -> light -> none
    int q = g_top[i].q10, at = q <= 0 ? 0 : q == 10 ? 1 : q == 15 ? 2 : 3;
    g_top[i].q10 = next[at];
    const m_topping *t = menu_topping(g_menu, g_menu->prod[g_prod].type, g_top[i].code);
    if (t && t->sauce && g_top[i].q10 > 0)   // one sauce at a time
        for (int k = 0; k < g_ntop; k++) { const m_topping *o = menu_topping(g_menu, g_menu->prod[g_prod].type, g_top[k].code); if (k != i && o && o->sauce) g_top[k].q10 = 0; }
}

// ---- Domino's calls, on the worker
enum { J_STORE = 1, J_MENU, J_PRICE, J_PLACE, J_TRACK, J_PROBE };
typedef struct {
    int kind, notify, rc; char why[200], prev[40], order_id[64], store_id[12];
    d_customer me; d_cart cart;
    d_store store; menu *menu; d_quote quote; d_track track;
} jobx;

static void *work(void *arg) {
    jobx *j = arg;
    switch (j->kind) {
    case J_STORE: j->rc = dom_find_store(&j->me, &j->store, j->why, sizeof j->why); break;
    case J_MENU: j->rc = dom_menu(j->store_id, &j->menu, j->why, sizeof j->why); break;
    case J_PRICE: j->rc = dom_price(&j->me, j->store_id, &j->cart, &j->quote, j->why, sizeof j->why); break;
    case J_PLACE: j->rc = dom_place(&j->me, j->store_id, &j->cart, j->order_id, &j->quote, j->why, sizeof j->why); break;
    case J_TRACK:
        j->rc = dom_track(j->me.phone, &j->track, j->why, sizeof j->why);
        if (j->rc == DOM_OK && j->notify && strcmp(j->track.status, j->prev)) {   // the order moved on: say so over the game
            char b[160]; const char *t = dom_status_text(j->track.status);
            if (j->track.driver[0] && !strcmp(t, "Out for delivery")) snprintf(b, sizeof b, "Out for delivery with %s", j->track.driver);
            else snprintf(b, sizeof b, "%s", t);
            if (phone_toast("FruitSlice", b) != 0 || !strcmp(t, "Out for delivery")) { char n[200]; snprintf(n, sizeof n, "FruitSlice: %s", b); phone_notify(n); }
        }
        break;
    case J_PROBE: {   // the console's self-test: read-only calls and one price, never an order
        j->rc = dom_find_store(&j->me, &j->store, j->why, sizeof j->why);
        phone_log("probe: store lookup %d %s%s", j->rc, j->rc ? j->why : "found", j->rc ? "" : j->store.open ? ", open" : ", closed");
        if (j->rc) break;
        j->rc = dom_menu(j->store.id, &j->menu, j->why, sizeof j->why);
        if (j->rc) { phone_log("probe: menu %d %s", j->rc, j->why); break; }
        phone_log("probe: menu %d categories, %d products, %d sizes, %d toppings, %d coupons", j->menu->ncat, j->menu->nprod, j->menu->nvar, j->menu->ntop, j->menu->ncoup);
        for (int i = 0; i < j->menu->nvar && !j->cart.n; i++) if (j->menu->var[i].prod >= 0 && j->menu->var[i].cents > 0) {
            snprintf(j->cart.item[0].code, sizeof j->cart.item[0].code, "%s", j->menu->var[i].code); j->cart.item[0].qty = 1; j->cart.n = 1;
        }
        j->rc = dom_price(&j->me, j->store.id, &j->cart, &j->quote, j->why, sizeof j->why);
        phone_log("probe: price %d status %d total %d cents (%s)", j->rc, j->quote.status, j->quote.total, j->rc ? j->why : j->quote.codes);
        d_track t; char w[200]; int e = dom_track("0000000000", &t, w, sizeof w);
        phone_log("probe: tracker %d (%s)", e, e == DOM_ENONE ? "answered, no order: as expected" : w);
        break; }
    }
    return j;
}

static int start(int kind, int notify);
static void done(void *result, int status, void *arg) {
    jobx *j = arg; (void)result;
    if (g_busy == j->kind) g_busy = 0;
    if (status != PHONE_JOB_DONE) { menu_free(j->menu); free(j); return; }
    switch (j->kind) {
    case J_STORE:
        if (j->rc == DOM_OK) {
            if (g_have_store && strcmp(g_store.id, j->store.id)) { menu_free(g_menu); g_menu = NULL; memset(&g_cart, 0, sizeof g_cart); }   // another store: another menu
            g_store = j->store; g_have_store = 1; cart_changed();
            phone_log("store found (%s, %s)", g_store.open && g_store.online ? "open" : "closed", g_store.exact ? "exact address" : "address not matched exactly");
            if (!g_store.open || !g_store.online) say("Your store is %s, but it isn't taking delivery orders right now.", g_store.addr);
            else if (!g_store.exact) say("Store found, but Domino's didn't match the street address exactly. Check Your details.");
            else say("Your store is %s. Delivery takes about %d-%d minutes.", g_store.addr, g_store.wait_min, g_store.wait_max);
            if (g_want_menu && !g_menu) start(J_MENU, 0); else if (g_want_menu) { g_want_menu = 0; go(PG_MENU); }
        } else {
            g_want_menu = 0; phone_log("store lookup failed: %d %s", j->rc, j->rc == DOM_ENONE ? "" : j->why);
            say(j->rc == DOM_ENONE ? "No Domino's delivers to that address. Check Your details." : "Domino's didn't answer. Try again in a moment.");
        }
        break;
    case J_MENU:
        if (j->rc == DOM_OK) {
            menu_free(g_menu); g_menu = j->menu; j->menu = NULL;
            phone_log("menu: %d categories, %d products, %d sizes", g_menu->ncat, g_menu->nprod, g_menu->nvar);
            if (g_want_menu) { g_want_menu = 0; go(PG_MENU); } else say("The menu is loaded.");
        } else { g_want_menu = 0; phone_log("menu failed: %d %s", j->rc, j->why); say("The menu didn't load. Try again in a moment."); }
        break;
    case J_PRICE:
        if (j->rc == DOM_OK) {
            g_quote = j->quote; g_quoted = 1; phone_log("priced: status %d, %d cents (%s)", g_quote.status, g_quote.total, g_quote.codes);
            if (g_quote.status < 0) say("%s", g_quote.text);
            else say("%s%s", g_quote.text[0] ? g_quote.text : "Priced. ", g_quote.text[0] ? "" : "Place order sends it to the store.");
        } else {
            g_quoted = 0; phone_log("price failed: %d %s", j->rc, j->why);
            say(j->rc == DOM_ECHECK ? "Domino's asked for a human check, which this app won't get around. Order on dominos.com instead." : "Domino's didn't answer. Try Price it again.");
        }
        if (g_page == PG_CHECKOUT) show_quote();
        break;
    case J_PLACE:
        g_arm = 0;
        if (j->rc == DOM_OK && j->quote.status >= 0) {
            phone_log("order placed: status %d, %d cents", j->quote.status, j->quote.total);
            int total = j->quote.total ? j->quote.total : g_quote.total;
            memset(&g_cart, 0, sizeof g_cart); cart_changed();
            g_track_until = phone_now() + 3 * 3600; g_track_next = phone_now() + 20; snprintf(g_track_status, sizeof g_track_status, "Placed");
            phone_pref_set_int("track_until", (int)g_track_until); phone_pref_set_text("track_status", g_track_status); phone_pref_save();
            show_track("Order placed", "Have %s in cash ready for the driver.%s%s%s~n~The tracker updates by itself, and tells you over the game when the order moves on.",
                       usd(total), j->quote.wait[0] ? "~n~About " : "", j->quote.wait, j->quote.wait[0] ? " minutes." : "");
            say("Order placed."); go(PG_TRACK);
            phone_toast("FruitSlice", "Order placed. Have the cash ready.");
        } else if (j->rc == DOM_OK || j->rc == DOM_ECHECK) {
            phone_log("order refused: %d status %d (%s)", j->rc, j->quote.status, j->quote.codes);
            say("Not ordered. %s", j->quote.text[0] ? j->quote.text : "Domino's refused the order.");
        } else {   // no readable answer: the store may have it or not, so never send it again blindly
            phone_log("order: no answer (%d %s)", j->rc, j->why);
            g_track_until = phone_now() + 3600; g_track_next = phone_now() + 15;
            say("No answer from Domino's, so the order may or may not have gone through. Check the tracker%s%s before trying again.",
                g_store.phone[0] ? " or call the store at " : "", g_store.phone);
        }
        refresh_home();
        break;
    case J_TRACK:
        if (j->rc == DOM_OK) {
            const char *t = dom_status_text(j->track.status); char who[96] = "";
            if (strcmp(g_track_status, j->track.status)) { snprintf(g_track_status, sizeof g_track_status, "%s", j->track.status); phone_pref_set_text("track_status", g_track_status); phone_log("tracker: %s", g_track_status); }
            if (j->track.driver[0]) snprintf(who, sizeof who, "~n~Driver: %s", j->track.driver);
            else if (j->track.manager[0]) snprintf(who, sizeof who, "~n~Looked after by %s", j->track.manager);
            show_track(t, "%s%s%s%s%s", j->track.desc, who, j->track.wait[0] ? "~n~About " : "", j->track.wait, j->track.wait[0] ? " minutes from when it was placed" : "");
            if (!strcmp(t, "Delivered") || !strcmp(t, "Cancelled")) { g_track_until = 0; phone_pref_set_int("track_until", 0); }
            else if (g_track_until <= 0) g_track_until = phone_now() + 2 * 3600;   // an order made elsewhere: follow it too
        } else if (j->rc == DOM_ENONE) {
            if (g_track_until > 0) show_track("Waiting for the store", "The order hasn't shown up on the tracker yet. That can take a minute or two.");
            else show_track("No order found", "The tracker finds orders by the phone number in Your details.");
        } else if (!j->notify) show_track("Tracker didn't answer", "Try Check now in a moment.");
        refresh_home();
        break;
    case J_PROBE: phone_log("probe: done (%d)", j->rc); break;
    }
    menu_free(j->menu); free(j);
}

static int start(int kind, int notify) {
    if (g_busy) return 0;
    jobx *j = calloc(1, sizeof *j); if (!j) return 0;
    j->kind = kind; j->notify = notify; j->me = g_me; j->cart = g_cart;
    snprintf(j->store_id, sizeof j->store_id, "%s", g_store.id);
    snprintf(j->order_id, sizeof j->order_id, "%s", g_quote.order_id);
    snprintf(j->prev, sizeof j->prev, "%s", g_track_status);
    if (kind == J_PROBE && !address_set()) {   // no address typed yet: a landmark's, for the read-only calls
        memset(&j->me, 0, sizeof j->me);
        snprintf(j->me.street, sizeof j->me.street, "350 5th Ave"); snprintf(j->me.city, sizeof j->me.city, "New York");
        snprintf(j->me.region, sizeof j->me.region, "NY"); snprintf(j->me.zip, sizeof j->me.zip, "10118");
    }
    if (phone_job(work, j, done) <= 0) { free(j); return 0; }
    g_busy = kind; return 1;
}

// ---- events
static void find_store(void) {
    if (!address_set()) { g_want_menu = 0; say("Fill in the address in Your details first."); return; }
    if (start(J_STORE, 0)) say("Looking for your store..."); else { g_want_menu = 0; say("One moment, still working."); }
}
static void price(void) {
    if (!g_cart.n) { say("The cart is empty."); return; }
    if (!g_have_store) { say("Find your store first."); return; }
    if (start(J_PRICE, 0)) { g_quoted = 0; show_quote(); say("Asking Domino's for the price..."); } else say("One moment, still working.");
}
static void place(void) {
    char m[120]; double now = phone_now();
    if (g_busy) { say("One moment, still working."); return; }
    if (!g_cart.n) { say("The cart is empty."); return; }
    if (!g_quoted) { say("Price the order first."); return; }
    if (g_quote.status < 0) { say("%s", g_quote.text[0] ? g_quote.text : "Domino's didn't accept this order."); return; }
    if (missing(m, sizeof m)) { say("Still needed in Your details: %s.", m); return; }
    if (!g_store.open || !g_store.online) { say("The store isn't taking delivery orders right now."); return; }
    if (g_store.cash == 0) { say("This store doesn't take cash for online orders, and cash is the only way this app pays."); return; }
    if (g_store.cash_limit && g_quote.total > g_store.cash_limit) { say("Over the store's cash limit of %s.", usd(g_store.cash_limit)); return; }
    if (g_store.min_order && g_quote.food < g_store.min_order) { say("Under the store's delivery minimum of %s.", usd(g_store.min_order)); return; }
    if (!g_arm || now - g_arm > 15) { g_arm = now; say("Press Place order again to send it: %s in cash, to %s.", usd(g_quote.total), g_store.to); return; }
    if (now - g_arm < 1.0) return;   // a double press isn't a yes
    g_arm = 0;
    if (start(J_PLACE, 0)) say("Sending the order to the store..."); else say("One moment, still working.");
}
static void track_now(void) {
    if (!g_me.phone[0]) { show_track("No phone number yet", "The tracker finds orders by the phone number in Your details."); return; }
    if (start(J_TRACK, 0)) { if (!g_track_status[0] || g_track_until <= 0) show_track("Checking...", " "); }
}

static void typed(const char *text) {
    int f = g_edit; g_edit = -1;
    if (f < 0 || f >= NF) return;
    char v[160]; size_t o = 0;
    while (*text == ' ') text++;
    for (const char *p = text; *p && o + 1 < sizeof v && o + 1 < F[f].size; p++) {
        if (!strcmp(F[f].key, "phone")) { if (isdigit((unsigned char)*p)) v[o++] = *p; }
        else if (!strcmp(F[f].key, "region")) { if (isalpha((unsigned char)*p)) v[o++] = (char)toupper((unsigned char)*p); }
        else if ((unsigned char)*p >= 0x20) v[o++] = *p;
    }
    while (o && v[o - 1] == ' ') o--;
    v[o] = 0;
    if (!strcmp(F[f].key, "phone") && o == 11 && v[0] == '1') memmove(v, v + 1, o);   // without the country's 1
    if (!strcmp(field(f), v)) return;
    snprintf(field(f), F[f].size, "%s", v);
    if (phone_pref_set_text(F[f].key, v) != 0) phone_log("details: a line couldn't be saved");
    if (F[f].addr) g_have_store = 0;   // another address: maybe another store
    cart_changed();
    if (g_page == PG_DETAILS) fill(PG_DETAILS);
}

static void row_pressed(int row) {
    int it = l_item(row);
    if (it == L_NONE) return;
    if (it == L_PREV || it == L_NEXT) {
        g_off[g_page] += it == L_NEXT ? L_WIN : -L_WIN; if (g_off[g_page] < 0) g_off[g_page] = 0;
        g_focus[g_page] = 0; l_show(); phone_list_focus(0, 0); return;
    }
    int tag = g_rows[it].tag;
    g_focus[g_page] = row;
    switch (g_page) {
    case PG_DETAILS:
        g_edit = tag;
        if (phone_text_input(F[tag].label, field(tag), (unsigned)F[tag].max) != 0) { g_edit = -1; say("The keyboard didn't open. Try again."); }
        break;
    case PG_MENU: if (tag != L_NONE) { g_cat = tag; go(PG_PRODUCTS); } break;
    case PG_PRODUCTS:
        if (!g_menu) break;
        if (g_cat < 0) {
            const m_coupon *c = &g_menu->coup[tag]; int at = in_cart(c->code);
            if (at >= 0) { memmove(g_cart.coupon[at], g_cart.coupon[at + 1], (size_t)(g_cart.ncoupon - at - 1) * sizeof g_cart.coupon[0]); g_cart.ncoupon--; say("Deal %s is out of the cart.", c->code); }
            else if (g_cart.ncoupon >= D_COUPONS) say("That's as many deals as the cart takes.");
            else { snprintf(g_cart.coupon[g_cart.ncoupon++], sizeof g_cart.coupon[0], "%s", c->code); say("In the cart: %s", c->name); }
            cart_changed(); fill(PG_PRODUCTS);
        } else { g_prod = tag; go(PG_SIZES); }
        break;
    case PG_SIZES:
        if (!g_menu || tag < 0 || tag >= g_menu->nvar) break;
        g_var = tag;
        if (g_menu->prod[g_prod].avail[0]) { start_toppings(tag); go(PG_TOPPINGS); }
        else { add_item(tag, "{}", ""); go(PG_PRODUCTS); }
        break;
    case PG_TOPPINGS:
        if (!g_menu) break;
        if (tag < 0) { add_built(); go(PG_PRODUCTS); }
        else { cycle_topping(tag); fill(PG_TOPPINGS); }
        break;
    case PG_CART:
        if (tag == -1) { go(PG_CHECKOUT); if (!g_quoted) price(); }
        else if (tag == -2) { memset(&g_cart, 0, sizeof g_cart); cart_changed(); g_focus[PG_CART] = 0; fill(PG_CART); }
        else if (tag >= 1000 && tag - 1000 < g_cart.ncoupon) {
            int at = tag - 1000; memmove(g_cart.coupon[at], g_cart.coupon[at + 1], (size_t)(g_cart.ncoupon - at - 1) * sizeof g_cart.coupon[0]); g_cart.ncoupon--;
            cart_changed(); fill(PG_CART);
        }
        else if (tag >= 0 && tag < g_cart.n) {
            if (--g_cart.item[tag].qty <= 0) { memmove(&g_cart.item[tag], &g_cart.item[tag + 1], (size_t)(g_cart.n - tag - 1) * sizeof g_cart.item[0]); g_cart.n--; }
            cart_changed(); fill(PG_CART);
        }
        break;
    }
}

void app_init(void) {
    for (int f = 0; f < NF; f++) phone_pref_text(F[f].key, field(f), F[f].size, "");
    g_track_until = phone_pref_int("track_until", 0);
    phone_pref_text("track_status", g_track_status, sizeof g_track_status, "");
    if (g_track_until < phone_now()) g_track_until = 0;
    g_track_next = phone_now() + 10;
    show_track(g_track_until > 0 ? "Checking..." : "No order yet", " ");
    phone_text(T_LINES, " "); phone_text(T_TOTALS, " ");
    fill(PG_HOME);
    phone_log("FruitSlice " DOM_AGENT " started (details %s)", missing(NULL, 0) ? "incomplete" : "complete");
}

void app_tick(double now) {
    if (g_track_until > 0 && now > g_track_until) { g_track_until = 0; phone_pref_set_int("track_until", 0); refresh_home(); }
    if (g_track_until > 0 && now >= g_track_next && !g_busy && g_me.phone[0]) { g_track_next = now + 30; start(J_TRACK, 1); }
    if (phone_trigger("probe")) { if (start(J_PROBE, 0)) phone_log("probe: started"); else phone_log("probe: busy"); }
}

// One press can reach two controls on the console: the one under the selector, and the one that was selected on the
// page before (seen 2026-12-16: Cross on the first row of Your details also sent Home's "Your details", and Cross on
// that cell also sent the list's first row). So a press counts only for a control of the page on screen, and not in
// the moment after the app changed page: the second half of the press that changed it.
#ifndef PRESS_GUARD_S
#define PRESS_GUARD_S 0.4
#endif
static int stray(int ev) {
    int on;
    if (PHONE_EV_IS_ROW(ev)) on = g_page >= PG_DETAILS && g_page <= PG_CART;
    else switch (ev) {
    case EV_FS_DETAILS: case EV_FS_STORE: case EV_FS_MENU: case EV_FS_CART: case EV_FS_TRACK: on = g_page == PG_HOME; break;
    case EV_FS_PRICE: case EV_FS_PLACE: on = g_page == PG_CHECKOUT; break;
    case EV_FS_TRACKNOW: on = g_page == PG_TRACK; break;
    default: return 0;
    }
    return !on || phone_now() - g_page_at < PRESS_GUARD_S;
}

void app_event(int ev) {
    if (PHONE_EV_IS_ROW_FOCUS(ev)) return;
    if (stray(ev)) return;
    if (PHONE_EV_IS_ROW(ev)) { row_pressed(PHONE_EV_ROW_OF(ev)); return; }
    if (ev >= PHONE_EV_PAGE(0) && ev < PHONE_EV_PAGE(PG_N)) { g_page = ev - PHONE_EV_PAGE(0); g_arm = 0; fill(g_page); return; }
    switch (ev) {
    case PHONE_EV_TEXT: {
        char text[PHONE_TEXT_MAX * 3 + 1];
        if (phone_text_input_result(text, sizeof text) == PHONE_TEXT_OK) typed(text); else g_edit = -1;
        break; }
    case EV_FS_DETAILS: go(PG_DETAILS); break;
    case EV_FS_STORE: g_want_menu = 0; find_store(); break;
    case EV_FS_MENU:
        if (g_menu && g_have_store) { go(PG_MENU); break; }
        g_want_menu = 1;
        if (!g_have_store) find_store();
        else if (start(J_MENU, 0)) say("Loading the menu..."); else { g_want_menu = 0; say("One moment, still working."); }
        break;
    case EV_FS_CART: go(PG_CART); break;
    case EV_FS_TRACK: go(PG_TRACK); track_now(); break;
    case EV_FS_TRACKNOW: track_now(); break;
    case EV_FS_PRICE: price(); break;
    case EV_FS_PLACE: place(); break;
    }
}
