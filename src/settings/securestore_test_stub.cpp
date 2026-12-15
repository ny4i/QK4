#include "securestore.h"

#include <QtGlobal>

// Linked into the test binaries instead of securestore_qtkeychain.cpp, so they never need
// to build or link QtKeychain (see securestore.h). Never actually reached: every test
// calls RadioSettings::installSecureStoreForTesting() before the singleton is first
// constructed, so this default is never consulted.
std::unique_ptr<SecureStore> defaultSecureStore() {
    qFatal("defaultSecureStore() stub reached in a test binary - a test touched "
           "RadioSettings::instance() before calling installSecureStoreForTesting()");
}
