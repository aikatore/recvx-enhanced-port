/* TEST_ENV(getenv("...")): a test aid's environment variable that would weaken a player's game (co-op without encryption,
   another update or BioRand server). Built in unless -DRECVX_TEST_OVERRIDES=OFF, as CI's release builds are; there it is
   always unset. (Android: the app takes no variables from outside unless it is a debug build, RecvxActivity.java.) */
#pragma once
#ifdef RECVX_TEST_OVERRIDES
#define TEST_ENV(value) (value)
#else
#define TEST_ENV(value) ((const char*)0)
#endif
