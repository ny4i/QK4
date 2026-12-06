# World Radio League quick log

How QK4 sends a contact to World Radio League (WRL), what it deliberately does not do, and how each
reply is read. Code: `src/network/wrlprotocol.*` (pure), `src/network/wrlclient.*` (transport),
`src/ui/pages/externalloggerspage.*` (Options), `src/ui/dialogs/wrllogdialog.*` (the dialog),
`src/ui/widgets/sidecontrolpanel.*` (the side panel's Log... button). Tests: `tests/test_wrlprotocol.cpp`.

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
   box. "Account default" sends no `logbookId` and lets WRL pick its default.
2. While WRL is enabled and has a key, the left side panel shows **Log...** under the ? and globe icons.
3. Log... opens `WrlLogDialog`. It reads the radio and the clock once, when it opens, and shows
   what it read. With split on it reads VFO B (the transmit side).
4. Submit sends the contact. The dialog cannot be closed while the request runs.

## What is sent

`programId` ("QK4", required by the API), `call`, `timestamp` (ISO-8601 UTC), `freq` (MHz as a
number), `band`, `mode`, and when present `notes` (cut to the API's 2000 characters),
`logbookId`, and `stationCallsign` (the Station page's call sign). Empty optional fields are left
out entirely: WRL rejects unknown fields and has no null for them. `operator` is left to WRL's
default (the account callsign).

- **Band** comes from `BandPlan::bandName` (160 m to 10 m) plus 6 m. Outside those the dialog says
  so and does not send. WRL trusts the frequency over the band if they disagree.
- **Mode** is a list the operator can edit, prefilled from the radio: LSB/USB send `SSB`, CW and
  CW-R send `CW`, FM and AM as is. DATA and DATA-R prefill `FT8`: the K4's DATA-A/AFSK/FSK/PSK
  describe how the radio is fed, not what is on the air, so only the operator knows.

## How a reply is read

The rule behind the table: a contact is shown as "Logged" only when WRL says it holds it, and "try
again" is offered only when nothing could have been stored.

| Reply | Outcome | Operator sees |
|---|---|---|
| 201 with `data.id` | Logged | Logged to WRL. |
| 409 `DUPLICATE_CONTACT` | Logged | WRL already has this contact. |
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
