# Secure storage for WRL and QRZ API keys — design proposal

Status: **implemented and verified end-to-end on `development`, 2026-12-15**, after a
source review (Codex, 2026-12-14) flagged that WRL/QRZ API keys are only lightly
obfuscated, hands-on verification of what the OS-native alternatives actually protect
against on each platform, and a survey of how four other real, independently-built ham
radio logging programs handle the identical problem. `SecureStore`/`QtKeychainSecureStore`
are in `src/settings/securestore.{h,cpp}` and `securestore_qtkeychain.cpp`; QtKeychain
itself is vendored under `third_party/qtkeychain` (see "Library" below). Still awaiting
Mike's sign-off before this reaches a release (see "Open items" below - the Windows/Linux
shipping question in particular is still his call, not settled by this landing).

## The problem, stated precisely

Today, `RadioSettings::setWrlApiKey()` / `setQrzApiKey()` (`src/settings/radiosettings.cpp`)
store both keys in `QSettings` via `obfuscatePassword()` — XOR against a fixed string
(`K4RemoteObfuscation`) plus Base64. The fixed key is public source on GitHub, so recovering
either API key from the settings file costs nothing: no secret, no tooling, no privilege.
This is the same mechanism already used for the K4 radio's own login password, so it isn't
a regression specific to WRL/QRZ — it's the app's existing baseline for every credential.

## What was actually tested, and what it means

Before picking a design, the three "obvious" OS-native stores were checked by hand rather
than assumed from documentation, because the documentation itself turned out to be
inconsistent or silent on the parts that matter:

- **Linux (Secret Service / libsecret), tested on `linux-ci`**: the backing file
  (`~/.local/share/keyrings/login.keyring`) is genuinely AES-encrypted — a cold read of
  the file, or a copied home directory, does not yield the plaintext. But once the
  session is unlocked (the normal state while QK4 runs), a brand-new, completely
  uncredentialed process on the same logged-in user read the stored secret instantly via
  `secret-tool`, no prompt. Confirmed directly.
- **Linux Flatpak, tested the same way**: QK4's current manifest (`flatpak/io.github.mikeg_dal.QK4.json`)
  has no Secret Service permission at all — from inside the sandbox, Secret Service is
  invisible (`ServiceUnknown`). Adding one `finish-args` line
  (`--talk-name=org.freedesktop.secrets`) makes it fully equivalent to native: confirmed
  by opening a session, searching, and pulling the plaintext secret back out through the
  sandbox via raw D-Bus calls (`org.freedesktop.Secret.Service`). So Flatpak hasn't solved
  anything deeper here — it just gets the same access every native app has, once asked for.
- **Windows (Credential Manager)**: a live test (`CredWrite`/`CredRead` via P/Invoke from
  PowerShell on `win-ci`) was blocked by the test environment itself — the SSH session
  runs in Session 0 with no interactive logon, so `CredWrite` fails with
  `ERROR_NO_SUCH_LOGON_SESSION` regardless of persistence flag. This is a test-environment
  limitation, not a Windows protection — the lack of a per-app read ACL on Credential
  Manager generic credentials is extensively documented elsewhere (it's the exact
  mechanism every Windows credential-dumping tool relies on) and wasn't worth forcing
  through an environment that can't represent a real desktop session.
- **A homegrown DPAPI-with-secret-entropy scheme was considered and rejected**:
  `CredWrite` is already built on DPAPI, so calling DPAPI directly buys nothing by
  default. Adding "secret" entropy doesn't help either — QK4 is open source, so any
  entropy baked into the binary is exactly as public as today's `K4RemoteObfuscation`
  constant. This path was a dead end, not a shortcut.
- **MSIX / `PasswordVault`** (the one Windows mechanism that scopes access to an app's
  package identity, analogous to macOS below) was researched and found to have a real,
  documented open question: packaged Win32 ("Desktop Bridge") apps don't run in an
  AppContainer by default, and PasswordVault's isolation guarantee may depend on that —
  a Microsoft WindowsAppSDK issue reports inconsistent behavior migrating between the
  two. Not safe to rely on without the same kind of hands-on check done for Flatpak.
  "Sparse packages" (external-location MSIX) were also found as a way to get package
  identity without replacing an existing installer/distribution method, worth knowing
  about regardless of this feature.
- **macOS Keychain is the one case that's actually different**: `SecItemAdd` can scope an
  item's access to the calling app's code-signing identity via `kSecAttrAccessGroup`,
  which a second, differently-signed process genuinely cannot read without a Keychain
  prompt the user has to approve. QK4 already qualifies for this for free — macOS
  releases are already Developer-ID signed and notarized. This has not yet been verified
  hands-on the way the others were (a second, differently-signed test binary should
  confirm it can't read QK4's item without a prompt), but it rests on a well-established,
  unambiguous mechanism, not a documentation gap.

**Bottom line from the testing**: no OS mechanism on Windows or Linux protects against
the threat that actually matters most — a second process already running as the same
logged-in user (malware, a compromised app, a careless script). All three only protect
against cold data-at-rest exposure (a stolen disk, a backup, a copied home directory).
macOS can do better, for free, via code signing — not yet verified hands-on.

## What four other real logging programs actually do

Before settling the design, the same question was checked against four independently-
built, real-world ham radio logging programs already on this machine, rather than
designed in a vacuum:

| App | Stack | QRZ/WRL credential storage |
|---|---|---|
| [QLog](https://github.com/foldynl/QLog) | Qt/C++ | **QtKeychain** (`core/CredentialStore.cpp`) — native OS store, no extra gate. A separate master-passphrase-encrypted export/import exists, but only for backup/migration portability, not day-to-day access. |
| AetherSDR | Qt/C++ | **QtKeychain** (`src/core/CallsignLookupService.cpp`) — native OS store, no extra gate. Falls back to an in-memory, session-only password if the keychain is unavailable (keychain-less build, locked keychain, ACL denial on an unsigned build) rather than failing hard. |
| Nexus | Rust/Tauri | The `keyring` crate (Rust's QtKeychain equivalent) — native OS store for both QRZ and WRL, no extra gate. Cargo.toml states the intent plainly: *"OS-native credential vault... No external dep on Windows/macOS."* Uses an injectable mock credential backend in tests — the same fake-store pattern this design already called for. |
| CQRLOG | Lazarus/Free Pascal | **Plain text**, no protection at all — every service password (QRZ/HamQTH, LoTW, eQSL, ClubLog) written straight into an INI file, one even sent over plain HTTP. One of the most widely used Linux ham loggers there is. |

Three of four real precedents land on exactly the same answer: a standard cross-platform
keychain library, accepting whatever protection the OS gives, no extra gate on top. The
fourth (CQRLOG) is the field's actual floor — worse than QK4's current scheme, not a
counter-argument for anything stricter.

## Decision: use QtKeychain, uniformly, no master password

Given that consistent precedent, the master-password vault originally drafted here is
**dropped**. It would have put QK4 ahead of every comparable real-world app in this
space, at a real UX cost (a password to set and remember) that none of them ask for.
Matching QLog/AetherSDR/Nexus is the right bar: a real, meaningful improvement over
today's XOR scheme, without inventing a stricter standard than the field has settled on.

### Library: QtKeychain

[`frankosterfeld/qtkeychain`](https://github.com/frankosterfeld/qtkeychain) (`qt6keychain`),
the exact library QLog and AetherSDR already depend on. It wraps:

- macOS: Keychain Services (`SecItemAdd` et al.)
- Windows: Credential Manager (`CredWriteW`/`CredReadW`)
- Linux: Secret Service (libsecret / D-Bus), with a plain-file fallback when no Secret
  Service provider is running (e.g. a headless box with no keyring daemon)

One implementation, not three — no separate macOS-specific access-group code, no Linux
Flatpak `--talk-name` question to resolve before shipping (QtKeychain still needs it
added to `finish-args` for the Flatpak build specifically, but that's a one-line manifest
change, not a design fork), no Windows MSIX/AppContainer question to answer first.

**Vendored, not found as a system package.** Installing Homebrew's `qtkeychain` to
prototype this pulled in a `qtbase` upgrade (6.10.2 → 6.12.1) that left ~30 other
Homebrew Qt modules inconsistent — and separately, it turned up that this machine's
`build/` directory had been pointed at Homebrew's Qt at all, which has no TLS backend
plugin (`QSslSocket` falls back to Secure Transport, which has no PSK cipher suites, so
K4's encrypted port-9204 connection cannot work — confirmed by `find ... -iname "*tls*"`
on Homebrew's Qt returning nothing, versus a full `plugins/tls` directory in the Qt
Online Installer build). `README.md` already documented the correct Qt
(`$HOME/Qt/<version>/macos` from the installer) and warned against Homebrew's `qt` for
exactly this reason; this project just wasn't fully following its own documentation.
Mike independently confirmed (email, 2026-12-15) he builds against Qt 6.10.3 everywhere
— locally and in CI — and is not moving to 6.12.x in the near term (several real
blockers: Windows CI's `aqtinstall` is effectively dormant upstream, the KDE 6.12
Flatpak runtime isn't on stable Flathub yet, and the audio-callback work that would
justify the jump hasn't been spiked). Rather than make this feature depend on whichever
Qt a system package manager happens to have built against — on any of the three
platforms — QtKeychain's source (upstream tag `0.18.0`, MIT-style license) is vendored
under `third_party/qtkeychain` and built via `add_subdirectory` against whatever Qt
`CMAKE_PREFIX_PATH` already resolves to, as a static library (`BUILD_SHARED_LIBS OFF`,
so there's nothing extra for macdeployqt/windeployqt to bundle). This removes the
vcpkg/apt packaging question below entirely, not just on macOS.

### Shape

`QtKeychain`'s `ReadPasswordJob`/`WritePasswordJob`/`DeletePasswordJob` are async
(`QKeychain::Job`, signal-based). `RadioSettings::wrlApiKey()`/`qrzApiKey()` are
synchronous getters today. Two ways to bridge that, both proven in the wild:

- **QLog's way**: wrap each call in a local `QEventLoop`, `job.start()` then
  `loop.exec()` until the job's `finished` signal fires — keeps `RadioSettings`'s
  existing synchronous shape unchanged, simplest fit for QK4's current call sites.
  Recommended for QK4, specifically to avoid reshaping `RadioSettings`'s public API.
- **AetherSDR's way**: genuinely async, callback-based — more idiomatic Qt, but would
  mean `wrlApiKey()`/`qrzApiKey()` become callback-taking instead of value-returning,
  rippling into every caller.

### Interface

```cpp
class SecureStore {
public:
    virtual bool store(const QString &account, const QString &secret) = 0;
    virtual std::optional<QString> retrieve(const QString &account) = 0;
    virtual bool remove(const QString &account) = 0;
};
```

One `QtKeychainSecureStore` implementation (service name `"QK4"`, accounts
`"wrl-api-key"` / `"qrz-api-key"`), used on all three platforms.

### `FakeSecureStore` (tests)

An in-memory map, injected via constructor, so no test ever touches a real keychain —
the same discipline `test_radiosettings.cpp` already enforces for the real `QSettings`
store (see the comment in that file about an earlier redirect attempt that silently
failed and deleted a developer's real saved radios). Matches the pattern Nexus's own
tests already use (`keyring::Entry::new_with_credential(Box::new(MockCredential::default()))`).

### Migration from today's scheme

On first read after this ships, if an old obfuscated value exists in `QSettings` and no
keychain entry yet, migrate it into the keychain and clear the old value. No user-visible
step beyond that. If the keychain refuses the write, the old value stays and the next start
tries again; entering or clearing the key in Options removes it.

### Graceful degradation

Following AetherSDR's lead: if the keychain is unavailable (headless Linux box, no
keyring daemon, a locked keychain, an ACL denial against an inconsistently-signed build),
fall back to an in-memory, session-only value rather than refusing to function — never a
silent fallback to a different stored key (see Nexus's `pick_qrz_logbook_key` comment:
a keychain read failure must be a visible failure, never a fall-through to the wrong
credential).

## What changes for the end user, once built

Nothing visible on any platform. Same setup flow as today under Options > External
Loggers; the key just lives in the OS keychain instead of the plist/registry/INI
underneath. `docs/wrl-qrz-logging.md` doesn't need a new section for this.

## What was built

- `src/settings/securestore.h` — the `SecureStore` interface, `QtKeychainSecureStore`,
  `FakeSecureStore`, and `defaultSecureStore()`.
- `src/settings/securestore.cpp` — `FakeSecureStore` only; no QtKeychain dependency.
- `src/settings/securestore_qtkeychain.cpp` — the real `QtKeychainSecureStore`
  (`QKeychain::ReadPasswordJob`/`WritePasswordJob`/`DeletePasswordJob`, wrapped in a local
  `QEventLoop` per call, QLog's pattern) and the production `defaultSecureStore()`. Built
  into the app target only.
- `src/settings/securestore_test_stub.cpp` — a `defaultSecureStore()` that returns an
  in-memory `FakeSecureStore`, so no test can reach a real keychain; it exists so the
  test binaries never need to build or link QtKeychain, matching this codebase's existing
  `QK4_TESTS_ONLY` rule that the weekly ThreadSanitizer job needs just qtbase.
- `RadioSettings::wrlApiKey()`/`qrzApiKey()`/`setWrlApiKey()`/`setQrzApiKey()` now go
  through `m_secureStore` (cached in memory after the first read), with
  `RadioSettings::installSecureStoreForTesting()` as the one-shot, process-wide test seam
  - the same rule `QSettings::setDefaultFormat()` already follows here, because this is a
  singleton with no per-instance constructor to inject through.
- `RadioSettings::migrateApiKeyIfNeeded()` moves an existing obfuscated `QSettings` value
  into the keychain once, on `load()`, then clears the old value if the keychain took it.
  Covered by `tests/test_apikeymigration.cpp` (the write refused) and
  `tests/test_radiosettings.cpp`'s `wrlAndQrzApiKeysMigrateFromTheOldObfuscatedSetting()`
  and `settingAWrlApiKeyReplacesItAndClearingRemovesIt()`.
- `third_party/qtkeychain` — QtKeychain's own source, vendored at upstream tag `0.18.0`
  (autotest/demo/translations trimmed out). `CMakeLists.txt` builds it via
  `add_subdirectory` (static, no translations, no test app), gated out of the
  `QK4_TESTS_ONLY` configure path entirely, same as the old `find_package` call it
  replaced. Two things it needed that weren't obvious: `BUILD_TESTING` has to be forced
  `OFF` before the `add_subdirectory` call, because QtKeychain's own CMakeLists calls
  `include(CTest)` (which defaults `BUILD_TESTING` to `ON`) and would otherwise try to
  add the trimmed-out `autotest/` directory; and `CMAKE_AUTOMOC` has to be turned off for
  that one call and restored right after, because QtKeychain mocs its own three
  `Q_OBJECT` headers manually (`qt_wrap_cpp()`) rather than relying on autogen, and
  QK4's directory-wide `CMAKE_AUTOMOC ON` would otherwise moc them a second time and
  double-define their `QMetaObject` symbols at link time. It also has to come after
  QK4's own `enable_language(OBJCXX)` call (for `rtscheduling_mac.mm`): QtKeychain
  compiles an Objective-C++ file of its own (`keychain_apple.mm`) but doesn't enable
  that language itself, relying on whoever vendors it to have already done so.
- `flatpak/io.github.mikeg_dal.QK4.json`: added `--talk-name=org.freedesktop.secrets` to
  `finish-args` — confirmed necessary and sufficient by the earlier hands-on Flatpak test.

Also fixed in passing, carried over from the same Codex review rather than left behind:
QRZ's duplicate-detection substring match (`reasonIsDuplicate()` in
`src/network/qrzprotocol.cpp`) now excludes any `REASON` mentioning "field", so a
malformed-request complaint like "Duplicate field: COMMENT" is no longer misreported as
"QRZ already has this contact" — covered by a new test,
`aDuplicateFieldErrorIsNotMistakenForAnAlreadyLoggedContact`, in
`tests/test_qrzprotocol.cpp`.

## Verified on macOS (2026-12-15)

Against the correct Qt (`$HOME/Qt/6.10.3/macos`, matching Mike's own build environment),
with no Homebrew Qt involved anywhere:

- Full `QK4` app target configures, builds and links cleanly with the vendored,
  statically-linked QtKeychain (`otool -L` on the built binary shows no
  `libqt6keychain` dylib, and no Homebrew path for Qt — only the three Homebrew libs
  the build is meant to use, `opus`/`hidapi`/`libusb`).
- `QK4_TESTS_ONLY` configure/build path is unaffected (it returns before the vendored
  `add_subdirectory` is ever reached) — `test_radiosettings` (25/25) and
  `test_qrzprotocol` (20/20) pass against the same Qt 6.10.3.
- A standalone throwaway program exercising `QtKeychainSecureStore::store()` /
  `retrieve()` / `remove()` against a real login-session keychain round-tripped
  correctly (store → retrieve returns the same value → remove → retrieve returns
  `std::nullopt`). It ran unsigned, so it fell back to the file-based keychain rather
  than a code-signing-scoped one (`"no keychain access group entitlement"`) — expected
  for an ad hoc binary; the properly signed `QK4.app` should get the stronger
  code-signing-scoped behavior described above under "macOS Keychain is the one case
  that's actually different".

Not yet done, and outside this change's scope: the actual TLS-PSK connectivity check
(port 9204) Mike's build notes warn about — this work fixed the *build* pointing at
Homebrew Qt, but didn't independently re-verify a live K4 connection succeeds now.

## Open items before this reaches a release

1. Confirm on Windows and Linux CI that the vendored `third_party/qtkeychain` actually
   builds against whatever Qt those runners use, and that `QtKeychainSecureStore`
   round-trips against Credential Manager / Secret Service there — verified on macOS
   only so far. The vendoring approach should mean no vcpkg/apt packaging question to
   answer first (unlike relying on a system `qtkeychain` package), but that still wants
   confirming hands-on rather than assumed.
2. Decide, with Mike, whether WRL/QRZ logging ships on Windows/Linux before this lands in
   a release, or is withheld until it does.
3. CI implications: headless test runs (`QT_QPA_PLATFORM=offscreen` on self-hosted
   runners) must never exercise a real OS keychain — covered by `FakeSecureStore`, worth
   a once-over on each CI runner once this is in a PR.
