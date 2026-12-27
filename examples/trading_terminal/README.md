# Nodal Trade

This NodalKit example starts with a fresh $100,000 paper account. All orders
stay in memory. The optional Hyperliquid connection reads public market data
without a wallet, account or API key.

## Run

Build the example with `meson compile -C build trading_terminal`. Substitute your
Meson build directory for `build`. On Windows the executable ends in `.exe`.

| Command | Market data |
| --- | --- |
| `build/examples/trading_terminal` | Deterministic offline simulation |
| `build/examples/trading_terminal --live` | Live BTC, ETH, SOL and HYPE perpetual contracts |
| `build/examples/trading_terminal --live --record=market.feed` | Live data with a local recording |
| `build/examples/trading_terminal --replay=market.feed` | Offline playback at the original pace |

Use a new filename for each recording. The file grows until you close the
window. It stores elapsed milliseconds and public feed messages, including
public trade details and connection events. Paper orders are excluded.
Replay starts at the first event and pauses fills at the end of the file.

Select an instrument in the watchlist or the top selector. In live and replay
modes, choose a chart interval from one minute through one day. Inspect bars
with the pointer or arrow keys, zoom with + and −, and press Escape to clear
the cursor. The order book shows the nearest levels that fit the panel.
Bars scale with order size. The recent trades tab lists the last 100 prints,
newest first, in UTC.

## Build with live data and replay

Meson detects libcurl 8.13 or newer with secure WebSocket support and
nlohmann_json 3.10 or newer via pkg-config. These dependencies only affect
the example and its tests. The default `auto` setting keeps the simulation
available if the packages are missing. Use `-Dtrading_feed=enabled` to require
both dependencies or `-Dtrading_feed=disabled` to skip them.

```sh
meson setup build -Dtrading_feed=enabled
meson compile -C build trading_terminal test_trading_terminal_model
meson test -C build trading_terminal_model --print-errorlogs
```

On Windows with vcpkg, pkgconf and a debug build using the dynamic MSVC
runtime, the following PowerShell commands use a workspace-local dependency
directory. Adjust the pkgconf path if needed. For a release build, use
`lib/pkgconfig` in place of `debug/lib/pkgconfig`.

```powershell
vcpkg install "curl[core,ssl,websockets]:x64-windows-static-md" nlohmann-json:x64-windows-static-md --x-install-root="$PWD/build-trading-deps"
$env:PKG_CONFIG = (Get-Command pkgconf.exe).Source
$deps = "$PWD/build-trading-deps/x64-windows-static-md"
meson setup build -Dtrading_feed=enabled "-Dpkg_config_path=$deps/debug/lib/pkgconfig,$deps/share/pkgconfig"
meson compile -C build trading_terminal
.\build\examples\trading_terminal.exe --live
```

## How the simulation works

The [public WebSocket](https://hyperliquid.gitbook.io/hyperliquid-docs/for-developers/api/websocket)
provides candle snapshots and streams quotes, depth, trades and 24-hour
statistics. The UI drains updates every 250 ms. The status bar reports
round-trip time. A disconnect or a quote older than five seconds pauses
execution for the affected markets. The client retries with exponential
backoff and restores subscriptions.

Market buys fill at the best ask and sells at the best bid. Limits can fill
when a quote crosses the requested price. Long positions are marked at the
bid, shorts at the ask. Equity includes realized and unrealized P&L. Gross
exposure is checked against equity when submitting and filling. Working
orders reserve no funds, so a later fill can be cancelled for insufficient
buying power. Prices and crypto quantities support five decimal places.
The model assumes full fills and omits fees, funding, liquidation, queue
priority and slippage.

## Verify

The regular Meson tests run offline. With a feed-enabled build, run
`build/tests/test_trading_terminal_model "[.live]"` to check the public feed
for 15 seconds. Append `--screenshot-dir=DIR` to a terminal command to
capture the initial and order screens, simulate a fill and cancellation,
then exit. Live and replay also capture recent trades and require all four
instruments and their chart histories. Use the default simulation for deterministic captures.
