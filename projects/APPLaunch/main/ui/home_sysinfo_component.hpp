/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "ui_app_page.hpp"

// Top-bar component for the home screen: CPU load, CPU temperature and free
// memory, refreshed every 2 s while the top bar is active.
class HomeSysInfoComponent final : public AppTopBarComponent
{
public:
    HomeSysInfoComponent();
    ~HomeSysInfoComponent() override;
    void activate() override;
    void deactivate() override;
    void refresh() override;

protected:
    void on_create(lv_obj_t *obj) override;
    void on_object_deleted() override;

private:
    static void timer_cb(lv_timer_t *timer);
    void stop_timer();

    lv_obj_t *cpu_value_ = nullptr;
    lv_obj_t *temp_value_ = nullptr;
    lv_obj_t *ram_value_ = nullptr;
    lv_timer_t *timer_ = nullptr;
    unsigned long long prev_busy_ = 0;
    unsigned long long prev_total_ = 0;
    bool have_prev_ = false;
};

// Replaces the home page title with HomeSysInfoComponent. Wi-Fi, time and
// battery stay on the right.
void launcher_install_home_sysinfo(AppPageRoot &page);
