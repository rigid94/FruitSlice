// test_app.c - the whole app on the SDK's desktop phone, against the pretend Domino's: typing the details, finding the
// store, the menu, building a pizza, deals, the cart, pricing, the two presses that place an order, the tracker, and
// what happens when Domino's refuses or doesn't answer. Nothing real is contacted.
#include <stdlib.h>
#include "t.h"
#include "phone_desktop.h"
#include "app_gen.h"
#include "api.h"
#include "fake_dominos.h"

static const struct desktop_screen *S;
static void settle(void) { for (int i = 0; i < 6; i++) { desktop_wait_jobs(8000); desktop_advance(50); } }
static int row_titled(const char *t) { for (int i = 0; i < S->row_count; i++) if (!strcmp(S->rows[i].title, t)) return i; return -1; }
static void press(int row) { desktop_advance(500); desktop_event(PHONE_EV_ROW(row)); desktop_advance(50); }
static void tap(int ev) { desktop_advance(500); desktop_event(ev); }   // a press on a button, a moment after the last one
static void back_to(int page) { desktop_event(PHONE_EV_PAGE(page)); desktop_advance(50); }   // what Circle does
static void type_line(int row, const char *text) {
    desktop_advance(500); desktop_event(PHONE_EV_ROW(row));
    CHECK(desktop_keyboard() != NULL);
    desktop_keyboard_finish(PHONE_TEXT_OK, text);
}
#define HAS(text, part) CHECK(strstr((text), (part)) != NULL)

int main(void) {
    int port = fake_start(); CHECK(port > 0);
    dom_hosts("127.0.0.1", port, 0, "127.0.0.1", port, 0);
    desktop_start();
    desktop_caps(PH_CAP_EXT | PH_CAP_SHOWN | PH_CAP_ROWS | PH_CAP_TOAST);
    desktop_phone(1, 1, 1);
    S = desktop_screen();
    CHECK_STR(S->texts[4], "8 to fill in"); CHECK_STR(S->texts[6], "Empty");
    HAS(S->texts[0], "Start with Your details");

    // nothing typed yet: nothing is asked of Domino's
    tap(EV_FS_MENU); settle();
    CHECK_INT(fake.n_locator, 0); CHECK_INT(S->page, 0); HAS(S->texts[0], "Fill in the address");
    tap(EV_FS_PLACE); settle(); CHECK_INT(fake.n_place, 0);

    // ---- Your details
    tap(EV_FS_DETAILS); desktop_advance(50);
    CHECK_INT(S->page, 1); CHECK_INT(S->row_count, 10);
    // the console can send one press to two controls (the one selected on the page before as well): the list's
    // first row arriving with the press on "Your details" opens nothing
    desktop_event(PHONE_EV_ROW(0)); CHECK(desktop_keyboard() == NULL);
    CHECK_STR(S->rows[0].title, "First name"); CHECK_STR(S->rows[0].subtitle, "Needed"); CHECK_STR(S->rows[5].subtitle, "Optional");
    type_line(0, "Pat"); type_line(1, " Jones "); type_line(2, "+1 (212) 555-0100"); type_line(3, "pat@example.com");
    type_line(4, "350 5th Ave"); type_line(6, "New York"); type_line(7, "ny"); type_line(8, "10118");
    CHECK_STR(S->rows[1].subtitle, "Jones"); CHECK_STR(S->rows[2].subtitle, "2125550100"); CHECK_STR(S->rows[7].subtitle, "NY");
    CHECK_STR(S->texts[4], "Ready");
    desktop_event(PHONE_EV_ROW(0)); desktop_keyboard_finish(PHONE_TEXT_CANCELLED, NULL); CHECK_STR(S->rows[0].subtitle, "Pat");   // backing out keeps it
    // and Home's button arriving with a press on a row changes nothing: the row is the one pressed
    desktop_advance(500); desktop_event(EV_FS_DETAILS); desktop_event(PHONE_EV_ROW(5));
    CHECK(desktop_keyboard() != NULL); desktop_keyboard_finish(PHONE_TEXT_CANCELLED, NULL);
    desktop_advance(500); desktop_event(PHONE_EV_ROW(5)); desktop_event(EV_FS_DETAILS);
    CHECK(desktop_keyboard() != NULL); desktop_keyboard_finish(PHONE_TEXT_CANCELLED, NULL);
    back_to(0);

    // ---- Menu: the store first, then its menu, then the page
    tap(EV_FS_MENU); HAS(S->texts[0], "Looking for your store");
    settle();
    CHECK_INT(fake.n_locator, 1); CHECK_INT(fake.n_menu, 1); CHECK_INT(S->page, 2);
    CHECK_STR(S->texts[5], "14-29 min");
    CHECK_STR(S->rows[0].title, "Deals"); CHECK_STR(S->rows[0].subtitle, "22 coupons for delivery");
    int spec = row_titled("Specialty Pizzas"), own = row_titled("Build Your Pizza"); CHECK(spec > 0); CHECK(own > 0);
    press(spec); CHECK_INT(S->page, 3); CHECK_INT(S->row_count, 12); CHECK_STR(S->rows[0].title, "Sweet Heat Smokehouse");
    back_to(2);
    press(own); CHECK_INT(S->page, 3); CHECK_INT(S->row_count, 1); CHECK_STR(S->rows[0].title, "Pizza");
    press(0); CHECK_INT(S->page, 4); CHECK_INT(S->row_count, 10); HAS(S->rows[0].subtitle, "$");
    int large = row_titled("Large (14\") Hand Tossed Pizza"); CHECK(large >= 0);
    press(large); CHECK_INT(S->page, 5);
    CHECK_STR(S->rows[0].title, "Add to cart"); HAS(S->rows[0].subtitle, "Large (14\") Hand Tossed Pizza, from $16.99");
    CHECK_INT(S->row_count, 30);
    int cheese = row_titled("Cheese"), pep = row_titled("Pepperoni"), bbq = row_titled("Honey BBQ Sauce"), tom = row_titled("Robust Inspired Tomato Sauce");
    CHECK(cheese > 0 && pep > 0 && bbq > 0 && tom > 0);
    CHECK_STR(S->rows[cheese].subtitle, "Normal (comes with it)"); CHECK_STR(S->rows[pep].subtitle, "None"); CHECK_STR(S->rows[tom].subtitle, "Normal (comes with it)");
    press(pep); CHECK_STR(S->rows[pep].subtitle, "Normal"); press(pep); CHECK_STR(S->rows[pep].subtitle, "Extra");
    press(cheese); press(cheese); press(cheese); CHECK_STR(S->rows[cheese].subtitle, "None");   // extra, light, none
    press(bbq); CHECK_STR(S->rows[bbq].subtitle, "Normal"); CHECK_STR(S->rows[tom].subtitle, "None");   // one sauce at a time
    press(0);
    CHECK_INT(S->page, 3); CHECK_STR(S->texts[6], "1 item"); HAS(S->texts[0], "is in the cart");

    // a drink: no toppings, so choosing the size adds it
    back_to(2); CHECK_STR(S->rows[0].title, "Deals");
    int drinks = row_titled("Drinks"); CHECK(drinks > 0);
    press(drinks); CHECK_INT(S->row_count, 6); press(0); CHECK_INT(S->page, 4); CHECK_INT(S->row_count, 2);
    press(1); CHECK_INT(S->page, 3); CHECK_STR(S->texts[6], "2 items");
    back_to(2); press(drinks); press(0); press(1); CHECK_STR(S->texts[6], "3 items");   // the same again: one line, two of them

    // deals go in and out with Cross
    back_to(2); press(0); CHECK_INT(S->page, 3); CHECK_INT(S->row_count, 22);
    press(0); HAS(S->rows[0].subtitle, "in the cart"); HAS(S->texts[0], "In the cart:");
    press(0); CHECK(strstr(S->rows[0].subtitle, "in the cart") == NULL);

    // ---- Cart
    back_to(2); back_to(0);
    tap(EV_FS_CART); desktop_advance(50);
    CHECK_INT(S->page, 6); CHECK_INT(S->row_count, 4);
    CHECK_STR(S->rows[0].title, "Checkout"); HAS(S->rows[0].subtitle, "3 items");
    HAS(S->rows[1].title, "1 x "); HAS(S->rows[1].subtitle, "Extra Pepperoni"); HAS(S->rows[1].subtitle, "No Cheese"); HAS(S->rows[1].subtitle, "No Robust Inspired Tomato Sauce, Honey BBQ Sauce");
    HAS(S->rows[2].title, "2 x "); CHECK_STR(S->rows[3].title, "Empty the cart");
    press(2); HAS(S->rows[2].title, "1 x "); CHECK_STR(S->texts[6], "2 items");   // Cross takes one out

    // ---- Checkout: priced on the way in; the address goes, the person doesn't
    press(0); CHECK_INT(S->page, 7); settle();
    CHECK_INT(fake.n_price, 1);
    HAS(fake.last_price, "\"P\":{\"1/1\":\"1.5\"}"); HAS(fake.last_price, "\"C\":{\"1/1\":\"0\"}"); HAS(fake.last_price, "\"Bq\":{\"1/1\":\"1\"}"); HAS(fake.last_price, "\"X\":{\"1/1\":\"0\"}"); HAS(fake.last_price, "\"Code\":\"14SCREEN\"");
    HAS(fake.last_price, "350 5th Ave");
    CHECK(strstr(fake.last_price, "2125550100") == NULL); CHECK(strstr(fake.last_price, "example.com") == NULL); CHECK(strstr(fake.last_price, "Jones") == NULL);
    HAS(S->texts[1], "Hand Tossed Pizza"); HAS(S->texts[2], "Total $36.49, in cash to the driver"); HAS(S->texts[2], "Delivery fee $7.99"); HAS(S->texts[2], "About 20-30 minutes");

    // ---- presses meant for another page don't count here, and "Place order" doesn't count anywhere else
    press(0); tap(EV_FS_CART); settle(); CHECK_INT(S->page, 7); CHECK_INT(fake.n_price, 1);
    back_to(6);
    desktop_advance(500); desktop_event(EV_FS_PLACE); desktop_event(PHONE_EV_ROW(0)); settle();   // Checkout's row, with Place order riding along
    CHECK_INT(S->page, 7); CHECK_INT(fake.n_price, 1);   // (an unchanged cart keeps its price)
    desktop_advance(1100); tap(EV_FS_PLACE); settle();
    CHECK_INT(fake.n_place, 0); HAS(S->texts[0], "Press Place order again");   // that was the first press, not the second
    back_to(6);
    desktop_advance(500); desktop_event(PHONE_EV_ROW(0)); desktop_event(EV_FS_PLACE); settle();   // the other way round
    CHECK_INT(S->page, 7); CHECK_INT(fake.n_price, 1);
    desktop_advance(1100); tap(EV_FS_PLACE); settle();
    CHECK_INT(fake.n_place, 0); HAS(S->texts[0], "Press Place order again");
    back_to(6); tap(EV_FS_PLACE); desktop_advance(1100); tap(EV_FS_PLACE); settle(); CHECK_INT(fake.n_place, 0);   // not from the cart
    press(0); settle(); CHECK_INT(S->page, 7); HAS(S->texts[2], "Total $36.49");

    // ---- placing takes two presses, a moment apart
    tap(EV_FS_PLACE); settle();
    CHECK_INT(fake.n_place, 0); HAS(S->texts[0], "Press Place order again"); HAS(S->texts[0], "$36.49");
    tap(EV_FS_PLACE); settle(); CHECK_INT(fake.n_place, 0);   // too soon after the first: not a yes
    desktop_advance(1000);
    tap(EV_FS_PLACE); HAS(S->texts[0], "Sending the order");
    settle();
    CHECK_INT(fake.n_place, 1);
    HAS(fake.last_place, "\"Payments\":[{\"Type\":\"Cash\"}]"); HAS(fake.last_place, "\"Phone\":\"2125550100\""); HAS(fake.last_place, "\"FirstName\":\"Pat\"");
    HAS(fake.last_place, "\"LastName\":\"Jones\""); HAS(fake.last_place, "\"Email\":\"pat@example.com\"");
    CHECK_INT(S->page, 8); CHECK_STR(S->texts[8], "Order placed"); HAS(S->texts[9], "$36.49 in cash"); CHECK_STR(S->texts[6], "Empty");
    tap(EV_FS_PLACE); desktop_advance(1100); tap(EV_FS_PLACE); settle(); CHECK_INT(fake.n_place, 1);   // nothing left to order

    // ---- the tracker follows the order by itself
    strcpy(fake.track_file, "track_oven.json");
    desktop_advance(21000); settle();
    CHECK_INT(fake.n_track, 1); CHECK_STR(S->texts[8], "In the oven"); CHECK_STR(S->texts[7], "In the oven"); HAS(S->texts[9], "Looked after by Marina");
    strcpy(fake.track_file, "track_out.json");
    desktop_advance(31000); settle();
    CHECK_STR(S->texts[8], "Out for delivery"); HAS(S->texts[9], "Driver: Luis");
    strcpy(fake.track_file, "track_done.json");
    desktop_advance(31000); settle();
    CHECK_STR(S->texts[8], "Delivered"); CHECK_STR(S->texts[7], " ");
    int polls = fake.n_track;
    desktop_advance(60000); settle(); desktop_advance(60000); settle();
    CHECK_INT(fake.n_track, polls);   // delivered: it stops asking
    tap(EV_FS_TRACKNOW); settle(); CHECK_INT(fake.n_track, polls + 1);

    // ---- Domino's refuses the price: no order can go out
    back_to(0); tap(EV_FS_MENU); desktop_advance(50); CHECK_INT(S->page, 2); CHECK_INT(fake.n_menu, 1);   // the menu is kept
    press(drinks); press(0); press(0); CHECK_STR(S->texts[6], "1 item");
    back_to(2); back_to(0);
    strcpy(fake.price_file, "validate.json");
    tap(EV_FS_CART); desktop_advance(50); press(0); settle();
    CHECK_INT(S->page, 7); HAS(S->texts[0], "doesn't deliver to this address");
    tap(EV_FS_PLACE); desktop_advance(1100); tap(EV_FS_PLACE); settle();
    CHECK_INT(fake.n_place, 1);
    // priced again, then no answer to the order: said plainly, the cart kept, and not sent a second time
    strcpy(fake.price_file, "price.json");
    tap(EV_FS_PRICE); settle(); HAS(S->texts[2], "Total $36.49");
    fake.place_drop = 1;
    tap(EV_FS_PLACE); desktop_advance(1100); tap(EV_FS_PLACE); settle();
    CHECK_INT(fake.n_place, 2); HAS(S->texts[0], "may or may not have gone through"); HAS(S->texts[0], "212-545-0200"); CHECK_STR(S->texts[6], "1 item");
    fake.place_drop = 0;
    // a human check: the app stops and says where to order instead
    strcpy(fake.place_file, "captcha.json");
    desktop_advance(5000); tap(EV_FS_PLACE); desktop_advance(1100); tap(EV_FS_PLACE); settle();
    CHECK_INT(fake.n_place, 3); HAS(S->texts[0], "human check"); CHECK_STR(S->texts[6], "1 item");

    // ---- another address: the store is asked for again
    back_to(6); back_to(0);
    tap(EV_FS_DETAILS); desktop_advance(50);
    type_line(8, "10001"); CHECK_STR(S->texts[5], " ");
    back_to(0); fake.no_store = 1;
    tap(EV_FS_STORE); settle();
    CHECK_INT(fake.n_locator, 2); HAS(S->texts[0], "No Domino's delivers to that address");

    desktop_stop();
    T_END();
}
