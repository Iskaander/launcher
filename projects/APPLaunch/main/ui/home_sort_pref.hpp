/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <cstddef>

// Order of installed apps on the home screen. Built-in and product apps always
// come first in their fixed order; this only orders the apps after them.
enum class HomeSortMode
{
    NameAsc,
    NameDesc,
    Newest,
    Oldest,  // install order, the stock behaviour and the default
};

constexpr std::size_t kHomeSortModeCount = 4;

HomeSortMode home_sort_mode_load();
void home_sort_mode_save(HomeSortMode mode);
const char *home_sort_mode_label(HomeSortMode mode);
