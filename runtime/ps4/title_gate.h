#pragma once
// Which game a PS4 package is, as compile-time facts the PS4 sources share.
//
// Modern Warfare 3 is the default and keeps its original strings and paths
// byte for byte. World at War (WAW_TITLE, which is built on top of MW3_TITLE
// like the other ports) gets a data folder, log name and label of its own so
// the two packages can be installed side by side without sharing caches,
// saves or logs.
//
// PS4_MW3_CAMPAIGN_HOOKS marks code that is tied to Modern Warfare 3's
// campaign executable by guest address (the health-light leaf, the sound
// alias/source-voice hooks, the XMA reload/shot taps). WAW_TITLE defines
// MW3_TITLE too, so the old `defined(MW3_TITLE) && !defined(MW3_TITLE_MP)`
// test is not enough: a World at War build would have hooked MW3's addresses
// in a different executable.
#if defined(BULLY_TITLE)
#define PS4_DATA_ROOT "/data/bully-se-ps4"
#define PS4_LOG_NAME "bully-boot.log"
#define PS4_APP_NAME "bully_ps4_boot"
#define PS4_GAME_LABEL "Bully SE"
#define PS4_THREAD_PREFIX "bully"
#elif defined(WAW_TITLE)
#define PS4_DATA_ROOT "/data/waw-ps4"
#define PS4_LOG_NAME "waw-boot.log"
#define PS4_APP_NAME "waw_ps4_boot"
#define PS4_GAME_LABEL "WaW"
#define PS4_THREAD_PREFIX "waw"
#else
#define PS4_DATA_ROOT "/data/mw3-ps4"
#define PS4_LOG_NAME "mw3-boot.log"
#define PS4_APP_NAME "mw3_ps4_boot"
#define PS4_GAME_LABEL "MW3"
#define PS4_THREAD_PREFIX "mw3"
#endif

#if defined(MW3_TITLE) && !defined(MW3_TITLE_MP) && !defined(WAW_TITLE) && !defined(BULLY_TITLE) && defined(MW3_PS4_BOOT)
#define PS4_MW3_CAMPAIGN_HOOKS 1
#endif
