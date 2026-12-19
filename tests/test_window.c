// test_window.c - a list longer than the phone's rows: the app built with 12 rows (-DL_ROWS=12), a pizza's 30 lines.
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
static void type_line(int row, const char *text) { desktop_advance(500); desktop_event(PHONE_EV_ROW(row)); desktop_keyboard_finish(PHONE_TEXT_OK, text); }

int main(void) {
    int port = fake_start(); CHECK(port > 0);
    dom_hosts("127.0.0.1", port, 0, "127.0.0.1", port, 0);
    desktop_start(); desktop_caps(PH_CAP_EXT | PH_CAP_SHOWN | PH_CAP_ROWS | PH_CAP_TOAST); desktop_phone(1, 1, 1);
    S = desktop_screen();
    tap(EV_FS_DETAILS); desktop_advance(50);
    CHECK_INT(S->row_count, 10);   // ten lines fit twelve rows: no paging
    type_line(4, "350 5th Ave"); type_line(6, "New York"); type_line(7, "NY"); type_line(8, "10118");
    desktop_event(PHONE_EV_PAGE(0)); tap(EV_FS_MENU); settle();
    CHECK_INT(S->page, 2);
    press(row_titled("Build Your Pizza")); press(0);
    press(row_titled("Large (14\") Hand Tossed Pizza")); CHECK_INT(S->page, 5);
    // 30 lines through 12 rows: ten at a time, with rows to move on and back
    CHECK_INT(S->row_count, 11); CHECK_STR(S->rows[0].title, "Add to cart"); CHECK_STR(S->rows[10].title, "More lines"); CHECK_STR(S->rows[10].subtitle, "20 more");
    char first[128]; snprintf(first, sizeof first, "%s", S->rows[1].title);
    press(10);
    CHECK_INT(S->row_count, 12); CHECK_STR(S->rows[0].title, "Previous lines"); CHECK_STR(S->rows[11].title, "More lines"); CHECK_STR(S->rows[11].subtitle, "10 more");
    CHECK(strcmp(S->rows[1].title, first) != 0); CHECK_INT(S->row_focus, 0);
    char second[128]; snprintf(second, sizeof second, "%s", S->rows[3].title);
    press(3); CHECK_STR(S->rows[3].title, second); CHECK_STR(S->rows[3].subtitle, "Normal");   // a topping on the second window changes in place
    press(11);
    CHECK_INT(S->row_count, 11); CHECK_STR(S->rows[0].title, "Previous lines"); CHECK(strcmp(S->rows[10].title, "More lines") != 0);   // the last ten
    press(0); press(0);
    CHECK_STR(S->rows[0].title, "Add to cart"); CHECK_STR(S->rows[1].title, first);
    press(0); CHECK_INT(S->page, 3); CHECK_STR(S->texts[6], "1 item");
    desktop_event(PHONE_EV_PAGE(2)); desktop_event(PHONE_EV_PAGE(0)); tap(EV_FS_CART); desktop_advance(50);
    CHECK(strstr(S->rows[1].subtitle, second) != NULL);   // and it's on the pizza
    desktop_stop();
    T_END();
}
