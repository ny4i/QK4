# Logging contacts from QK4: World Radio League, QRZ Logbook and Cloudlog / Wavelog

QK4 can send a contact you just worked straight to your **World Radio League (WRL)**
logbook, your **QRZ Logbook** or your own **Cloudlog / Wavelog** server, one contact at a
time, as soon as you work it. This is
a convenience for logging while you operate — it is **not a substitute for a regular
logging program**, and it has **no connection to ARRL's Logbook of The World (LOTW)**.
If you want contacts in LOTW, that upload has to happen on the logging service's side (each
offers its own separate LOTW sync); QK4 only gets the contact as far as the service.

QK4 keeps no log of its own. It does not store, edit, or resend a contact once it is
submitted.

## The short version

- Only **one** service is active at a time: World Radio League, QRZ Logbook *or*
  Cloudlog / Wavelog.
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

## Setting up Cloudlog / Wavelog

Cloudlog and Wavelog are logging programs you run on your own web server (or use on someone
else's). They share one API, so QK4 treats them the same.

1. On your server, open the **API** page and create a **read and write** key. A read-only
   key passes Validate but every contact is refused. On Wavelog, make it a v1 key (it starts
   with `wl`): QK4 cannot use an API v2 token, which starts with `wl2_`.
2. In QK4, open **Options > External Loggers** and click the **Cloudlog / Wavelog** button.
3. Check **Enable Cloudlog / Wavelog**.
4. Enter the server's **Address** as your browser shows it, for example
   `https://log.example.com`. If Validate says there is no API at that address, add
   `/index.php` to the end.
5. Paste the key into **API Key**.
6. Click **Validate**, then choose the **Station** (your server's *station location*) that
   contacts should be filed under. If there is only one, QK4 picks it for you.

Things to know:

- **Your callsign and grid come from the station location on the server**, not from QK4's
  Station page. To log as portable, make a station location for it on the server and choose
  that one.
- **`http://` addresses are refused** unless you check **Allow unencrypted http**, because
  anyone on the way could read the key. Only do that on your own network.
- **The server's certificate is always checked**, so an `https://` server with a self-signed
  certificate works only if this computer trusts that certificate.
- **A signal report you leave blank is not sent.** Wavelog then leaves it blank too;
  Cloudlog fills in 59, even for CW.
- **Changing the address or the key forgets the station.** Validate and choose again.

## The link at the bottom of the page

Each logger's settings end with a link that opens its web site in your browser. For Cloudlog /
Wavelog it is your own server (the host part of the address, without the path), so it appears
once you have entered a usable address.

## Where your API keys are kept

QK4 keeps the keys for all three services in your computer's own credential store: Keychain
on macOS, Credential Manager on Windows, and Secret Service (such as GNOME Keyring) on
Linux. Treat a key like a password all the same.

- **On a Mac**, macOS may ask for your password before QK4 can read a key. Click **Always
  Allow**; **Allow** covers only that one time.
- **If the credential store is not available**, for example on a Linux computer with no
  keyring running, a key you enter works until you quit QK4 and must then be entered again.

## One at a time

The buttons at the top of External Loggers are exclusive — clicking one always turns off
the others. Whichever one is
selected is the *active* logger: that's the one the LOG button and the LOG dialog
will use.

This is a separate switch from each service's own **Enable** checkbox. Selecting QRZ
as active does **not** enable it for you — you still need to check **Enable QRZ
Logbook** (and have a key entered) for it to actually work. In practice this means you
can have several services fully configured with valid keys, and just flip between them
with the top buttons whenever you want to change where contacts go — but only the
one currently selected as active will ever receive a contact.

## Why the LOG button isn't showing up

The **LOG** key only appears in the bottom bar (next to MENU) when **all three** of
these are true for the currently *active* service:

1. It is selected as the active logger (the buttons at the top).
2. Its **Enable** checkbox is checked.
3. It has a non-empty API key entered. Cloudlog / Wavelog also needs an address and a
   chosen station.

![Bottom bar showing the LOG button next to MENU](images/wrl-qrz-logging/bottom-bar-log-button.jpg)

Note that QK4 does not require **Validate** to succeed for the button to appear — it
only checks that a key is present. A bad or expired key will still show the LOG
button; you'll find out it's bad when a submission is rejected.

## Logging a contact

Click **LOG** to open the **Log to World Radio League** (or **Log to QRZ**, or **Log to
Cloudlog / Wavelog**) window.

![Log to QRZ dialog, live and waiting for a callsign](images/wrl-qrz-logging/log-to-qrz-dialog.jpg)

This window is not modal — it stays open alongside the radio while you keep operating.
Until you click **Submit**, every field but Callsign, the two reports and Note tracks the radio live:

- **Mode**, **Frequency**, and **UTC** update automatically as you tune or change
  modes — the UTC clock keeps ticking so you can see it's live.
- **My Grid** is filled in from **Options > Station > Grid Square**, if one is set
  there and it's a valid locator (2, 4, 6, or 8 characters). An invalid grid is shown
  but marked as not sent. Cloudlog / Wavelog shows the **Station** instead.
- Type the **Callsign** of the station you just worked, and an optional **Note**.
- **RST Sent** and **RST Rcvd** start at 59 on phone (SSB, AM, FM) and 599 on CW and data.
  These are only a starting point: change them to what was really exchanged, for example a
  dB report such as -12 on FT8. They go back to the default once the contact is logged, or
  when you switch between phone and CW or data.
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

This LOG button is meant for quick, in-the-moment logging while you
operate. It is **not** a replacement for your primary logging program, and it does
**not** touch ARRL's Logbook of The World. If LOTW matters to you, make sure your
logging service itself is set up to forward contacts there — that step happens on
their site, not in QK4.
