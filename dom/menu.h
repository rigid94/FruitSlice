// menu.h - a store's menu as the app uses it: categories of products, each product's sizes (variants) with their
// prices, the toppings a product takes, and the store's coupons. Read from /power/store/<id>/menu?structured=true.
#pragma once
#include <stddef.h>

#define M_CODE 24
#define M_NAME 96
#define M_CATPRODS 64

typedef struct { char code[M_CODE], name[M_NAME], prod_code[M_CODE], deftop[200]; int cents, prod; } m_variant;
typedef struct { char code[M_CODE], name[M_NAME], desc[280], type[24], avail[480], deftop[200]; int nvar; } m_product;
typedef struct { char type[24], code[12], name[64]; int sauce; } m_topping;
typedef struct { char name[M_NAME]; int n, prod[M_CATPRODS]; } m_category;
typedef struct { char code[12], name[240]; int cents, delivery; } m_coupon;
typedef struct {
    m_product *prod; int nprod;
    m_variant *var; int nvar;
    m_topping *top; int ntop;
    m_category *cat; int ncat;
    m_coupon *coup; int ncoup;
} menu;

menu *menu_parse(const char *json, size_t n);   // NULL: not a menu (or no memory). Free with menu_free.
void menu_free(menu *m);
int menu_product(const menu *m, const char *code);   // index, or -1
int menu_variant(const menu *m, const char *code);
const m_topping *menu_topping(const menu *m, const char *type, const char *code);   // NULL: not known
void menu_clean(char *s);   // text for the phone: no trademark signs, no '~' (it starts a text code there)

// A topping list as the menu writes it: "X=0:0.5:1:1.5,Bq,C" (what a product can take) or "X=1,C=1.5" (what it comes
// with). q10: the amount times ten (0 none, 5 light, 10 normal, 15 extra); a code without "=" gets dflt_q10.
typedef struct { char code[12]; int q10; } m_opt;
int menu_opts(const char *list, m_opt *out, int max, int dflt_q10);
