/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "home_sort_pref.hpp"

#include <cstdlib>
#include <fstream>
#include <string>
#include <sys/stat.h>

namespace {

struct ModeName
{
    HomeSortMode mode;
    const char *token;
    const char *label;
};

constexpr ModeName kModes[kHomeSortModeCount] = {
    {HomeSortMode::NameAsc, "name_asc", "Name A-Z"},
    {HomeSortMode::NameDesc, "name_desc", "Name Z-A"},
    {HomeSortMode::Newest, "newest", "Newest first"},
    {HomeSortMode::Oldest, "oldest", "Oldest first"},
};

std::string pref_dir()
{
    const char *home = std::getenv("HOME");
    return (home && home[0]) ? std::string(home) + "/.config/applaunch" : std::string();
}

} // namespace

HomeSortMode home_sort_mode_load()
{
    const std::string dir = pref_dir();
    if (dir.empty()) return HomeSortMode::Oldest;
    std::ifstream in(dir + "/home_sort");
    std::string token;
    if (in >> token) {
        for (const ModeName &entry : kModes)
            if (token == entry.token) return entry.mode;
    }
    return HomeSortMode::Oldest;
}

void home_sort_mode_save(HomeSortMode mode)
{
    const std::string dir = pref_dir();
    if (dir.empty()) return;
    mkdir(dir.c_str(), 0755);
    std::ofstream out(dir + "/home_sort", std::ios::trunc);
    for (const ModeName &entry : kModes)
        if (entry.mode == mode && out) out << entry.token << "\n";
}

const char *home_sort_mode_label(HomeSortMode mode)
{
    for (const ModeName &entry : kModes)
        if (entry.mode == mode) return entry.label;
    return "";
}
