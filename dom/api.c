// api.c - Domino's ordering endpoints (see api.h). Requests go out under the app's own client name.
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "net.h"
#include "json.h"
#include "api.h"

static struct { char host[64]; int port, tls; } g_order = {"order.dominos.com", 443, 1}, g_track = {"tracker.dominos.com", 443, 1};
void dom_hosts(const char *oh, int op, int ot, const char *th, int tp, int tt) {
    snprintf(g_order.host, sizeof g_order.host, "%s", oh); g_order.port = op; g_order.tls = ot;
    snprintf(g_track.host, sizeof g_track.host, "%s", th); g_track.port = tp; g_track.tls = tt;
}

// ---- a bounded text builder
typedef struct { char *p; size_t cap, n; } sb;
static void sb_put(sb *s, const char *t, size_t k) {
    if (s->n + k < s->cap) memcpy(s->p + s->n, t, k);
    s->n += k;
    if (s->cap) s->p[s->n < s->cap ? s->n : s->cap - 1] = 0;
}
static void sb_str(sb *s, const char *t) { sb_put(s, t, strlen(t)); }
static void sb_fmt(sb *s, const char *f, ...) {
    char b[512]; va_list a; va_start(a, f); int k = vsnprintf(b, sizeof b, f, a); va_end(a);
    if (k > 0) sb_put(s, b, (size_t)k < sizeof b ? (size_t)k : sizeof b - 1);
}
static void sb_json(sb *s, const char *t) {   // t as a JSON string, quotes included
    sb_put(s, "\"", 1);
    for (const unsigned char *p = (const unsigned char *)t; *p; p++) {
        if (*p == '"' || *p == '\\') { char e[2] = {'\\', (char)*p}; sb_put(s, e, 2); }
        else if (*p < 0x20) sb_fmt(s, "\\u%04x", *p);
        else sb_put(s, (const char *)p, 1);
    }
    sb_put(s, "\"", 1);
}
static void sb_url(sb *s, const char *t) {    // t percent-encoded for a query
    for (const unsigned char *p = (const unsigned char *)t; *p; p++) {
        if (isalnum(*p) || *p == '-' || *p == '_' || *p == '.') sb_put(s, (const char *)p, 1);
        else sb_fmt(s, "%%%02X", *p);
    }
}

// ---- the order
static const char *qty_text(int q10) { return q10 <= 0 ? "0" : q10 <= 5 ? "0.5" : q10 <= 10 ? "1" : q10 <= 15 ? "1.5" : "2"; }
size_t dom_options_json(const m_opt *o, int n, char *out, size_t cap) {
    sb s = {out, cap, 0}; sb_str(&s, "{");
    for (int i = 0; i < n; i++) { if (i) sb_str(&s, ","); sb_json(&s, o[i].code); sb_fmt(&s, ":{\"1/1\":\"%s\"}", qty_text(o[i].q10)); }
    sb_str(&s, "}");
    return s.n;
}

size_t dom_order_json(char *out, size_t cap, const d_customer *c, const char *store_id, const d_cart *cart, const char *order_id, int placing) {
    sb s = {out, cap, 0};
    sb_str(&s, "{\"Order\":{\"Address\":{\"Street\":"); sb_json(&s, c->street);
    sb_str(&s, ",\"City\":"); sb_json(&s, c->city);
    sb_str(&s, ",\"Region\":"); sb_json(&s, c->region);
    sb_str(&s, ",\"PostalCode\":"); sb_json(&s, c->zip);
    if (c->unit[0]) { sb_str(&s, ",\"Type\":\"Apartment\",\"UnitType\":\"APT\",\"UnitNumber\":"); sb_json(&s, c->unit); }
    else sb_str(&s, ",\"Type\":\"House\"");
    if (placing && c->note[0]) { sb_str(&s, ",\"DeliveryInstructions\":"); sb_json(&s, c->note); }
    sb_str(&s, "},\"Coupons\":[");
    for (int i = 0; i < cart->ncoupon; i++) { if (i) sb_str(&s, ","); sb_str(&s, "{\"Code\":"); sb_json(&s, cart->coupon[i]); sb_fmt(&s, ",\"Qty\":1,\"ID\":%d}", i + 1); }
    sb_str(&s, "],\"CustomerID\":\"\",\"Email\":"); sb_json(&s, placing ? c->email : "");
    sb_str(&s, ",\"Extension\":\"\",\"FirstName\":"); sb_json(&s, placing ? c->first : "");
    sb_str(&s, ",\"LastName\":"); sb_json(&s, placing ? c->last : "");
    sb_str(&s, ",\"LanguageCode\":\"en\",\"OrderChannel\":\"OLO\",\"OrderID\":"); sb_json(&s, order_id ? order_id : "");
    sb_str(&s, ",\"OrderMethod\":\"Web\",\"OrderTaker\":null,\"Payments\":[");
    if (placing) sb_str(&s, "{\"Type\":\"Cash\"}");
    sb_str(&s, "],\"Phone\":"); sb_json(&s, placing ? c->phone : "");
    sb_str(&s, ",\"Products\":[");
    for (int i = 0; i < cart->n; i++) {
        const d_item *it = &cart->item[i];
        if (i) sb_str(&s, ",");
        sb_str(&s, "{\"Code\":"); sb_json(&s, it->code);
        sb_fmt(&s, ",\"Qty\":%d,\"ID\":%d,\"isNew\":true,\"Options\":%s}", it->qty, i + 1, it->opts[0] ? it->opts : "{}");
    }
    sb_str(&s, "],\"ServiceMethod\":\"Delivery\",\"SourceOrganizationURI\":\"order.dominos.com\",\"StoreID\":"); sb_json(&s, store_id);
    sb_str(&s, ",\"Tags\":{},\"Version\":\"1.0\",\"NoCombine\":true,\"Partners\":{},\"HotspotsLite\":false,\"OrderInfoCollection\":[]}}");
    return s.n;
}

// ---- answers
static int keyis(const char *k, const char *name) { return !strcasecmp(k, name); }

int dom_parse_locator(const char *json, size_t n, d_store *out) {
    memset(out, 0, sizeof *out); out->cash = -1;
    js j; js_init(&j, json, n);
    char k[48], f[48], g[32], gran[24] = "", street[96] = "", city[64] = "", region[8] = "", zip[16] = "";
    int found = 0;
    if (js_obj(&j)) while (js_key(&j, k, sizeof k)) {
        if (!strcmp(k, "Granularity")) js_str(&j, gran, sizeof gran);
        else if (!strcmp(k, "Address")) {
            if (js_obj(&j)) while (js_key(&j, f, sizeof f)) {
                if (!strcmp(f, "Street")) js_str(&j, street, sizeof street);
                else if (!strcmp(f, "City")) js_str(&j, city, sizeof city);
                else if (!strcmp(f, "Region")) js_str(&j, region, sizeof region);
                else if (!strcmp(f, "PostalCode")) js_str(&j, zip, sizeof zip);
                else js_skip(&j);
            }
        }
        else if (!strcmp(k, "Stores")) {
            if (js_arr(&j)) while (js_elem(&j)) {
                d_store s; memset(&s, 0, sizeof s); s.cash = -1;
                int delivers = 0, is_open = 0, svc_open = 1, allow = 1;
                if (js_obj(&j)) while (js_key(&j, f, sizeof f)) {
                    if (!strcmp(f, "StoreID")) { if (js_type(&j) == '"') js_str(&j, s.id, sizeof s.id); else snprintf(s.id, sizeof s.id, "%lld", (long long)js_int(&j)); }
                    else if (!strcmp(f, "IsDeliveryStore")) delivers = js_bool(&j);
                    else if (!strcmp(f, "Phone")) js_str(&j, s.phone, sizeof s.phone);
                    else if (!strcmp(f, "AddressDescription")) js_str(&j, s.addr, sizeof s.addr);
                    else if (!strcmp(f, "IsOpen")) is_open = js_bool(&j);
                    else if (!strcmp(f, "IsOnlineNow")) s.online = js_bool(&j);
                    else if (!strcmp(f, "AllowDeliveryOrders")) allow = js_bool(&j);
                    else if (!strcmp(f, "ServiceIsOpen")) {
                        if (js_obj(&j)) while (js_key(&j, g, sizeof g)) { if (!strcmp(g, "Delivery")) svc_open = js_bool(&j); else js_skip(&j); }
                    }
                    else if (!strcmp(f, "ServiceMethodEstimatedWaitMinutes")) {
                        if (js_obj(&j)) while (js_key(&j, g, sizeof g)) {
                            if (strcmp(g, "Delivery")) { js_skip(&j); continue; }
                            char h[16];
                            if (js_obj(&j)) while (js_key(&j, h, sizeof h)) {
                                if (!strcmp(h, "Min")) s.wait_min = (int)js_int(&j); else if (!strcmp(h, "Max")) s.wait_max = (int)js_int(&j); else js_skip(&j);
                            }
                        }
                    }
                    else js_skip(&j);
                }
                if (delivers && !found && s.id[0]) { s.open = is_open && svc_open && allow; *out = s; found = 1; }
            }
        }
        else js_skip(&j);
    }
    if (j.err) return DOM_EPARSE;
    if (!found) return DOM_ENONE;
    // the store's address: its street and town lines, without the notes stores add after them
    char a[sizeof out->addr]; size_t w = 0; int lines = 0;
    for (const char *p = out->addr; *p && w + 3 < sizeof a; p++) {
        if (*p == '\n') { if (++lines == 2) break; a[w++] = ','; a[w++] = ' '; }
        else a[w++] = *p;
    }
    a[w] = 0; memcpy(out->addr, a, w + 1);
    menu_clean(out->addr);
    out->exact = !strcmp(gran, "Exact");
    snprintf(out->to, sizeof out->to, "%s, %s, %s %s", street, city, region, zip); menu_clean(out->to);
    return DOM_OK;
}

void dom_parse_profile(const char *json, size_t n, d_store *out) {
    js j; js_init(&j, json, n);
    char k[48], s[24];
    if (js_obj(&j)) while (js_key(&j, k, sizeof k)) {
        if (!strcmp(k, "AcceptablePaymentTypes")) {
            out->cash = 0;
            if (js_arr(&j)) while (js_elem(&j)) { js_str(&j, s, sizeof s); if (!strcmp(s, "Cash")) out->cash = 1; }
        }
        else if (!strcmp(k, "CashLimit")) out->cash_limit = (int)(js_num(&j) * 100 + 0.5);
        else if (!strcmp(k, "MinimumDeliveryOrderAmount")) out->min_order = (int)(js_num(&j) * 100 + 0.5);
        else js_skip(&j);
    }
}

static void add_code(d_quote *q, const char *code) {
    if (!code[0] || !strcmp(code, "AutoAddedOrderId") || !strcmp(code, "Warning") || !strcmp(code, "Failure") || !strcmp(code, "Success")) return;
    size_t l = strlen(q->codes), c = strlen(code);
    const char *at = strstr(q->codes, code);
    if (at && (at == q->codes || at[-1] == ',') && (at[c] == 0 || at[c] == ',')) return;
    if (l + c + 2 < sizeof q->codes) { if (l) q->codes[l++] = ','; memcpy(q->codes + l, code, c + 1); }
}
// a StatusItems array: its codes; a store's own message (PulseText) becomes the text when there is none yet
static void status_items(js *j, d_quote *q) {
    char f[32], code[64], said[160];
    if (js_arr(j)) while (js_elem(j)) {
        code[0] = said[0] = 0;
        if (js_obj(j)) while (js_key(j, f, sizeof f)) {
            if (!strcmp(f, "Code")) js_str(j, code, sizeof code);
            else if (!strcmp(f, "PulseText") || !strcmp(f, "Message")) js_str(j, said, sizeof said);
            else js_skip(j);
        }
        add_code(q, code);
        if (said[0] && !q->text[0]) { snprintf(q->text, sizeof q->text, "%s", said); menu_clean(q->text); }
    }
}
static int has(const char *codes, const char *part) {   // part anywhere in the codes, any case
    size_t n = strlen(part);
    for (const char *p = codes; *p; p++) if (!strncasecmp(p, part, n)) return 1;
    return 0;
}
static void quote_text(d_quote *q) {
    static const struct { const char *part, *text; } T[] = {
        {"captcha", "Domino's asked for a human check, which this app won't get around. Order on dominos.com instead."},
        {"ServiceMethodNotAllowed", "That store doesn't deliver to this address."},
        {"StoreClosed", "The store is closed right now."},
        {"InvalidCoupon", "A deal in the cart isn't valid for this order. Remove it and try again."},
        {"UnfulfilledCoupon", "A deal in the cart is missing the items it needs."},
        {"CouponExclusivity", "Those deals can't be used together."},
        {"BelowMinimumDelivery", "The order is under the store's delivery minimum."},
        {"MinimumOrder", "The order is under the store's minimum."},
        {"MissingCustomerName", "Your name is missing."},
        {"MissingPhone", "Your phone number is missing."},
        {"InvalidPhone", "Domino's didn't accept the phone number."},
        {"MissingEmail", "Your e-mail address is missing."},
        {"InvalidEmail", "Domino's didn't accept the e-mail address."},
        {"AddressNot", "Domino's couldn't use the delivery address."},
        {"InvalidAddress", "Domino's couldn't use the delivery address."},
        {"InvalidProduct", "An item in the cart isn't sold by this store any more."},
        {"PaymentNotAllowed", "This store doesn't take cash for this order."},
        {"CashLimit", "The order is over the store's cash limit."},
        {"PosOrderIncomplete", "The store's system didn't take the order. Call the store."},
    };
    if (has(q->codes, "captcha")) { q->text[0] = 0; }   // (never the store's own words for this one)
    if (q->text[0]) return;
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) if (has(q->codes, T[i].part)) { snprintf(q->text, sizeof q->text, "%s", T[i].text); return; }
    if (q->status < 0) snprintf(q->text, sizeof q->text, "Domino's refused the order (%.120s).", q->codes[0] ? q->codes : "no reason given");
}

int dom_parse_quote(const char *json, size_t n, d_quote *q) {
    memset(q, 0, sizeof *q);
    js j; js_init(&j, json, n);
    char k[48], f[48], g[32];
    int seen = 0; sb lines = {q->lines, sizeof q->lines, 0};
    if (js_obj(&j)) while (js_key(&j, k, sizeof k)) {
        if (!strcmp(k, "Status")) { q->status = (int)js_int(&j); seen = 1; }
        else if (!strcmp(k, "StatusItems")) status_items(&j, q);
        else if (!strcmp(k, "Order")) {
            if (js_obj(&j)) while (js_key(&j, f, sizeof f)) {
                if (!strcmp(f, "StatusItems")) status_items(&j, q);
                else if (!strcmp(f, "OrderID")) js_str(&j, q->order_id, sizeof q->order_id);
                else if (!strcmp(f, "EstimatedWaitMinutes")) js_str(&j, q->wait, sizeof q->wait);
                else if (!strcmp(f, "Amounts")) {
                    if (js_obj(&j)) while (js_key(&j, g, sizeof g)) { if (!strcmp(g, "Customer")) q->total = (int)(js_num(&j) * 100 + 0.5); else js_skip(&j); }
                }
                else if (!strcmp(f, "AmountsBreakdown")) {
                    if (js_obj(&j)) while (js_key(&j, g, sizeof g)) {
                        if (!strcmp(g, "FoodAndBeverage")) q->food = (int)(js_num(&j) * 100 + 0.5);
                        else if (!strcmp(g, "DeliveryFee")) q->fee = (int)(js_num(&j) * 100 + 0.5);
                        else if (!strcmp(g, "Tax")) q->tax = (int)(js_num(&j) * 100 + 0.5);
                        else if (!strcmp(g, "Savings")) q->savings = (int)(js_num(&j) * 100 + 0.5);
                        else js_skip(&j);
                    }
                }
                else if (!strcmp(f, "Products")) {
                    if (js_arr(&j)) while (js_elem(&j)) {
                        char name[M_NAME] = "", what[200] = ""; int qty = 1, amount = -1;
                        if (js_obj(&j)) while (js_key(&j, g, sizeof g)) {
                            if (!strcmp(g, "Name")) js_str(&j, name, sizeof name);
                            else if (!strcmp(g, "Qty")) qty = (int)js_int(&j);
                            else if (!strcmp(g, "Amount")) amount = (int)(js_num(&j) * 100 + 0.5);
                            else if (!strcmp(g, "StatusItems")) status_items(&j, q);
                            else if (!strcmp(g, "descriptions")) {
                                char h[24];
                                if (js_arr(&j)) while (js_elem(&j)) {
                                    if (js_obj(&j)) while (js_key(&j, h, sizeof h)) { if (!strcmp(h, "value") && !what[0]) js_str(&j, what, sizeof what); else js_skip(&j); }
                                }
                            }
                            else js_skip(&j);
                        }
                        menu_clean(name); menu_clean(what);
                        if (!name[0]) continue;
                        if (lines.n) sb_str(&lines, "~n~");
                        if (amount >= 0) sb_fmt(&lines, "%d x %s  $%d.%02d", qty, name, amount / 100, amount % 100); else sb_fmt(&lines, "%d x %s", qty, name);
                        if (what[0]) sb_fmt(&lines, "~n~   %s", what);
                    }
                }
                else if (!strcmp(f, "Coupons")) {
                    if (js_arr(&j)) while (js_elem(&j)) {
                        if (js_obj(&j)) while (js_key(&j, g, sizeof g)) { if (!strcmp(g, "StatusItems")) status_items(&j, q); else js_skip(&j); }
                    }
                }
                else js_skip(&j);
            }
        }
        else js_skip(&j);
    }
    if (j.err || !seen) return DOM_EPARSE;
    quote_text(q);
    return has(q->codes, "captcha") ? DOM_ECHECK : DOM_OK;
}

int dom_parse_track_list(const char *json, size_t n, char *path, size_t cap) {
    js j; js_init(&j, json, n);
    char k[48], f[32]; path[0] = 0;
    if (js_arr(&j)) while (js_elem(&j)) {
        if (js_obj(&j)) while (js_key(&j, k, sizeof k)) {
            if (keyis(k, "Actions")) {
                if (js_obj(&j)) while (js_key(&j, f, sizeof f)) { if (keyis(f, "Track") && !path[0]) js_str(&j, path, cap); else js_skip(&j); }
            }
            else js_skip(&j);
        }
    }
    if (j.err) return DOM_EPARSE;
    return path[0] ? DOM_OK : DOM_ENONE;
}

int dom_parse_track(const char *json, size_t n, d_track *t) {
    memset(t, 0, sizeof *t);
    js j; js_init(&j, json, n);
    char k[48];
    if (js_obj(&j)) while (js_key(&j, k, sizeof k)) {
        if (keyis(k, "OrderStatus")) js_str(&j, t->status, sizeof t->status);
        else if (keyis(k, "OrderDescription")) js_str(&j, t->desc, sizeof t->desc);
        else if (keyis(k, "DriverName")) js_str(&j, t->driver, sizeof t->driver);
        else if (keyis(k, "ManagerName")) js_str(&j, t->manager, sizeof t->manager);
        else if (keyis(k, "EstimatedWaitMinutes")) js_str(&j, t->wait, sizeof t->wait);
        else if (keyis(k, "StoreID")) js_str(&j, t->store, sizeof t->store);
        else if (keyis(k, "OrderID")) js_str(&j, t->order_id, sizeof t->order_id);
        else js_skip(&j);
    }
    if (j.err || !t->status[0]) return DOM_EPARSE;
    menu_clean(t->status); menu_clean(t->desc); menu_clean(t->driver); menu_clean(t->manager);
    return DOM_OK;
}

const char *dom_status_text(const char *st) {
    if (has(st, "complete")) return "Delivered";
    if (has(st, "routing")) return "Quality check";   // (before "out": the word holds it)
    if (has(st, "oven")) return "In the oven";
    if (has(st, "make")) return "Being made";
    if (has(st, "out")) return "Out for delivery";
    if (has(st, "future")) return "Scheduled";
    if (has(st, "void") || has(st, "bad") || has(st, "abandon")) return "Cancelled";
    return st;
}

// ---- requests
#define HDRS "User-Agent: " DOM_AGENT "\r\nReferer: https://order.dominos.com/en/pages/order/\r\n"
static int call(int tracker, const char *method, const char *path, const char *body, http_resp *r, size_t max, char *why, size_t wn) {
    http_client *h = tracker ? http_new(g_track.host, g_track.port, g_track.tls) : http_new(g_order.host, g_order.port, g_order.tls);
    if (!h) { snprintf(why, wn, "no memory"); return DOM_ENET; }
    const char *hd = tracker ? HDRS "DPZ-Language: en\r\nDPZ-Market: UNITED_STATES\r\n" : body ? HDRS "Content-Type: application/json\r\n" : HDRS;
    int e = http_request(h, method, path, hd, body, body ? strlen(body) : 0, r, max), out = DOM_OK;
    if (e != NET_OK) { snprintf(why, wn, "%s", http_why(h)); out = DOM_ENET; }
    else if (r->status != 200) { snprintf(why, wn, "%s %.80s: HTTP %d", method, path, r->status); http_resp_free(r); out = DOM_EHTTP; }
    http_free(h);
    return out;
}

int dom_find_store(const d_customer *c, d_store *out, char *why, size_t wn) {
    char path[640], line2[128]; sb s = {path, sizeof path, 0}; http_resp r;
    why[0] = 0;
    snprintf(line2, sizeof line2, "%s, %s %s", c->city, c->region, c->zip);
    sb_str(&s, "/power/store-locator?s="); sb_url(&s, c->street); sb_str(&s, "&c="); sb_url(&s, line2); sb_str(&s, "&type=Delivery");
    if (s.n >= sizeof path) { snprintf(why, wn, "the address is too long"); return DOM_EPARSE; }
    int e = call(0, "GET", path, NULL, &r, 512 * 1024, why, wn); if (e) return e;
    e = dom_parse_locator(r.body, r.len, out); http_resp_free(&r);
    if (e) { snprintf(why, wn, e == DOM_ENONE ? "no store delivers there" : "the store list couldn't be read"); return e; }
    // what the store takes (cash, its limits): without it the order can still be priced
    snprintf(path, sizeof path, "/power/store/%s/profile", out->id);
    char w2[160];
    if (call(0, "GET", path, NULL, &r, 512 * 1024, w2, sizeof w2) == DOM_OK) { dom_parse_profile(r.body, r.len, out); http_resp_free(&r); }
    return DOM_OK;
}

int dom_menu(const char *store_id, menu **out, char *why, size_t wn) {
    char path[96]; http_resp r; *out = NULL; why[0] = 0;
    snprintf(path, sizeof path, "/power/store/%s/menu?lang=en&structured=true", store_id);
    int e = call(0, "GET", path, NULL, &r, 6 * 1024 * 1024, why, wn); if (e) return e;
    *out = menu_parse(r.body, r.len); http_resp_free(&r);
    if (!*out) { snprintf(why, wn, "the menu couldn't be read"); return DOM_EPARSE; }
    return DOM_OK;
}

static int order_call(const char *path, const d_customer *c, const char *store_id, const d_cart *cart, const char *order_id, int placing,
                      d_quote *out, char *why, size_t wn) {
    size_t cap = 4096 + (size_t)cart->n * 1024; char *body = malloc(cap); http_resp r;
    why[0] = 0; memset(out, 0, sizeof *out);
    if (!body) { snprintf(why, wn, "no memory"); return DOM_ENET; }
    if (dom_order_json(body, cap, c, store_id, cart, order_id, placing) >= cap) { free(body); snprintf(why, wn, "the order is too long"); return DOM_EPARSE; }
    int e = call(0, "POST", path, body, &r, 512 * 1024, why, wn); free(body);
    if (e) return e;
    e = dom_parse_quote(r.body, r.len, out); http_resp_free(&r);
    if (e == DOM_EPARSE) snprintf(why, wn, "the answer to %s couldn't be read", path);
    else if (e == DOM_ECHECK) snprintf(why, wn, "%s: a human check was asked for", path);
    return e;
}
int dom_price(const d_customer *c, const char *store_id, const d_cart *cart, d_quote *out, char *why, size_t wn) {
    return order_call("/power/price-order", c, store_id, cart, "", 0, out, why, wn);
}
int dom_place(const d_customer *c, const char *store_id, const d_cart *cart, const char *order_id, d_quote *out, char *why, size_t wn) {
    return order_call("/power/place-order", c, store_id, cart, order_id, 1, out, why, wn);
}

int dom_track(const char *phone, d_track *out, char *why, size_t wn) {
    char path[400], track[300]; http_resp r; why[0] = 0; memset(out, 0, sizeof *out);
    sb s = {path, sizeof path, 0};
    sb_str(&s, "/tracker-presentation-service/v2/orders?phonenumber="); sb_url(&s, phone);
    int e = call(1, "GET", path, NULL, &r, 256 * 1024, why, wn); if (e) return e;
    e = dom_parse_track_list(r.body, r.len, track, sizeof track); http_resp_free(&r);
    if (e) { snprintf(why, wn, e == DOM_ENONE ? "no order for that number" : "the tracker's list couldn't be read"); return e; }
    // the list gives the order's own address, relative to the service
    if (!strncmp(track, "http", 4)) { const char *p = strstr(track, "://"); p = p ? strchr(p + 3, '/') : NULL; snprintf(path, sizeof path, "%s", p ? p : "/"); }
    else if (!strncmp(track, "/tracker-presentation-service", 29)) snprintf(path, sizeof path, "%s", track);
    else snprintf(path, sizeof path, "/tracker-presentation-service/%s", track[0] == '/' ? track + 1 : track);
    e = call(1, "GET", path, NULL, &r, 256 * 1024, why, wn); if (e) return e;
    e = dom_parse_track(r.body, r.len, out); http_resp_free(&r);
    if (e) snprintf(why, wn, "the tracker's answer couldn't be read");
    return e;
}
