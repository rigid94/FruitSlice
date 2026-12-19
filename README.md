# FruitSlice

<img src="icon.png" width="96" alt="FruitSlice icon">

Order a Domino's delivery from the iFruit phone in GTA VI. A [FruitBasket](https://github.com/hadobedo/FruitBasket)
app for a jailbroken PS5. Unofficial: not made by, endorsed by, or affiliated with Domino's.

![FruitSlice on the phone in GTA VI: the store's menu, with deals, pizzas, sides and desserts](screenshot.jpg)

## What it does

- **Your details**: name, phone, e-mail and delivery address, typed once on the console's keyboard.
- **Store**: finds the Domino's that delivers to that address, whether it's open, and its wait time.
- **Menu**: the store's own menu and prices. Pizzas get whole-pizza toppings (none, light, normal, extra) and one sauce.
- **Deals**: the store's delivery coupons.
- **Cart and checkout**: Domino's prices the order (food, delivery fee, tax) before anything is sent.
- **Place order**: two presses, a moment apart. Paid **in cash to the driver**; no card ever touches the console.
- **Tracker**: follows the order (being made, in the oven, out for delivery) with phone toasts.

US stores, delivery only, cash only.

## What it doesn't do

- No card payments, no Domino's account sign-in, no rewards points.
- No half-and-half toppings, no dipping cups or other sides picked per item.
- If Domino's ever asks for a human check (a CAPTCHA), the app stops and says to order on dominos.com. It does not try
  to get around it.
- A real order is a real order: the store makes it and a driver brings it. The app never resends an order it got no
  answer to; it tells you to check the tracker or ring the store.

## Privacy

Your details are saved as plain text in the app's folder on the console (`/data/fruitbasket/apps/fruitslice/settings.txt`)
so you type them once. They are sent to Domino's only: the address when looking up the store and pricing, and the name,
phone and e-mail when an order is placed. The app's log never holds them.

## How it talks to Domino's

The same JSON endpoints dominos.com uses in the browser (`order.dominos.com/power/...` and the tracker), over TLS 1.2
(BearSSL) checked against built-in root certificates. Domino's publishes no API and can change or close these at any
time; the app identifies itself as `FruitSlice/<version>`.

## Building

On Windows, in WSL (Ubuntu with clang and the PS5 payload SDK in /opt/ps5-payload-sdk), with FruitBasket v0.3.3's
source next to this folder as `fruitbasket-v0.3.3-official` (or `FRUITBASKET=`):

    wsl -d Ubuntu-24.04 -- sh wsl-build.sh test           # PC tests against a pretend Domino's (nothing is ordered)
    wsl -d Ubuntu-24.04 -- sh wsl-build.sh release check  # build/install-fruitslice.elf
    wsl -d Ubuntu-24.04 -- sh wsl-build.sh live           # read-only check against the real hosts

(`build.ps1` does the same in Docker.) Send `build/install-fruitslice.elf` to the console's ELF loader (port 9021) with
GTA VI closed to install it with its home icon.

## Not yet proven

On a PS5 in GTA VI the store lookup, the menu and its prices work (the screenshot above). Placing an order has only been run against the pretend server. The cash payment field, the apartment fields of an
address, and the tracker's answer for a live order follow the public site and the open-source `dominos` library's
documentation, and haven't been seen working with a real order.

## Licence

GPL-3.0 (see LICENSE). BearSSL (vendor/bearssl) is MIT.
