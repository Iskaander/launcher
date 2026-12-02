/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "ui_launch_page.h"

#include "hal_lvgl_bsp.h"
#include "launch.h"
#include "launcher_toast.h"
#include "input_keys.h"
#include "keyboard_input.h"
#include "sample_log.h"

#include <string>

#undef SLOGI
#define SLOGI(...) do { } while (0)

namespace {

// ============================================================
// audio
// ============================================================

static void audio_play_switch(void)
{
    cp0_signal_audio_api({"SystemSoundPlay", "1"}, nullptr);
}

static void audio_play_enter(void)
{
    cp0_signal_audio_api({"SystemSoundPlay", "2"}, nullptr);
}

static uint32_t fzxc_to_arrow(uint32_t key)
{
    switch (key)
    {
    case KEY_F:
        return KEY_UP;

    case KEY_X:
        return KEY_DOWN;

    case KEY_Z:
        return KEY_LEFT;

    case KEY_C:
        return KEY_RIGHT;

    default:
        return key;
    }
}

static UILaunchPage *page_from_event(lv_event_t *event)
{
    return event ? static_cast<UILaunchPage *>(lv_event_get_user_data(event)) : nullptr;
}

} // namespace

void UILaunchPage::handle_home_key(lv_event_t *event)
{
    if (!event)
        return;

    struct key_item *elm = static_cast<struct key_item *>(lv_event_get_param(event));
    if (!elm)
        return;

    /* Text editors own printable keys, including F/X/Z/C.  This callback is
     * installed on the active screen, so it must not let those events leak
     * into launcher navigation while an editor has selected text context. */
    if (elm->input_context == KBD_INPUT_CONTEXT_TEXT ||
        cp0_keyboard_get_input_context() == KBD_INPUT_CONTEXT_TEXT) {
        return;
    }

    if (handle_popup_key(elm))
        return;

    uint32_t code = elm->semantic_key ? elm->semantic_key : fzxc_to_arrow(elm->key_code);

    SLOGI("[LAUNCHER] main_key_switch raw=%u->code=%u state=%s sym=%s",
           elm->key_code,
           code,
           kbd_state_name(elm->key_state),
           elm->sym_name);

    if (elm->key_state)
    {
        switch (code)
        {
        case KEY_G:
            audio_play_switch();
            toggle_home_layout();
            break;

        case KEY_UP:
            if (grid_mode_) {
                audio_play_switch();
                move_grid_selection(-1, 0);
            }
            break;

        case KEY_DOWN:
            if (grid_mode_) {
                audio_play_switch();
                move_grid_selection(1, 0);
            }
            break;

        case KEY_LEFT:
            if (grid_mode_) {
                audio_play_switch();
                move_grid_selection(0, -1);
            } else if (navigation_.keyboard_navigation_enabled()) {
                audio_play_switch();
                switch_right();
            }
            break;

        case KEY_RIGHT:
            if (grid_mode_) {
                audio_play_switch();
                move_grid_selection(0, 1);
            } else if (navigation_.keyboard_navigation_enabled()) {
                audio_play_switch();
                switch_left();
            }
            break;

        default:
            break;
        }
    }
    else if (code == KEY_ENTER)
    {
        audio_play_enter();
        launch_selected_app();
    }
}

// Hold D on the home screen to delete the selected app, hold S to pick the sort
// order. While a popup is open it owns the keyboard: Enter (on release, like
// launching) confirms, up/down move in the sort list, any other new key press
// cancels.
bool UILaunchPage::handle_popup_key(const struct key_item *item)
{
    static constexpr uint32_t kHoldMs = 600;
    const uint32_t code = item->semantic_key ? item->semantic_key : fzxc_to_arrow(item->key_code);
    const bool enter = code == KEY_ENTER || code == KEY_KPENTER;

    // An Enter pressed inside a popup must not launch an app on release if the
    // popup was closed by another key meanwhile.
    if (!popup_ && enter) {
        if (item->key_state == KBD_KEY_RELEASED && swallow_enter_release_) {
            swallow_enter_release_ = false;
            return true;
        }
        swallow_enter_release_ = false;
    }

    if (popup_) {
        if (enter) {
            if (item->key_state != KBD_KEY_RELEASED) {
                swallow_enter_release_ = true;
                return true;
            }
            if (!swallow_enter_release_)
                return true;  // the release of an Enter pressed before the popup opened
            swallow_enter_release_ = false;
            const HomePopup kind = popup_kind_;
            const int choice = sort_cursor_;
            const std::string file = delete_file_;
            const std::string name = delete_name_;
            hide_popup();
            audio_play_enter();
            if (!launch_)
                return true;
            if (kind == HomePopup::Delete) {
                launch_->uninstall_app(file, name);
            } else if (kind == HomePopup::Sort) {
                const auto mode = static_cast<HomeSortMode>(choice);
                // Re-sorting rebuilds every tile and takes a moment: draw the
                // screen without the popup first so it doesn't look stuck.
                lv_refr_now(nullptr);
                launch_->set_home_sort_mode(mode);
                launcher_toast().show((std::string("Sorted: ") + home_sort_mode_label(mode)).c_str());
            }
            return true;
        }
        if (item->key_state == KBD_KEY_RELEASED)
            return true;
        if (popup_kind_ == HomePopup::Sort && (code == KEY_UP || code == KEY_DOWN)) {
            const int count = static_cast<int>(kHomeSortModeCount);
            sort_cursor_ = (sort_cursor_ + (code == KEY_DOWN ? 1 : -1) + count) % count;
            audio_play_switch();
            update_sort_menu();
            return true;
        }
        if (item->key_state == KBD_KEY_PRESSED)
            hide_popup();
        return true;
    }

    if (item->key_code != KEY_D && item->key_code != KEY_S)
        return false;

    if (item->key_state == KBD_KEY_PRESSED) {
        if (item->mods)  // Ctrl+Alt+S and friends are global shortcuts, not ours
            return false;
        hold_key_ = item->key_code;
        hold_since_ = lv_tick_get() | 1;
        hold_fired_ = false;
        return true;
    }
    if (item->key_code != hold_key_ || !hold_since_)
        return true;
    if (item->key_state == KBD_KEY_REPEATED) {
        if (!hold_fired_ && lv_tick_elaps(hold_since_) >= kHoldMs) {
            hold_fired_ = true;
            open_hold_popup(hold_key_);
        }
        return true;
    }
    // Released.
    if (!hold_fired_) {
        if (lv_tick_elaps(hold_since_) >= kHoldMs)
            open_hold_popup(hold_key_);
        else
            launcher_toast().show(hold_key_ == KEY_D ? "Hold D to delete an app" : "Hold S to sort apps");
    }
    hold_key_ = 0;
    hold_since_ = 0;
    hold_fired_ = false;
    return true;
}

void UILaunchPage::open_hold_popup(uint32_t key_code)
{
    if (key_code == KEY_D)
        show_delete_prompt();
    else if (key_code == KEY_S)
        show_sort_menu();
}

void UILaunchPage::on_left_arrow_clicked(lv_event_t *event) noexcept
{
    try {
        if (UILaunchPage *self = page_from_event(event)) self->switch_right();
    } catch (...) {
    }
}

void UILaunchPage::on_right_arrow_clicked(lv_event_t *event) noexcept
{
    try {
        if (UILaunchPage *self = page_from_event(event)) self->switch_left();
    } catch (...) {
    }
}

void UILaunchPage::on_app_clicked(lv_event_t *event) noexcept
{
    try {
        if (UILaunchPage *self = page_from_event(event)) self->launch_selected_app();
    } catch (...) {
    }
}

void UILaunchPage::on_home_key(lv_event_t *event) noexcept
{
    try {
        if (UILaunchPage *self = page_from_event(event)) self->handle_home_key(event);
    } catch (...) {
    }
}
