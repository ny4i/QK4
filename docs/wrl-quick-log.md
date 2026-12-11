# World Radio League quick log

How QK4 sends a contact to World Radio League (WRL), what it deliberately does not do, and how each
reply is read. Code: `src/network/wrlprotocol.*` (pure), `src/network/wrlclient.*` (transport),
`src/network/externallog.*` and `externallogclient.*` (the contact, outcome and transport rules WRL
and QRZ share), `src/ui/pages/externalloggerspage.*` (Options), `src/ui/dialogs/logdialog.*` (the
dialog), `src/ui/widgets/bottommenubar.*` (the bottom bar's LOG key). Tests:
`tests/test_wrlprotocol.cpp`, `tests/test_wrllogdialog.cpp`.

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
3. LOG opens `LogDialog`. Until Submit it follows the radio and the clock, whether or not a
   callsign has been typed, so the time WRL gets is the moment of Submit. With split on it reads
   VFO B (the transmit side). Its Logbook box starts on the External Loggers choice; another pick
   lasts while the dialog is open and changes no setting. A logbook chosen before Validate saved the
   list is still offered.
4. Submit sends the contact. The dialog cannot be closed while the request runs. Once WRL logs it
   the callsign and note are emptied and the marker on the UTC row reads "logged" in green until the
   callsign field is clicked or typed in.
5. Any other answer leaves the callsign and note as typed, so another Submit sends the values as
   they are then.
6. The dialog is not modal: it can stay open while the radio is used. LOG brings an open one
   forward rather than opening a second (`MainWindow::m_wrlLogDialog`).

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
  the data rate (DR). To log another mode, change it on the radio. Only DATA-A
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

## One logger at a time: WRL or QRZ

Options > External Loggers has a radio button, World Radio League or QRZ Logbook, and the frame
below it changes. Exactly one is active (`externalLoggers/active`, WRL until chosen), never both,
unlike TR4W, which can send to several. The LOG key and the dialog send to the active one, and the
dialog reads the choice when it opens.

QRZ (`src/network/qrzprotocol.*` and `qrzclient.*`; TR4W's `uQRZLogbookClient.pas` is the reference):

- `POST https://logbook.qrz.com/api`, a form body `KEY=...&ACTION=INSERT&ADIF=<one record>`. The key
  is in the body, there is no header for it, and redirects are not followed.
- Validate sends `ACTION=STATUS`, which only an accepted key can answer.
- A QRZ key opens one logbook (one per callsign), so there is no logbook to choose and the dialog
  has no Logbook box for QRZ.
- Replies: `RESULT=OK` or `REPLACE` with a positive `LOGID` (and `COUNT` 1 when given) is Logged. A
  `FAIL` whose reason says duplicate is Logged as a duplicate. Any other `FAIL`, and `AUTH`, is
  Rejected. An unreadable answer, a missing `LOGID` or a 5xx is Uncertain, as is a timeout. HTTP 429
  and a refused connection are NotSent.
- QK4 inserts only. TR4W's delete, edit and `LOGID` bookkeeping exist for its durable log, and QK4
  keeps none.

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
operator's decision. The second send carries a new timestamp, so WRL may store it as a second
contact: check WRL first. The API documents no idempotency key.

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
