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

    if (handle_delete_key(elm))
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

// Hold D on the home screen to delete the selected app. While the prompt is
// open it owns the keyboard: Enter (on release, like launching) confirms, any
// other new key press cancels.
bool UILaunchPage::handle_delete_key(const struct key_item *item)
{
    static constexpr uint32_t kDeleteHoldMs = 600;
    const uint32_t code = item->semantic_key ? item->semantic_key : item->key_code;

    if (delete_prompt_) {
        if (code == KEY_ENTER || code == KEY_KPENTER) {
            if (item->key_state == KBD_KEY_RELEASED) {
                hide_delete_prompt();
                audio_play_enter();
                if (launch_) launch_->uninstall_selected_app();
            }
        } else if (item->key_state == KBD_KEY_PRESSED) {
            hide_delete_prompt();
        }
        return true;
    }

    if (item->key_code != KEY_D)
        return false;

    if (item->key_state == KBD_KEY_PRESSED) {
        delete_hold_since_ = lv_tick_get() | 1;
        delete_hold_fired_ = false;
    } else if (item->key_state == KBD_KEY_REPEATED) {
        if (delete_hold_since_ && !delete_hold_fired_ &&
            lv_tick_elaps(delete_hold_since_) >= kDeleteHoldMs) {
            delete_hold_fired_ = true;
            show_delete_prompt();
        }
    } else {
        if (delete_hold_since_ && !delete_hold_fired_) {
            if (lv_tick_elaps(delete_hold_since_) >= kDeleteHoldMs)
                show_delete_prompt();
            else
                launcher_toast().show("Hold D to delete an app");
        }
        delete_hold_since_ = 0;
        delete_hold_fired_ = false;
    }
    return true;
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
