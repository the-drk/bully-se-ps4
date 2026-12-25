// Case-insensitive directory lookup with cached listings, so that a lookup does
// not reopen the directory every time (the PS4 runs out of descriptors).
//
// A cached name is checked against the disk before it is returned, and a name
// that is missing rescans only after Clear(): the title probes many files that
// do not exist, and each of those must stay cheap.
#pragma once
#ifndef _WIN32
#include <cctype>
#include <cstdint>
#include <dirent.h>
#include <map>
#include <mutex>
#include <string>
#include <sys/stat.h>

class DirCache
{
public:
    // The on-disk spelling of `name` inside `directory`.
    bool Find(const std::string& directory, const std::string& name, std::string& found)
    {
        const std::string key = Lower(name);
        std::lock_guard g(lock_);
        auto dir = dirs_.find(directory);
        if (dir != dirs_.end())
        {
            auto entry = dir->second.find(key);
            if (entry == dir->second.end()) return false;
            struct stat st{};
            if (::stat((directory + "/" + entry->second).c_str(), &st) == 0)
            {
                found = entry->second;
                return true;
            }
            dirs_.erase(dir);                    // deleted or renamed since the scan
        }
        DIR* handle = opendir(directory.c_str());
        if (!handle) return false;               // not cached: may succeed later
        std::map<std::string, std::string> entries;
        while (dirent* e = readdir(handle)) entries.emplace(Lower(e->d_name), e->d_name);
        closedir(handle);
        ++scans_;
        const auto& listed = dirs_[directory] = std::move(entries);
        auto entry = listed.find(key);
        if (entry == listed.end()) return false;
        found = entry->second;
        return true;
    }

    // Call after creating or removing anything.
    void Clear()
    {
        std::lock_guard g(lock_);
        dirs_.clear();
    }

    uint64_t Scans() const { return scans_; }

private:
    static std::string Lower(std::string s)
    {
        for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }

    std::mutex lock_;
    std::map<std::string, std::map<std::string, std::string>> dirs_;
    uint64_t scans_ = 0;
};
#endif
