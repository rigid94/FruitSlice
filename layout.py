#!/usr/bin/env python3
"""FruitSlice: order Domino's delivery from the phone (unofficial), pay cash at the door, watch the tracker.
Pages: 0 Home, 1-6 the list pages (Your details, Menu, Products, Sizes, Toppings, Cart: one list, filled by app.c for
the page shown), 7 Checkout, 8 Tracker. Texts: 0 status line, 1 what was priced, 2 the totals, 4 details state,
5 the store, 6 the cart, 7 the order's state (Home), 8 the tracker's headline, 9 the tracker's details."""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
# FruitBasket's layout tools: from the clone the Makefile names (FRUITBASKET), by default next to this folder
sys.path.insert(0, os.path.join(os.environ.get('FRUITBASKET') or os.path.join(HERE, '..', 'FruitBasket'), 'sdk', 'layout'))
from phonekit import App, look
from phonekit.look import pt
from phonekit.ui import *
from phonekit.game import drop, named, set_bool

# The home icon (our own drawing, make_icon.py): a pizza slice. Not Domino's mark: this isn't their app.
ICON = os.path.join(HERE, 'icon.png')
# Circle: a list page goes back to the page it was opened from
PARENTS = {1: 0, 2: 0, 3: 2, 4: 3, 5: 4, 6: 0, 7: 6, 8: 0}
app = App(name='FruitSlice', slug='fruitslice', glyph='APP_ICON_MAP_SMALL', icon=ICON, version='0.1.3', author='rigid94',
          description="Order Domino's delivery and track it from the phone. Unofficial, cash at the door.",
          parents=PARENTS, **look.app_args())
look.use(app, {0: 'FruitSlice', 1: 'Your details', 2: 'Menu', 3: 'Menu', 4: 'Size', 5: 'Toppings', 6: 'Cart', 7: 'Checkout', 8: 'Tracker'})

def status(name):
    return label(name, ' ', 'WIDGET_SUBHEADER_TEXT', LP(m=(pt(15), pt(14), pt(15), pt(8))), color=look.GRAY, size=pt(15),
                 binding=bind_text(TEXT(0)), wrap=True)

@app.screen
def home():
    order = look.group('Order', [
        look.cell('ROW_Details', 'Your details', value_binding=bind_text(TEXT(4)), ev='FS_DETAILS'),
        look.cell('ROW_Store', 'Find my store', value_binding=bind_text(TEXT(5)), text_color=look.LINK, ev='FS_STORE'),
        look.cell('ROW_Menu', 'Menu', text_color=look.LINK, ev='FS_MENU'),
        look.cell('ROW_Cart', 'Cart', value_binding=bind_text(TEXT(6)), ev='FS_CART'),
        look.cell('ROW_Track', 'Track my order', value_binding=bind_text(TEXT(7)), ev='FS_TRACK', sep=False)])
    note = label('TXT_Note', "Not Domino's own app. Orders go straight to your local store and are paid in cash at the door. "
                 "Your details stay in this app's folder on the console.", 'WIDGET_SUBHEADER_TEXT',
                 LP(m=(pt(15), pt(14), pt(15), 0)), color=look.GRAY, size=pt(12), wrap=True)
    return stack('STACK_Home', [status('TXT_Status'), look.section('TXT_Order', 'Order'), order, note], LP(), padding=0)

def first_row_stays(rows, name):
    """A list whose first row always shows (app.c never sends none). On entering a page the selector goes to its first
    button that cannot be hidden; list_view's rows all can, so on a page that is only a list it went nowhere."""
    r = named([rows], name + '_R0'); drop(r, 'BindingSet'); set_bool(r, 'Visible', True)
    return rows

def list_page():
    # the same on every list page, so the screen holds one copy: app.c fills the rows for the page on screen
    rows = list_view('LIST_Rows', rows=32)
    return stack('STACK_List', [status('TXT_ListStatus'), first_row_stays(rows, 'LIST_Rows')], LP(), padding=0)

@app.page(1)
def details(): return list_page()
@app.page(2)
def menu(): return list_page()
@app.page(3)
def products(): return list_page()
@app.page(4)
def sizes(): return list_page()
@app.page(5)
def toppings(): return list_page()
@app.page(6)
def cart(): return list_page()

@app.page(7)
def checkout():
    # the selector lands on the first row: pricing again, never the order itself
    actions = look.group('Pay', [
        look.cell('ROW_Reprice', 'Price it again', text_color=look.LINK, ev='FS_PRICE'),
        look.cell('ROW_Place', 'Place order, pay cash at the door', text_color=look.LINK, ev='FS_PLACE', sep=False)])
    lines = label('TXT_Lines', ' ', 'WIDGET_SUBHEADER_TEXT', LP(m=(pt(15), pt(14), pt(15), 0)), color=look.INK, size=pt(14),
                  binding=bind_text(TEXT(1)), wrap=True, rich=True)
    totals = label('TXT_Totals', ' ', 'WIDGET_SUBHEADER_TEXT', LP(m=(pt(15), pt(12), pt(15), 0)), color=look.GRAY, size=pt(14),
                   binding=bind_text(TEXT(2)), wrap=True, rich=True)
    return stack('STACK_Checkout', [status('TXT_PayStatus'), actions, lines, totals], LP(), padding=0)

@app.page(8)
def tracker():
    head = label('TXT_TrackHead', ' ', 'WIDGET_HEADER_TEXT', LP(m=(pt(15), pt(20), pt(15), pt(4))), color=look.INK, size=pt(26),
                 binding=bind_text(TEXT(8)), wrap=True)
    body = label('TXT_TrackBody', ' ', 'WIDGET_SUBHEADER_TEXT', LP(m=(pt(15), pt(6), pt(15), pt(14))), color=look.GRAY, size=pt(15),
                 binding=bind_text(TEXT(9)), wrap=True, rich=True)
    actions = look.group('Track', [look.cell('ROW_Refresh', 'Check now', text_color=look.LINK, ev='FS_TRACKNOW', sep=False)])
    return stack('STACK_Tracker', [head, body, actions], LP(), padding=0)

if __name__ == '__main__': app.main()
