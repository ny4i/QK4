#include "securestore.h"

// Linked into the test binaries instead of securestore_qtkeychain.cpp, so they never build or link
// QtKeychain and can never reach a real OS keychain (see securestore.h). Any suite that touches
// RadioSettings gets an empty in-memory store; one that needs to look inside it installs its own
// with RadioSettings::installSecureStoreForTesting() (see test_radiosettings.cpp).
std::unique_ptr<SecureStore> defaultSecureStore() {
    return std::make_unique<FakeSecureStore>();
}
