// fake_dominos.h - a pretend Domino's on 127.0.0.1 for the tests: answers the app's calls from the files in
// testdata/ and keeps what was posted. No real server is contacted and nothing is ordered.
#pragma once
struct fake_dominos {
    char price_file[64], place_file[64], track_file[64];   // the answers' files (in testdata/)
    int no_store;        // the store list has no delivery store
    int track_none;      // the tracker knows no order
    int place_drop;      // place-order: the connection closes without an answer
    int n_locator, n_menu, n_price, n_place, n_track;      // calls seen
    char last_price[16384], last_place[16384], last_locator[512], last_track_headers[1024];
};
extern struct fake_dominos fake;
int fake_start(void);   // the port it listens on (plain HTTP), or -1
