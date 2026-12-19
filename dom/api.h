// api.h - the calls the app makes to Domino's: the same JSON endpoints its own ordering site uses (no account, no
// key). Finding the store, the menu and pricing send only the delivery address; the name, phone and e-mail go out
// with dom_place alone. Every call blocks (up to 15 s a read): run them on a worker, never on the phone's loop.
#pragma once
#include <stddef.h>
#include "menu.h"

#define DOM_AGENT "FruitSlice/0.1.2"
enum {
    DOM_OK = 0,
    DOM_ENET = -1,      // no answer (why has the line for the log)
    DOM_EHTTP = -2,     // an HTTP status other than 200
    DOM_EPARSE = -3,    // the answer wasn't what was expected
    DOM_ENONE = -4,     // nothing found: no store delivers there / no order for that phone number
    DOM_ECHECK = -5,    // Domino's asked for a human check: the app stops there
};

typedef struct { char first[40], last[40], phone[24], email[96], street[96], unit[24], city[64], region[8], zip[16], note[128]; } d_customer;

typedef struct {
    char id[12], phone[24], addr[160];
    char to[200];              // the delivery address as Domino's understood it
    int exact;                 // 1: it matched the street address exactly
    int open, online;          // open for delivery now; taking online orders now
    int wait_min, wait_max;    // minutes, 0: not said
    int cash;                  // 1 takes cash, 0 doesn't, -1 not known
    int cash_limit, min_order; // cents, 0: none / not known
} d_store;

#define D_ITEMS 24
#define D_COUPONS 6
typedef struct { char code[M_CODE], name[M_NAME], what[200], opts[640]; int qty, cents; } d_item;   // opts: the Options object's JSON
typedef struct { d_item item[D_ITEMS]; int n; char coupon[D_COUPONS][12]; int ncoupon; } d_cart;

typedef struct {
    int status;                // Domino's own: 0 fine, 1 fine with notes, -1 refused
    char codes[240];           // its status codes, comma separated
    char text[200];            // what's wrong, as a sentence for the phone ("" when nothing is)
    char order_id[64], wait[24];
    int food, fee, tax, savings, total;   // cents
    char lines[900];           // what was priced: a product a line, "~n~" between
} d_quote;

typedef struct { char status[40], desc[200], driver[40], manager[40], wait[24], store[12], order_id[48]; } d_track;

// tests: other hosts (plain TCP on 127.0.0.1)
void dom_hosts(const char *order_host, int order_port, int order_tls, const char *track_host, int track_port, int track_tls);

int dom_find_store(const d_customer *c, d_store *out, char *why, size_t wn);
int dom_menu(const char *store_id, menu **out, char *why, size_t wn);
int dom_price(const d_customer *c, const char *store_id, const d_cart *cart, d_quote *out, char *why, size_t wn);
// Places the order, to be paid in cash at the door. order_id: the priced quote's. DOM_OK with out->status >= 0: placed.
int dom_place(const d_customer *c, const char *store_id, const d_cart *cart, const char *order_id, d_quote *out, char *why, size_t wn);
int dom_track(const char *phone, d_track *out, char *why, size_t wn);

// ---- the pieces, for the tests
size_t dom_order_json(char *out, size_t cap, const d_customer *c, const char *store_id, const d_cart *cart, const char *order_id, int placing);
size_t dom_options_json(const m_opt *o, int n, char *out, size_t cap);   // {"X":{"1/1":"1"},"C":{"1/1":"0"}}
int dom_parse_locator(const char *json, size_t n, d_store *out);
void dom_parse_profile(const char *json, size_t n, d_store *out);
int dom_parse_quote(const char *json, size_t n, d_quote *out);
int dom_parse_track_list(const char *json, size_t n, char *path, size_t cap);
int dom_parse_track(const char *json, size_t n, d_track *out);
const char *dom_status_text(const char *status);   // a tracker status as a phrase ("In the oven")
