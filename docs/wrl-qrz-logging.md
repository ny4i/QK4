# Logging contacts from QK4: World Radio League and QRZ Logbook

QK4 can send a contact you just worked straight to your **World Radio League (WRL)**
logbook or your **QRZ Logbook**, one contact at a time, as soon as you work it. This is
a convenience for logging while you operate — it is **not a substitute for a regular
logging program**, and it has **no connection to ARRL's Logbook of The World (LOTW)**.
If you want contacts in LOTW, that upload has to happen on the WRL or QRZ side (both
services offer their own separate LOTW sync); QK4 only gets the contact as far as WRL
or QRZ.

QK4 keeps no log of its own. It does not store, edit, or resend a contact once it is
submitted.

## The short version

- Only **one** service is active at a time: World Radio League *or* QRZ Logbook, never
  both.
- The **LOG** button only appears in the bottom bar once the active service is both
  *enabled* and has a *valid-looking API key* entered — see "Why the LOG button isn't
  showing up" below if it's missing.
- Set this up once under **Options > External Loggers**, then use the **LOG** button
  during normal operation.

## Setting up World Radio League

1. Get a Developer API key from WRL:
   - Log in at [worldradioleague.com](https://worldradioleague.com) and open
     **Integrations**.
   - Find the **Developer API** card and click **Manage key**.

     ![WRL Integrations page, with the Developer API card highlighted](images/wrl-qrz-logging/wrl-integrations-page.jpg)

2. In QK4, open **Options > External Loggers**.
3. Click the **World Radio League** button at the top (this makes WRL the *active*
   logger — see the either/or note below).
4. Check **Enable World Radio League**.
5. Paste the key into **API Key**.
6. Click **Validate**. On success, QK4 shows how many logbooks your key can see and
   fills in the **Logbook** dropdown.
7. Pick a logbook, or leave it on **Account default** to let WRL choose (WRL will
   refuse a contact on "Account default" if your account has several logbooks and none
   marked as the default).

   ![External Loggers page, World Radio League tab, validated with 12 logbooks found](images/wrl-qrz-logging/external-loggers-wrl-validated.jpg)

The API key is stored on this computer only lightly obfuscated, not encrypted — treat
it like a password.

## Setting up QRZ Logbook

1. Get your Logbook API key from QRZ:
   - Log in at [qrz.com](https://www.qrz.com), click your callsign in the top-right
     corner, and choose **My Logbook**.

     ![QRZ account menu with My Logbook highlighted](images/wrl-qrz-logging/qrz-my-logbook.jpg)

   - On the logbook page, open **Settings > API** and copy the **API Key** shown
     there (click **Show** to reveal it).

     ![QRZ Logbook API page showing the API key field](images/wrl-qrz-logging/qrz-api-key.jpg)

   A QRZ key belongs to exactly one logbook (the one tied to your callsign), so there
   is nothing to choose later — unlike WRL, there's no logbook picker.

2. In QK4, open **Options > External Loggers**.
3. Click the **QRZ Logbook** button at the top (this makes QRZ the *active* logger).
4. Check **Enable QRZ Logbook**.
5. Paste the key into **API Key**.
6. Click **Validate** to confirm QRZ accepts it.

   ![External Loggers page, QRZ Logbook tab, enabled with a key entered](images/wrl-qrz-logging/external-loggers-qrz.jpg)

## It's either/or, not both

The **World Radio League** / **QRZ Logbook** buttons at the top of External Loggers
are an exclusive pair — clicking one always turns off the other. Whichever one is
selected is the *active* logger: that's the one the LOG button and the LOG dialog
will use.

This is a separate switch from each service's own **Enable** checkbox. Selecting QRZ
as active does **not** enable it for you — you still need to check **Enable QRZ
Logbook** (and have a key entered) for it to actually work. In practice this means you
can have both services fully configured with valid keys, and just flip between them
with the two top buttons whenever you want to change where contacts go — but only the
one currently selected as active will ever receive a contact.

## Why the LOG button isn't showing up

The **LOG** key only appears in the bottom bar (next to MENU) when **all three** of
these are true for the currently *active* service:

1. It is selected as the active logger (WRL or QRZ button at the top).
2. Its **Enable** checkbox is checked.
3. It has a non-empty API key entered.

![Bottom bar showing the LOG button next to MENU](images/wrl-qrz-logging/bottom-bar-log-button.jpg)

Note that QK4 does not require **Validate** to succeed for the button to appear — it
only checks that a key is present. A bad or expired key will still show the LOG
button; you'll find out it's bad when a submission is rejected.

## Logging a contact

Click **LOG** to open the **Log to World Radio League** (or **Log to QRZ**) window.

![Log to QRZ dialog, live and waiting for a callsign](images/wrl-qrz-logging/log-to-qrz-dialog.jpg)

This window is not modal — it stays open alongside the radio while you keep operating.
Until you click **Submit**, every field but Callsign and Note tracks the radio live:

- **Mode**, **Frequency**, and **UTC** update automatically as you tune or change
  modes — the UTC clock keeps ticking so you can see it's live.
- **My Grid** is filled in from **Options > Station > Grid Square**, if one is set
  there and it's a valid locator (2, 4, 6, or 8 characters). An invalid grid is shown
  but marked as not sent.
- Type the **Callsign** of the station you just worked, and an optional **Note**.
- For WRL, pick the **Logbook** for this contact (defaults to whatever you set under
  Options).
- For data modes where the radio can't tell QK4 which digital mode is in use (DATA-A /
  AFSK-A), a dropdown appears in place of the Mode field so you can pick one (FT8,
  FT4, JS8, RTTY, PSK31, etc.) or type your own.

Click **Submit** to send the contact. While sending, the time display freezes and
shows **(sending)**. On success the Callsign and Note fields clear and the time shows
**(logged)** in green, ready for the next contact — the window stays open the whole
time, so working a run of stations is just: type call, Submit, type call, Submit.

If QK4 can't tell what to send — no frequency yet, a frequency outside a band the
service recognizes, or a mode it can't log — it shows the reason in place of Submit
being enabled, rather than letting you send a broken contact.

## A reminder

This LOG button is meant for quick, in-the-moment logging to WRL or QRZ while you
operate. It is **not** a replacement for your primary logging program, and it does
**not** touch ARRL's Logbook of The World. If LOTW matters to you, make sure your WRL
or QRZ account itself is set up to forward contacts there — that step happens on
their site, not in QK4.
