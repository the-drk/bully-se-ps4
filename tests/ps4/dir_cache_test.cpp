#include "kernel/dir_cache.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <unistd.h>

int main()
{
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / ("dir-cache-" + std::to_string(::getpid()));
    fs::create_directories(root);
    std::ofstream(root / "Carnival.SEA") << "x";

    int failures = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) { std::printf("FAIL: %s\n", what); ++failures; }
    };
    DirCache cache;
    std::string found;
    check(cache.Find(root.string(), "CARNIVAL.sea", found) && found == "Carnival.SEA", "case-insensitive hit");
    for (int i = 0; i < 100; ++i) cache.Find(root.string(), "missing.sea", found);
    check(cache.Scans() == 1, "misses do not rescan");
    std::ofstream(root / "Save.bin") << "x";
    cache.Clear();
    check(cache.Find(root.string(), "save.BIN", found) && found == "Save.bin", "new file seen after Clear");
    fs::remove(root / "Save.bin");
    check(!cache.Find(root.string(), "save.bin", found), "deleted file is not reported");

    fs::remove_all(root);
    return failures != 0;
}
