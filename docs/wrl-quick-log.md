# World Radio League quick log

How QK4 sends a contact to World Radio League (WRL), what it deliberately does not do, and how each
reply is read. Code: `src/network/wrlprotocol.*` (pure), `src/network/wrlclient.*` (transport),
`src/ui/pages/externalloggerspage.*` (Options), `src/ui/dialogs/wrllogdialog.*` (the dialog),
`src/ui/widgets/bottommenubar.*` (the bottom bar's LOG key). Tests: `tests/test_wrlprotocol.cpp`.

API spec: <https://api.worldradioleague.com/v1/openapi.json> (version 1.1.0 when this was written).

## What it is

QK4 has no log. This is a one-shot sender: the operator types a callsign and a note, QK4 adds the
frequency, band, mode and UTC time, and `POST /contacts` creates one contact. When WRL answers, that
is the end of it. No local copy, no queue, no offline mode, no edit, no delete.

TR4W's WRL logger (`c:\tr4w-d12`, `uWRLClient.pas`) is the reference for the wire behaviour. It
carries a durable outbox, edits, deletes and logbook creation because TR4W has a contest log to
keep in step. None of that applies here and none of it was ported.

## Flow

1. Options > External Loggers: tick Enable, paste the API key, press Validate. Validate calls
   `GET /me`, then every page of `GET /logbooks` (locked logbooks skipped), and fills the Logbook
   box. "Account default" sends no `logbookId` and lets WRL pick its default. The list is saved
   (`externalLoggers/wrl/logbookIds`/`logbookNames`, forgotten with the key) so the LOG dialog can
   offer it without a network call.
2. While WRL is enabled and has a key, the bottom bar shows **LOG** at its left end, under the waterfall's left edge, sized like MENU.
3. LOG opens `WrlLogDialog`. It reads the radio and the clock once, when it opens, and shows
   what it read. With split on it reads VFO B (the transmit side).
   Its Logbook box starts on the External Loggers choice; another pick applies to that contact only
   and changes no setting. A logbook chosen before Validate saved the list is still offered.
4. Submit sends the contact. The dialog cannot be closed while the request runs. Once WRL logs it
   the fields lock; a duplicate logged nothing new, so the fields stay editable.
   The locked fields grey out (the dialog styles now have a disabled look) and New turns amber
   bold and becomes the Enter key.
5. The dialog is not modal: it can stay open while the radio is used. LOG brings an open one
   forward rather than opening a second (`MainWindow::m_wrlLogDialog`).
6. **New** starts the next contact without closing: it reads the radio and the clock again, empties
   the callsign and note, unlocks the fields and keeps the logbook choice. It is refused while a
   request runs.

## What is sent

`programId` ("QK4", required by the API), `call`, `timestamp` (ISO-8601 UTC), `freq` (MHz as a
number), `band`, `mode`, and when present `notes` (cut to the API's 2000 characters),
`logbookId`, `stationCallsign` (the Station page's call sign) and `myGridsquare` (the Station
page's grid, only when it matches the spec's locator pattern: a malformed grid would make WRL refuse
the whole contact, so it is left out and the dialog says so). Empty optional fields are left
out entirely: WRL rejects unknown fields and has no null for them. `operator` is left to WRL's
default (the account callsign).

- **Band** comes from `BandPlan::bandName` (160 m to 10 m) plus 6 m. Outside those the dialog says
  so and does not send. WRL trusts the frequency over the band if they disagree.
- **Mode** comes from the radio and is shown, not edited: LSB/USB send `SSB`, CW and CW-R send
  `CW`, FM and AM as is, DATA in FSK-D sends `RTTY`, and DATA in PSK-D sends `PSK31` or `PSK63` by
  the data rate (DR). To log another mode, change it on the radio and press New. Only DATA-A
  and AFSK-A leave it open: they carry audio from a program, so only the operator knows what is on
  the air. There, and only there, an editable list (FT8, FT4, FT2, JS8, JTTY, RTTY, PSK31, OLIVIA,
  SSTV) offers the data mode last submitted, or `FT8` when there is none. WRL takes the submode as
  `mode` ("send the submode when you want to be specific"). A mode QK4 cannot name (the radio has
  not reported one) blocks Submit. That memory lasts only while
  the radio stays in DATA (with split, VFO B's mode): any mode change out of DATA forgets it. It is
  never saved (`MainWindow::m_wrlDataMode`).

## Keeping the radio path clear

The K4 link has its own thread ("I/O", raised priority, `ConnectionController`); WRL runs nothing
there and shares no socket with it. CAT replies are parsed into `RadioState` on the main thread,
which is also where `WrlClient` lives, so the question is whether WRL ever holds the main thread.
WRL's own main-thread work is building one small JSON body and reading one reply; the request is
asynchronous and nothing waits on the network.

That is measured, not assumed. With the **World Radio League** switch on in Options > Diagnostics,
`qk4.wrl` logs, per request: how long handing it to Qt took on the main thread (where DNS or a TLS
handshake would show if they ran there), the round trip, and the worst lateness of a 10 ms timer
while the request was in flight (any main-thread stall). With the switch off none of this runs. If
a measurement ever shows a stall, the fix is to move `WrlClient` to its own thread.

## Deferred: a choice of logger

Requested by nobody yet, noted so it is not lost: Options could offer a choice of ONE external
logger (WRL, or another) rather than TR4W's model of sending to several at once. The requester's
view (2026-12-06) is that QRZ and LoTW already reach WRL, and Club Log is coming to it, so WRL alone
covers them for WRL users.

## How a reply is read

The rule behind the table: a contact is shown as "Logged" only when WRL says it holds it, and "try
again" is offered only when nothing could have been stored.

| Reply | Outcome | Operator sees |
|---|---|---|
| 201 with `data.id` | Logged | Logged to WRL. |
| 409 `DUPLICATE_CONTACT` | Logged (duplicate) | WRL already has this contact. The fields stay editable. |
| 429 | NotSent | Rate limited, nothing logged, retry in `Retry-After` seconds. Safe to press Submit. |
| connection refused, host not found, TLS handshake failed | NotSent | Could not reach WRL. Nothing was sent. |
| timeout or dropped connection, 5xx, 3xx, 201 without an id, unreadable 2xx | Uncertain | Not confirmed. Check WRL before sending again. |
| any other 4xx | Rejected | A sentence chosen by WRL's `error.code`; for `VALIDATION_ERROR` WRL's own message and field. |

Uncertain is never retried by QK4, and Submit stays available because a second press is the
operator's decision: a WRL duplicate check may catch it (`DUPLICATE_CONTACT` counts as logged), but
the API documents no idempotency key, so QK4 does not promise one.

## Security

- HTTPS only, redirects not followed (the bearer key must not be sent anywhere else).
- The key is obfuscated, not encrypted, in the settings store (see `src/settings/README.md`), is
  registered with `Logging::registerSecret()`, and is never put in a log line. Text WRL returns is
  dropped if it contains the key.
- The `qk4.wrl` log category records the HTTP status and outcome of each request, nothing else.

## Not verified against the live service

Written from the public spec and TR4W's behaviour. Not yet run against a real WRL account:

- That `programId: "QK4"` is accepted (the spec says "send a short program name").
- That `mode: "SSB"` is accepted for LSB/USB (the spec says a mode or submode string).
- The 6 m band and the dialog's visual placement have not been seen running against a K4.
