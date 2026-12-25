// Host regression tests for PS4 ISO auto-detection and extraction flow.
#include "../../runtime/ps4/iso_extract_ps4.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    std::vector<std::string> g_traces;
    std::vector<std::string> g_attempted;
    std::string g_succeedOn;
    bool g_sawMarkerDuringExtract = false;

    void RecordTrace(const char* msg)
    {
        if (msg) g_traces.emplace_back(msg);
    }

    void WriteEmpty(const fs::path& path)
    {
        fs::create_directories(path.parent_path());
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        assert(out.good());
    }

    bool FakeExtract(const fs::path& iso,
                     const fs::path& gameDir,
                     std::string& error,
                     ps4iso::ProgressReport report,
                     void* user)
    {
        g_attempted.push_back(iso.filename().string());
        g_sawMarkerDuringExtract = fs::exists(gameDir / ps4iso::kMarkerName);
        if (report)
        {
            report("code_post_gfx.ff", 0, 100 * 1024 * 1024, user);
            report("code_post_gfx.ff", 5 * 1024 * 1024, 100 * 1024 * 1024, user);
            report("default.xex", 100 * 1024 * 1024, 100 * 1024 * 1024, user);
        }
        if (iso.filename().string() == g_succeedOn)
        {
            WriteEmpty(gameDir / ps4iso::kDefaultXex);
            return true;
        }
        error = "not a supported " PS4_GAME_LABEL " disc";
        return false;
    }

    void ResetState()
    {
        g_traces.clear();
        g_attempted.clear();
        g_succeedOn.clear();
        g_sawMarkerDuringExtract = false;
    }
}

int main()
{
    // Extension matching
    assert(ps4iso::HasIsoExtension("WAW.iso"));
    assert(ps4iso::HasIsoExtension("WAW.ISO"));
    assert(ps4iso::HasIsoExtension(PS4_DATA_ROOT "/Call of Duty.Iso"));
    assert(!ps4iso::HasIsoExtension("WAW.bin"));
    assert(!ps4iso::HasIsoExtension("WAW.iso.bak"));
    assert(!ps4iso::HasIsoExtension("WAW"));
    assert(!ps4iso::HasIsoExtension("iso"));

    const fs::path root = fs::temp_directory_path() / (std::string(PS4_THREAD_PREFIX) + "_ps4_iso_extract_test");
    std::error_code ec;
    fs::remove_all(root, ec);
    const fs::path dataDir = root / (std::string(PS4_THREAD_PREFIX) + "-ps4");
    const fs::path gameDir = dataDir / "game";
    fs::create_directories(dataDir);

    // 1. No game files and no ISO -> NoSource
    ResetState();
    {
        std::string err;
        assert(ps4iso::EnsureGameExtracted(dataDir, gameDir, FakeExtract, RecordTrace, &err) ==
               ps4iso::Status::NoSource);
        assert(!err.empty());
        assert(g_attempted.empty());
    }

    // 2. Candidate discovery ignores non-ISO files and subdirectories, sorts deterministically
    WriteEmpty(dataDir / "z_second.ISO");
    WriteEmpty(dataDir / "a_first.iso");
    WriteEmpty(dataDir / "notes.txt");
    fs::create_directories(dataDir / "subdir.iso");
    const auto found = ps4iso::FindIsoCandidates(dataDir);
    assert(found.size() == 2);
    assert(found[0].filename() == "a_first.iso");
    assert(found[1].filename() == "z_second.ISO");

    // 3. First candidate fails, second succeeds -> Extracted, marker removed
    ResetState();
    g_succeedOn = "z_second.ISO";
    {
        std::string err;
        assert(ps4iso::EnsureGameExtracted(dataDir, gameDir, FakeExtract, RecordTrace, &err) ==
               ps4iso::Status::Extracted);
        assert(err.empty());
        assert(g_sawMarkerDuringExtract);
        assert(g_attempted.size() == 2);
        assert(g_attempted[0] == "a_first.iso");
        assert(g_attempted[1] == "z_second.ISO");
        assert(!fs::exists(gameDir / ps4iso::kMarkerName));
        assert(fs::is_regular_file(gameDir / ps4iso::kDefaultXex));
        assert(!g_traces.empty());
    }

    // 4. Already extracted with no marker -> AlreadyReady without calling extractor
    ResetState();
#if defined(BULLY_TITLE)
    // Bully's extraction is complete only with its stream image in place.
    WriteEmpty(gameDir / "Stream" / "World.img");
#endif
    {
        std::string err;
        assert(ps4iso::EnsureGameExtracted(dataDir, gameDir, FakeExtract, RecordTrace, &err) ==
               ps4iso::Status::AlreadyReady);
        assert(err.empty());
        assert(g_attempted.empty());
    }

    // 5. Marker present even with default.xex -> resumes extraction
    ResetState();
    WriteEmpty(gameDir / ps4iso::kMarkerName);
    g_succeedOn = "a_first.iso";
    {
        std::string err;
        assert(ps4iso::EnsureGameExtracted(dataDir, gameDir, FakeExtract, RecordTrace, &err) ==
               ps4iso::Status::Extracted);
        assert(g_sawMarkerDuringExtract);
        assert(g_attempted.size() == 1);
        assert(g_attempted[0] == "a_first.iso");
        assert(!fs::exists(gameDir / ps4iso::kMarkerName));
    }

    // 6. All candidates fail -> Failed, marker kept for retry
    ResetState();
    fs::remove(gameDir / ps4iso::kDefaultXex);
    g_succeedOn = "nonexistent.iso";
    {
        std::string err;
        assert(ps4iso::EnsureGameExtracted(dataDir, gameDir, FakeExtract, RecordTrace, &err) ==
               ps4iso::Status::Failed);
        assert(!err.empty());
        assert(g_attempted.size() == 2);
        assert(fs::exists(gameDir / ps4iso::kMarkerName));
    }

    fs::remove_all(root, ec);
    return 0;
}
