/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "home_sysinfo_component.hpp"

#include "home_sysinfo_icons.h"
#include "ui.h"

#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

namespace {

constexpr uint32_t kRefreshMs = 2000;
constexpr uint32_t kIconColor = 0x9AA5B5;
constexpr uint32_t kValueColor = 0xEEF1F6;

// Calm white -> soft amber -> soft red as a reading goes from calm through warm
// to hot. For free memory the scale runs the other way (less is worse).
lv_color_t shade(double value, double calm, double warm, double hot)
{
    const lv_color_t white = lv_color_hex(kValueColor);
    const lv_color_t amber = lv_color_hex(0xF2C26B);
    const lv_color_t red = lv_color_hex(0xEE8676);
    const bool reversed = hot < calm;
    if (reversed) {
        value = -value;
        calm = -calm;
        warm = -warm;
        hot = -hot;
    }
    if (value <= calm) return white;
    if (value <= warm)
        return lv_color_mix(amber, white, static_cast<uint8_t>(255 * (value - calm) / (warm - calm)));
    const double t = value >= hot ? 1.0 : (value - warm) / (hot - warm);
    return lv_color_mix(red, amber, static_cast<uint8_t>(255 * t));
}

const lv_image_dsc_t *icon(const uint8_t *alpha, int width, int height, lv_image_dsc_t &dsc)
{
    if (!dsc.data) {
        dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        dsc.header.cf = LV_COLOR_FORMAT_A8;
        dsc.header.w = static_cast<uint32_t>(width);
        dsc.header.h = static_cast<uint32_t>(height);
        dsc.header.stride = static_cast<uint32_t>(width);
        dsc.data_size = static_cast<uint32_t>(width * height);
        dsc.data = alpha;
    }
    return &dsc;
}

lv_obj_t *make_icon(lv_obj_t *parent, const lv_image_dsc_t *src)
{
    lv_obj_t *image = lv_image_create(parent);
    if (!image) return nullptr;
    lv_image_set_src(image, src);
    // A8 images are drawn in the recolor colour.
    lv_obj_set_style_image_recolor(image, lv_color_hex(kIconColor), 0);
    lv_obj_set_style_image_recolor_opa(image, LV_OPA_COVER, 0);
    return image;
}

const lv_font_t *sysinfo_font()
{
    return launcher_fonts().get("Montserrat-Bold.ttf", 12, LV_FREETYPE_FONT_STYLE_BOLD);
}

lv_obj_t *make_group(lv_obj_t *parent)
{
    lv_obj_t *group = lv_obj_create(parent);
    if (!group) return nullptr;
    lv_obj_remove_style_all(group);
    lv_obj_set_size(group, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(group, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(group, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(group, 3, 0);
    lv_obj_clear_flag(group, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    return group;
}

lv_obj_t *make_label(lv_obj_t *parent, const char *text, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    if (!label) return nullptr;
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, sysinfo_font(), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    return label;
}

bool read_cpu_times(unsigned long long &busy, unsigned long long &total)
{
    std::ifstream in("/proc/stat");
    std::string cpu;
    unsigned long long user = 0, nice = 0, system = 0, idle = 0, iowait = 0, irq = 0, softirq = 0,
                       steal = 0;
    if (!(in >> cpu >> user >> nice >> system >> idle >> iowait >> irq >> softirq >> steal) ||
        cpu != "cpu")
        return false;
    const unsigned long long idle_all = idle + iowait;
    busy = user + nice + system + irq + softirq + steal;
    total = busy + idle_all;
    return true;
}

bool read_long(const char *path, long &value)
{
    std::ifstream in(path);
    return static_cast<bool>(in >> value);
}

bool read_mem_available_kb(long &value)
{
    std::ifstream in("/proc/meminfo");
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("MemAvailable:", 0) == 0) {
            std::istringstream fields(line.substr(13));
            return static_cast<bool>(fields >> value);
        }
    }
    return false;
}

} // namespace

HomeSysInfoComponent::HomeSysInfoComponent() : AppTopBarComponent("applaunch.sysinfo", 170)
{
}

HomeSysInfoComponent::~HomeSysInfoComponent()
{
    stop_timer();
    // The base destructor can't reach on_object_deleted(); unmount here so the
    // label pointers are cleared while this object is still complete.
    unmount();
}

void HomeSysInfoComponent::on_create(lv_obj_t *obj)
{
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(obj, 9, 0);

    namespace icons = home_sysinfo_icons;
    static lv_image_dsc_t cpu_icon{}, thermo_icon{}, ram_icon{};
    if (lv_obj_t *cpu = make_group(obj)) {
        make_icon(cpu, icon(icons::kCpuAlpha, icons::kCpuW, icons::kCpuH, cpu_icon));
        cpu_value_ = make_label(cpu, "--%", kValueColor);
    }
    if (lv_obj_t *temp = make_group(obj)) {
        make_icon(temp, icon(icons::kThermoAlpha, icons::kThermoW, icons::kThermoH, thermo_icon));
        temp_value_ = make_label(temp, "--\xC2\xB0", kValueColor);
    }
    if (lv_obj_t *ram = make_group(obj)) {
        make_icon(ram, icon(icons::kRamAlpha, icons::kRamW, icons::kRamH, ram_icon));
        ram_value_ = make_label(ram, "--M", kValueColor);
    }
}

void HomeSysInfoComponent::on_object_deleted()
{
    stop_timer();
    cpu_value_ = nullptr;
    temp_value_ = nullptr;
    ram_value_ = nullptr;
}

void HomeSysInfoComponent::activate()
{
    if (!timer_ && obj()) timer_ = lv_timer_create(timer_cb, kRefreshMs, this);
}

void HomeSysInfoComponent::deactivate()
{
    stop_timer();
}

void HomeSysInfoComponent::stop_timer()
{
    if (timer_) lv_timer_delete(timer_);
    timer_ = nullptr;
}

void HomeSysInfoComponent::timer_cb(lv_timer_t *timer)
{
    auto *self = static_cast<HomeSysInfoComponent *>(lv_timer_get_user_data(timer));
    if (self) self->refresh();
}

void HomeSysInfoComponent::refresh()
{
    char text[24];

    unsigned long long busy = 0, total = 0;
    if (cpu_value_ && read_cpu_times(busy, total)) {
        // Load since the previous sample; the first sample only sets the baseline.
        if (have_prev_ && total > prev_total_ && busy >= prev_busy_) {
            unsigned long long percent = (busy - prev_busy_) * 100 / (total - prev_total_);
            if (percent > 100) percent = 100;  // iowait can step backwards
            std::snprintf(text, sizeof(text), "%llu%%", percent);
            lv_label_set_text(cpu_value_, text);
            lv_obj_set_style_text_color(cpu_value_, shade(static_cast<double>(percent), 40, 70, 95), 0);
        }
        prev_busy_ = busy;
        prev_total_ = total;
        have_prev_ = true;
    }

    long millideg = 0;
    if (temp_value_ && read_long("/sys/class/thermal/thermal_zone0/temp", millideg)) {
        const long celsius = (millideg + 500) / 1000;
        std::snprintf(text, sizeof(text), "%ld\xC2\xB0", celsius);
        lv_label_set_text(temp_value_, text);
        lv_obj_set_style_text_color(temp_value_, shade(static_cast<double>(celsius), 55, 68, 80), 0);
    }

    long available_kb = 0;
    if (ram_value_ && read_mem_available_kb(available_kb)) {
        if (available_kb >= 1024L * 1024L)
            std::snprintf(text, sizeof(text), "%.1fG", available_kb / (1024.0 * 1024.0));
        else
            std::snprintf(text, sizeof(text), "%ldM", available_kb / 1024);
        lv_label_set_text(ram_value_, text);
        lv_obj_set_style_text_color(ram_value_, shade(available_kb / 1024.0, 80, 40, 20), 0);
    }
}

void launcher_install_home_sysinfo(AppPageRoot &page)
{
    AppTopBarComponent *info = page.add_top_bar_component(std::make_unique<HomeSysInfoComponent>());
    if (!info || !info->obj()) return;
    if (AppTopBarComponent *title = page.top_bar_component("cp0.title")) title->set_visible(false);
    // The custom slot sits between the (now hidden) title and Wi-Fi; let it take
    // the free width so Wi-Fi, time and battery stay on the right.
    if (lv_obj_t *slot = lv_obj_get_parent(info->obj())) lv_obj_set_flex_grow(slot, 1);
}
