#pragma once
// Auto-detect an Xbox 360 .iso in PS4_DATA_ROOT (/data/waw-ps4 or /data/mw3-ps4)
// and extract it into PS4_DATA_ROOT/game/ using the shared runtime installer
// before boot.
#include "title_gate.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace ps4iso
{
    inline constexpr const char* kMarkerName = ".iso-extracting";
    inline constexpr const char* kDefaultXex = "default.xex";

    enum class Status
    {
        AlreadyReady,
        Extracted,
        NoSource,
        Failed,
    };

    using ProgressReport = void (*)(const char* file, uint64_t done, uint64_t total, void* user);
    using TraceFn = void (*)(const char* message);
    using ExtractFn = bool (*)(const std::filesystem::path& isoPath,
                               const std::filesystem::path& gameDir,
                               std::string& error,
                               ProgressReport report,
                               void* user);

    inline bool HasIsoExtension(const std::filesystem::path& path)
    {
        std::string ext = path.extension().string();
        if (ext.size() != 4) return false;
        for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
        return ext == ".iso";
    }

    inline std::vector<std::filesystem::path> FindIsoCandidates(const std::filesystem::path& dataDir)
    {
        std::vector<std::filesystem::path> candidates;
        std::error_code ec;
        if (!std::filesystem::is_directory(dataDir, ec)) return candidates;
        for (const auto& entry : std::filesystem::directory_iterator(dataDir, ec))
        {
            if (ec) break;
            std::error_code entryEc;
            if (!entry.is_regular_file(entryEc) || entryEc) continue;
            if (HasIsoExtension(entry.path())) candidates.push_back(entry.path());
        }
        std::sort(candidates.begin(), candidates.end(),
                  [](const std::filesystem::path& a, const std::filesystem::path& b) {
                      return a.filename().string() < b.filename().string();
                  });
        return candidates;
    }

    inline std::filesystem::path FindDefaultXex(const std::filesystem::path& gameDir)
    {
        std::error_code ec;
        const auto direct = gameDir / kDefaultXex;
        if (std::filesystem::is_regular_file(direct, ec) && !ec) return direct;
        ec.clear();
        if (!std::filesystem::is_directory(gameDir, ec) || ec) return {};
        for (const auto& entry : std::filesystem::directory_iterator(gameDir, ec))
        {
            if (ec) break;
            std::error_code entryEc;
            if (!entry.is_regular_file(entryEc) || entryEc) continue;
            std::string name = entry.path().filename().string();
            if (name.size() != 11) continue;
            for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (name == kDefaultXex) return entry.path();
        }
        return {};
    }

    inline bool HasBullyWorldImg(const std::filesystem::path& gameDir)
    {
        std::error_code ec;
        if (!std::filesystem::is_directory(gameDir, ec) || ec) return false;
        auto findChildInsensitive = [](const std::filesystem::path& dir, const char* want) -> std::filesystem::path {
            std::error_code dec;
            const auto direct = dir / want;
            if (std::filesystem::exists(direct, dec) && !dec) return direct;
            dec.clear();
            if (!std::filesystem::is_directory(dir, dec) || dec) return {};
            const std::string wantLower = want;
            for (const auto& entry : std::filesystem::directory_iterator(dir, dec))
            {
                if (dec) break;
                std::string name = entry.path().filename().string();
                if (name.size() != wantLower.size()) continue;
                for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
                if (name == wantLower) return entry.path();
            }
            return {};
        };
        const auto streamDir = findChildInsensitive(gameDir, "stream");
        if (streamDir.empty()) return false;
        return !findChildInsensitive(streamDir, "world.img").empty();
    }

    inline bool NeedsExtraction(const std::filesystem::path& gameDir)
    {
        std::error_code ec;
        if (std::filesystem::exists(gameDir / kMarkerName, ec)) return true;
        if (FindDefaultXex(gameDir).empty()) return true;
#if defined(BULLY_TITLE)
        if (!HasBullyWorldImg(gameDir)) return true;
#endif
        return false;
    }

    inline void EmitTrace(TraceFn trace, const char* message)
    {
        if (trace && message) trace(message);
    }

    struct ProgressState
    {
        TraceFn trace = nullptr;
        int lastPercentBucket = -1;
        std::string lastFile;
    };

    inline void LogProgress(const char* file, uint64_t done, uint64_t total, void* user)
    {
        auto* state = static_cast<ProgressState*>(user);
        if (!state || !state->trace) return;
        const int percent = (total > 0) ? int((done * 100) / total) : 0;
        const int bucket = percent / 5;
        const std::string currentFile = file ? file : "";
        if (bucket == state->lastPercentBucket && currentFile == state->lastFile) return;
        state->lastPercentBucket = bucket;
        state->lastFile = currentFile;
        char line[320];
        if (total > 0)
        {
            std::snprintf(line, sizeof line, PS4_GAME_LABEL " ISO: extracting %d%% (%llu/%llu MiB) %s",
                          percent,
                          static_cast<unsigned long long>(done / (1024 * 1024)),
                          static_cast<unsigned long long>(total / (1024 * 1024)),
                          currentFile.c_str());
        }
        else if (!currentFile.empty())
        {
            std::snprintf(line, sizeof line, PS4_GAME_LABEL " ISO: preparing %s", currentFile.c_str());
        }
        else
        {
            std::snprintf(line, sizeof line, PS4_GAME_LABEL " ISO: scanning disc image");
        }
        state->trace(line);
    }

    inline Status EnsureGameExtracted(const std::filesystem::path& dataDir,
                                      const std::filesystem::path& gameDir,
                                      ExtractFn extract,
                                      TraceFn trace,
                                      std::string* errorOut = nullptr)
    {
        if (!NeedsExtraction(gameDir))
        {
            if (errorOut) errorOut->clear();
            return Status::AlreadyReady;
        }

        const auto candidates = FindIsoCandidates(dataDir);
        if (candidates.empty())
        {
            const std::string msg = PS4_GAME_LABEL " ISO: no extracted game in " + gameDir.string() +
                                    " and no .iso found in " + dataDir.string();
            EmitTrace(trace, msg.c_str());
            if (errorOut) *errorOut = msg;
            return Status::NoSource;
        }

        if (!extract)
        {
            const std::string msg = PS4_GAME_LABEL " ISO: extraction backend unavailable";
            EmitTrace(trace, msg.c_str());
            if (errorOut) *errorOut = msg;
            return Status::Failed;
        }

        std::error_code ec;
        std::filesystem::create_directories(gameDir, ec);
        if (ec)
        {
            const std::string msg = PS4_GAME_LABEL " ISO: cannot create " + gameDir.string() + ": " + ec.message();
            EmitTrace(trace, msg.c_str());
            if (errorOut) *errorOut = msg;
            return Status::Failed;
        }

        const auto markerPath = gameDir / kMarkerName;
        {
            std::ofstream marker(markerPath, std::ios::binary | std::ios::trunc);
            if (!marker)
            {
                const std::string msg = PS4_GAME_LABEL " ISO: cannot write marker " + markerPath.string();
                EmitTrace(trace, msg.c_str());
                if (errorOut) *errorOut = msg;
                return Status::Failed;
            }
        }

        std::string lastError;
        for (const auto& iso : candidates)
        {
            const std::string startMsg = PS4_GAME_LABEL " ISO: found " + iso.filename().string() + ", starting extraction";
            EmitTrace(trace, startMsg.c_str());
            ProgressState progress{trace, -1, {}};
            std::string error;
            if (extract(iso, gameDir, error, LogProgress, &progress))
            {
                std::filesystem::remove(markerPath, ec);
                const std::string doneMsg = PS4_GAME_LABEL " ISO: extraction complete from " + iso.filename().string();
                EmitTrace(trace, doneMsg.c_str());
                if (errorOut) errorOut->clear();
                return Status::Extracted;
            }
            lastError = error.empty() ? "extraction failed" : error;
            const std::string failMsg = PS4_GAME_LABEL " ISO: " + iso.filename().string() + " failed: " + lastError;
            EmitTrace(trace, failMsg.c_str());
        }

        if (errorOut) *errorOut = lastError;
        return Status::Failed;
    }
}
