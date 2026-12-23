#include "ps4/title_gate.h"

#include <cstdio>
#include <cstring>

namespace
{
    int failures = 0;

    void Check(bool ok, const char* what)
    {
        if (ok) return;
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

int main()
{
#if defined(BULLY_TITLE)
#if !defined(BULLY_PS4_BOOT)
    Check(false, "BULLY_PS4_BOOT must identify the Bully PS4 executable");
#endif
#if !defined(MW3_PS4_BOOT)
    Check(false, "shared runtime compatibility boot define must remain enabled");
#endif
    Check(std::strcmp(PS4_DATA_ROOT, "/data/bully-se-ps4") == 0, "Bully data root");
    Check(std::strcmp(PS4_LOG_NAME, "bully-boot.log") == 0, "Bully log name");
    Check(std::strcmp(PS4_APP_NAME, "bully_ps4_boot") == 0, "Bully app name");
    Check(std::strcmp(PS4_GAME_LABEL, "Bully SE") == 0, "Bully game label");
    Check(std::strcmp(PS4_THREAD_PREFIX, "bully") == 0, "Bully thread prefix");
#if defined(PS4_MW3_CAMPAIGN_HOOKS)
    Check(false, "PS4_MW3_CAMPAIGN_HOOKS must not be enabled for Bully SE");
#endif
#elif defined(WAW_TITLE)
    Check(std::strcmp(PS4_DATA_ROOT, "/data/waw-ps4") == 0, "WaW data root");
    Check(std::strcmp(PS4_LOG_NAME, "waw-boot.log") == 0, "WaW log name");
    Check(std::strcmp(PS4_APP_NAME, "waw_ps4_boot") == 0, "WaW app name");
#if defined(PS4_MW3_CAMPAIGN_HOOKS)
    Check(false, "PS4_MW3_CAMPAIGN_HOOKS must not be enabled for WaW");
#endif
#else
    Check(std::strcmp(PS4_DATA_ROOT, "/data/mw3-ps4") == 0, "MW3 data root");
    Check(std::strcmp(PS4_LOG_NAME, "mw3-boot.log") == 0, "MW3 log name");
#endif
    static const char path[] = PS4_DATA_ROOT "/" PS4_LOG_NAME;
    Check(std::strstr(path, PS4_LOG_NAME) != nullptr, "root and log name concatenate");
    if (failures) return 1;
    std::puts("ps4 title gate: ok");
    return 0;
}
