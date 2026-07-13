#include <gtest/gtest.h>

// This entire file only builds under env:native_history (see platformio.ini:
// env:native excludes this directory via test_ignore). Its only job is to
// prove the ENABLE_MESSAGE_HISTORY/ENABLE_ADVERT_RECONCILIATION gating
// mechanism itself actually works end to end -- a compile-time #error is a
// much stronger check than a runtime #ifdef assertion, since it fails the
// build (not just a test) if either flag is ever missing from this env.
#if !defined(ENABLE_MESSAGE_HISTORY)
#error "env:native_history must define ENABLE_MESSAGE_HISTORY"
#endif
#if !defined(ENABLE_ADVERT_RECONCILIATION)
#error "env:native_history must define ENABLE_ADVERT_RECONCILIATION"
#endif

TEST(FeatureFlag, MessageHistoryAndAdvertReconciliationAreEnabledInThisEnv) {
  // Reaching this line at all is the proof (see the #error guards above);
  // this assertion just makes the test suite report something concrete.
  SUCCEED();
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
