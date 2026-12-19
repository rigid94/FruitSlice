// test_api.c - the Domino's calls: the order's JSON, the answers' readers (saved real answers in testdata/, the
// tracker's made up from documented fields), then every call end to end against the pretend server.
#include <stdlib.h>
#include "t.h"
#include "api.h"
#include "fake_dominos.h"

static char *slurp(const char *name, size_t *n) {
    char path[160]; snprintf(path, sizeof path, "testdata/%s", name);
    FILE *f = fopen(path, "rb"); if (!f) { *n = 0; return calloc(1, 1); }
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)l + 1); *n = fread(b, 1, (size_t)l, f); b[*n] = 0; fclose(f); return b;
}
static d_customer me(void) {
    d_customer c = {0};
    strcpy(c.first, "Pat"); strcpy(c.last, "O\"Neil"); strcpy(c.phone, "2125550100"); strcpy(c.email, "pat@example.com");
    strcpy(c.street, "350 5th Ave"); strcpy(c.city, "New York"); strcpy(c.region, "NY"); strcpy(c.zip, "10118");
    return c;
}

int main(void) {
    size_t n; char *t; char buf[8192];
    // ---- options and the order
    m_opt o[3] = {{"X", 10}, {"C", 0}, {"P", 15}};
    dom_options_json(o, 3, buf, sizeof buf);
    CHECK_STR(buf, "{\"X\":{\"1/1\":\"1\"},\"C\":{\"1/1\":\"0\"},\"P\":{\"1/1\":\"1.5\"}}");
    dom_options_json(o, 0, buf, sizeof buf); CHECK_STR(buf, "{}");
    CHECK(dom_options_json(o, 3, buf, 10) >= 10);   // too small: says so by its length

    d_customer c = me(); d_cart cart = {0};
    strcpy(cart.item[0].code, "14SCREEN"); cart.item[0].qty = 2; strcpy(cart.item[0].opts, "{\"P\":{\"1/1\":\"1\"}}");
    strcpy(cart.item[1].code, "2LCOKE"); cart.item[1].qty = 1; cart.n = 2;
    strcpy(cart.coupon[0], "2519"); cart.ncoupon = 1;
    size_t len = dom_order_json(buf, sizeof buf, &c, "3687", &cart, "", 0);
    CHECK(len < sizeof buf);
    CHECK(strstr(buf, "\"Street\":\"350 5th Ave\"") != NULL); CHECK(strstr(buf, "\"Type\":\"House\"") != NULL);
    CHECK(strstr(buf, "{\"Code\":\"14SCREEN\",\"Qty\":2,\"ID\":1,\"isNew\":true,\"Options\":{\"P\":{\"1/1\":\"1\"}}}") != NULL);
    CHECK(strstr(buf, "{\"Code\":\"2LCOKE\",\"Qty\":1,\"ID\":2,\"isNew\":true,\"Options\":{}}") != NULL);
    CHECK(strstr(buf, "\"Coupons\":[{\"Code\":\"2519\",\"Qty\":1,\"ID\":1}]") != NULL);
    CHECK(strstr(buf, "\"StoreID\":\"3687\"") != NULL); CHECK(strstr(buf, "\"ServiceMethod\":\"Delivery\"") != NULL);
    // pricing carries the address only: no name, phone, e-mail or payment
    CHECK(strstr(buf, "Pat") == NULL); CHECK(strstr(buf, "2125550100") == NULL); CHECK(strstr(buf, "example.com") == NULL);
    CHECK(strstr(buf, "\"Payments\":[]") != NULL);
    strcpy(c.unit, "4B"); strcpy(c.note, "Ring twice");
    len = dom_order_json(buf, sizeof buf, &c, "3687", &cart, "abc123", 1);
    CHECK(strstr(buf, "\"Payments\":[{\"Type\":\"Cash\"}]") != NULL); CHECK(strstr(buf, "\"FirstName\":\"Pat\"") != NULL);
    CHECK(strstr(buf, "\"LastName\":\"O\\\"Neil\"") != NULL); CHECK(strstr(buf, "\"Phone\":\"2125550100\"") != NULL);
    CHECK(strstr(buf, "\"Email\":\"pat@example.com\"") != NULL); CHECK(strstr(buf, "\"OrderID\":\"abc123\"") != NULL);
    CHECK(strstr(buf, "\"Type\":\"Apartment\",\"UnitType\":\"APT\",\"UnitNumber\":\"4B\"") != NULL);
    CHECK(strstr(buf, "\"DeliveryInstructions\":\"Ring twice\"") != NULL);
    CHECK(dom_order_json(buf, 64, &c, "3687", &cart, "", 0) >= 64);

    // ---- the store list and the store
    d_store s;
    t = slurp("locator_street.json", &n);
    CHECK_INT(dom_parse_locator(t, n, &s), DOM_OK); CHECK_STR(s.id, "3687"); CHECK_INT(s.exact, 1); CHECK_INT(s.open, 1); CHECK_INT(s.online, 1);
    CHECK_INT(s.wait_min, 14); CHECK_INT(s.wait_max, 29); CHECK_STR(s.addr, "464 3rd Avenue, New York, NY 10016"); CHECK_STR(s.phone, "212-545-0200");
    CHECK_STR(s.to, "350 5TH AVE, NEW YORK, NY 10118-0110"); CHECK_INT(s.cash, -1);
    free(t);
    t = slurp("profile.json", &n); dom_parse_profile(t, n, &s); CHECK_INT(s.cash, 1); CHECK_INT(s.cash_limit, 5000); CHECK_INT(s.min_order, 1400); free(t);
    t = slurp("locator.json", &n); CHECK_INT(dom_parse_locator(t, n, &s), DOM_ENONE); free(t);   // a ZIP alone: nobody delivers to "a ZIP"
    CHECK_INT(dom_parse_locator("{\"Stores\":[", 11, &s), DOM_EPARSE);

    // ---- prices and refusals
    d_quote q;
    t = slurp("price.json", &n);
    CHECK_INT(dom_parse_quote(t, n, &q), DOM_OK); CHECK_INT(q.status, 1); CHECK_INT(q.total, 3649); CHECK_INT(q.food, 2548); CHECK_INT(q.fee, 799);
    CHECK_INT(q.tax, 297); CHECK_STR(q.wait, "20-30"); CHECK_STR(q.text, ""); CHECK_STR(q.codes, ""); CHECK(q.order_id[0] != 0);
    CHECK_STR(q.lines, "1 x Large (14\") Hand Tossed Pizza  $21.49~n~   Pepperoni, Robust Inspired Tomato Sauce, Cheese, Garlic Crust Seasoning~n~1 x 2-Liter Coke  $3.99");
    free(t);
    t = slurp("validate.json", &n);
    CHECK_INT(dom_parse_quote(t, n, &q), DOM_OK); CHECK_INT(q.status, -1); CHECK_STR(q.codes, "ServiceMethodNotAllowed");
    CHECK_STR(q.text, "That store doesn't deliver to this address."); free(t);
    t = slurp("price_coupon.json", &n);
    CHECK_INT(dom_parse_quote(t, n, &q), DOM_OK); CHECK_INT(q.status, -1); CHECK_STR(q.codes, "InvalidCoupon,InvalidCouponsFound");
    CHECK(strstr(q.text, "deal") != NULL); free(t);
    t = slurp("captcha.json", &n);
    CHECK_INT(dom_parse_quote(t, n, &q), DOM_ECHECK); CHECK(strstr(q.text, "human check") != NULL); free(t);
    CHECK_INT(dom_parse_quote("[]", 2, &q), DOM_EPARSE);
    CHECK_INT(dom_parse_quote("{\"Status\":-1,\"Order\":{\"StatusItems\":[{\"Code\":\"SomethingNew\"}]}}", 64, &q), DOM_OK);
    CHECK_STR(q.text, "Domino's refused the order (SomethingNew).");

    // ---- the tracker
    char path[200]; d_track tr;
    t = slurp("track_list.json", &n); CHECK_INT(dom_parse_track_list(t, n, path, sizeof path), DOM_OK);
    CHECK_STR(path, "/v2/orders/stores/3687/orderkeys/368700000001/track"); free(t);
    CHECK_INT(dom_parse_track_list("[]", 2, path, sizeof path), DOM_ENONE);
    t = slurp("track_out.json", &n); CHECK_INT(dom_parse_track(t, n, &tr), DOM_OK);
    CHECK_STR(tr.status, "Out the Door"); CHECK_STR(tr.driver, "Luis"); CHECK_STR(tr.manager, "Marina"); CHECK_STR(tr.wait, "20-30"); free(t);
    CHECK_STR(dom_status_text("Makeline"), "Being made"); CHECK_STR(dom_status_text("Oven"), "In the oven");
    CHECK_STR(dom_status_text("Routing Station"), "Quality check"); CHECK_STR(dom_status_text("RoutingStation"), "Quality check");
    CHECK_STR(dom_status_text("Out the Door"), "Out for delivery"); CHECK_STR(dom_status_text("Complete"), "Delivered");
    CHECK_STR(dom_status_text("Something Else"), "Something Else");

    // ---- the calls, against the pretend server
    int port = fake_start(); CHECK(port > 0);
    dom_hosts("127.0.0.1", port, 0, "127.0.0.1", port, 0);
    char why[200]; c = me();
    CHECK_INT(dom_find_store(&c, &s, why, sizeof why), DOM_OK); CHECK_STR(s.id, "3687"); CHECK_INT(s.cash, 1);
    CHECK(strstr(fake.last_locator, "s=350%205th%20Ave&c=New%20York%2C%20NY%2010118&type=Delivery") != NULL);
    fake.no_store = 1; CHECK_INT(dom_find_store(&c, &s, why, sizeof why), DOM_ENONE); fake.no_store = 0;
    menu *m = NULL; CHECK_INT(dom_menu("3687", &m, why, sizeof why), DOM_OK); CHECK(m && m->nprod == 69); menu_free(m);
    CHECK_INT(dom_price(&c, "3687", &cart, &q, why, sizeof why), DOM_OK); CHECK_INT(q.total, 3649); CHECK_INT(fake.n_price, 1);
    CHECK(strstr(fake.last_price, "2125550100") == NULL); CHECK(strstr(fake.last_price, "\"Payments\":[]") != NULL);
    CHECK_INT(dom_place(&c, "3687", &cart, q.order_id, &q, why, sizeof why), DOM_OK); CHECK_INT(fake.n_place, 1);
    CHECK(strstr(fake.last_place, "\"Payments\":[{\"Type\":\"Cash\"}]") != NULL); CHECK(strstr(fake.last_place, "\"Phone\":\"2125550100\"") != NULL);
    fake.place_drop = 1; CHECK_INT(dom_place(&c, "3687", &cart, q.order_id, &q, why, sizeof why), DOM_ENET); CHECK_INT(fake.n_place, 2); fake.place_drop = 0;   // asked once, not again
    strcpy(fake.place_file, "captcha.json"); CHECK_INT(dom_place(&c, "3687", &cart, "", &q, why, sizeof why), DOM_ECHECK); strcpy(fake.place_file, "price.json");
    strcpy(fake.track_file, "track_oven.json");
    CHECK_INT(dom_track("2125550100", &tr, why, sizeof why), DOM_OK); CHECK_STR(tr.status, "Oven");
    CHECK(strstr(fake.last_track_headers, "DPZ-Market: UNITED_STATES") != NULL); CHECK(strstr(fake.last_track_headers, "User-Agent: FruitSlice/") != NULL);
    fake.track_none = 1; CHECK_INT(dom_track("2125550100", &tr, why, sizeof why), DOM_ENONE); fake.track_none = 0;
    dom_hosts("127.0.0.1", 1, 0, "127.0.0.1", 1, 0);   // nobody listens there
    CHECK_INT(dom_price(&c, "3687", &cart, &q, why, sizeof why), DOM_ENET); CHECK(why[0] != 0);
    T_END();
}
