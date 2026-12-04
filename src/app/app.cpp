/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "app.h"

#include "application_config.h"
#include "asset_manager.h"
#include "help_popup.h"
#include "i18n.h"
#include "keys.h"
#include "logger.h"
#include "linux_input.h"
#include "process_stats.h"
#include "screenshot_service.h"
#include "screen_manager.h"
#include "services.h"
#include "npc.h"
#include "roll_tables.h"
#include "settings.h"
#include "sound_player.h"
#include "base_viewmodel.h"
#include "theme.h"
#include "timer_alerts.h"
#include "toast.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

#if USE_DESKTOP
#include "desktop_simulator_frame.h"
#endif

#if !USE_DESKTOP
#if APP_USE_DRM
#include "src/drivers/display/drm/lv_linux_drm.h"
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"
#endif
#endif

#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE "/dev/fb0"
#endif

#ifndef APP_DRM_DEVICE
#define APP_DRM_DEVICE "/dev/dri/card0"
#endif

#ifndef APP_DRM_CONNECTOR_ID
#define APP_DRM_CONNECTOR_ID -1
#endif

#ifndef APP_CONFIG_FILE
#define APP_CONFIG_FILE "zerogm.conf"
#endif

namespace app {
namespace {

void quit_requested_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* running = static_cast<bool*>(lv_observer_get_user_data(observer));
    if (running && lv_subject_get_int(subject)) {
        *running = false;
    }
}

struct DarkModePersistence {
    std::string config_path;
    bool last_dark_mode;
};

// Per-user config folder. Versions before 1.0 used "template-app".
std::string config_path_in(const char* folder) {
    if (const char* xdg_config_home = std::getenv("XDG_CONFIG_HOME")) {
        const std::filesystem::path root(xdg_config_home);
        if (!root.empty() && root.is_absolute()) {
            return (root / folder / "zerogm.conf").string();
        }
    }
    if (const char* home = std::getenv(i18n::tr("HOME"))) {
        const std::filesystem::path root(home);
        if (!root.empty() && root.is_absolute()) {
            return (root / ".config" / folder / "zerogm.conf").string();
        }
    }
    return APP_CONFIG_FILE;
}

std::string writable_config_path() {
#if USE_DESKTOP
    return APP_CONFIG_FILE;
#else
    return config_path_in("zerogm");
#endif
}

// Where to read the theme from: the user's file, the one an older version
// wrote, or the system default.
std::string readable_config_path(const std::string& user_path) {
    std::error_code error;
    if (user_path != APP_CONFIG_FILE && std::filesystem::is_regular_file(user_path, error)) {
        return user_path;
    }
#if !USE_DESKTOP
    if (const auto legacy = config_path_in("template-app");
        legacy != APP_CONFIG_FILE && std::filesystem::is_regular_file(legacy, error)) {
        return legacy;
    }
#endif
    return APP_CONFIG_FILE;
}

void persist_dark_mode_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* persistence = static_cast<DarkModePersistence*>(lv_observer_get_user_data(observer));
    if (!persistence) {
        return;
    }
    const bool dark_mode = lv_subject_get_int(subject) != 0;
    if (dark_mode == persistence->last_dark_mode) {
        return;
    }
    persistence->last_dark_mode = dark_mode;

    ApplicationConfig config;
    config.dark_mode = dark_mode;
    std::string error;
    if (save_application_config(persistence->config_path, config, error)) {
        LOG_INFO("saved config: {} (dark_mode={})",
                 persistence->config_path,
                 config.dark_mode ? "yes" : "no");
    } else {
        LOG_WARN("failed to save config {}: {}", persistence->config_path, error);
    }
}

class ShortcutController {
public:
    ShortcutController(viewmodel::BaseViewModel& view_model, AssetManager& assets, ScreenManager& screens)
        : view_model_(view_model),
          screens_(screens),
          toast_(std::make_unique<view::widgets::Toast>(lv_layer_top(), view_model, assets)),
          help_popup_(std::make_unique<view::widgets::HelpPopup>(lv_layer_top(), view_model, assets)) {
        toast_->build();
        help_popup_->build();
        platform::set_global_key_listener(global_key_listener, this);
        platform::set_key_release_listener(key_release_listener, this);
    }

    ~ShortcutController() {
        platform::clear_key_release_listener(key_release_listener, this);
        platform::clear_global_key_listener(global_key_listener, this);
    }

    view::widgets::Toast& toast() { return *toast_; }

private:
    bool handle_key(uint32_t key, bool long_pressed) {
        if (key == platform::kKeyPrintScreen) {
            if (!long_pressed) {
                const auto result = platform::screenshot::capture_active_screen();
                if (result.success) {
                    LOG_INFO("screenshot saved: {}", result.path);
                    toast_->show_highlighted(i18n::tr("Saved to "),
                                             result.path,
                                             "",
                                             view::widgets::ToastTone::Success,
                                             5200,
                                             true);
                }
                else {
                    LOG_WARN("screenshot failed: {}", result.error);
                    toast_->show(i18n::tr("Screenshot failed: ") + result.error,
                                 view::widgets::ToastTone::Error,
                                 3200);
                }
            }
            return true;
        }

        if (key == platform::kKeyHelp) {
            if (!long_pressed) {
                toast_->hide();
                if (help_popup_->visible()) {
                    help_popup_->hide();
                }
                else if (auto* screen = screens_.active_screen()) {
                    help_popup_->show(screen->help_badge(), screen->help());
                }
            }
            return true;
        }

        if (help_popup_->visible()) {
            if (key == LV_KEY_ESC && !long_pressed) {
                help_popup_->hide();
            } else {
                help_popup_->handle_key(key);
            }
            return true;
        }

        // Hold ESC on the home launcher to quit.
        if (key == LV_KEY_ESC && long_pressed) {
            if (exit_armed_ && exit_key_pressed_ == key) {
                toast_->hide();
                view_model_.request_quit();
            }
            return true;
        }

        // Outside text entry, F/X/Z/C double as arrow keys.
        if (!screens_.text_entry_active()) {
            key = view::keys::navigation_alias(key);
        }

        // The active screen gets every other key first (text entry, lists...).
        if (screens_.handle_key(key, long_pressed)) {
            return true;
        }

        if (key == LV_KEY_ESC && !long_pressed) {
            exit_key_pressed_ = key;
            exit_armed_ = view_model_.is_home();
            if (exit_armed_) {
                toast_->show_persistent_highlighted(i18n::tr("Hold "),
                                                    "ESC",
                                                    i18n::tr(" to exit"),
                                                    view::widgets::ToastTone::Warning);
            }
            else {
                view_model_.go_home();
            }
            return true;
        }
        return false;
    }

    void handle_release(uint32_t key) {
        if (key != exit_key_pressed_) {
            return;
        }

        if (exit_armed_) {
            toast_->hide();
        }
        exit_key_pressed_ = 0;
        exit_armed_ = false;
    }

    static bool global_key_listener(uint32_t key,
                                    const char*,
                                    bool long_pressed,
                                    void* user_data) {
        auto* controller = static_cast<ShortcutController*>(user_data);
        return controller && controller->handle_key(key, long_pressed);
    }

    static void key_release_listener(uint32_t key, const char*, void* user_data) {
        auto* controller = static_cast<ShortcutController*>(user_data);
        if (controller) {
            controller->handle_release(key);
        }
    }

    viewmodel::BaseViewModel& view_model_;
    ScreenManager& screens_;
    std::unique_ptr<view::widgets::Toast> toast_;
    std::unique_ptr<view::widgets::HelpPopup> help_popup_;
    uint32_t exit_key_pressed_{0};
    bool exit_armed_{false};
};

void load_content(services::ContentLibrary& content, const AssetManager& assets, const services::DataStore& store) {
    services::register_core_schemas(content);
    model::rolltable::register_schema(content);
    model::npc::register_schema(content);
    if (const auto builtin = assets.resolve("data"); !builtin.empty()) {
        content.add_source(builtin);
    }
    content.add_source(store.root() / "content", true);

    const auto count = content.load();
    LOG_INFO("content: loaded {} files", count);
    for (const auto& issue : content.issues()) {
        LOG_WARN("content: {}", issue.to_string());
    }
}

#if !USE_DESKTOP
lv_display_t* init_device_display() {
#if APP_USE_DRM
    auto* display = lv_linux_drm_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_drm_set_file(display, APP_DRM_DEVICE, APP_DRM_CONNECTOR_ID) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

    platform::init_key_input(display);
    return display;
#else
    auto* display = lv_linux_fbdev_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_fbdev_set_file(display, APP_FRAMEBUFFER_DEVICE) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

    platform::init_key_input(display);
    return display;
#endif
}
#endif

} // namespace

int Application::run() {
    const auto started = std::chrono::steady_clock::now();
    const auto elapsed_ms = [started]() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started)
            .count();
    };
    logger::Logger::init();
    logger::Logger::set_tag("zerogm");

    lv_init();

    AssetManager assets;
    for (const auto& root : assets.roots()) {
        LOG_INFO("asset root: {}", root.string());
    }

    viewmodel::BaseViewModel view_model;
    const std::string user_config_path = writable_config_path();
    const std::string loaded_config_path = readable_config_path(user_config_path);

    ApplicationConfig config;
    std::string config_error;
    if (load_application_config(loaded_config_path, config, config_error)) {
        view_model.set_dark_mode(config.dark_mode);
        LOG_INFO("loaded config: {} (dark_mode={})",
                 loaded_config_path,
                 config.dark_mode ? "yes" : "no");
    } else {
        LOG_WARN("failed to load config {}: {}; using defaults", loaded_config_path, config_error);
    }

#if USE_DESKTOP
    DesktopSimulatorFrame simulator_frame(assets);
    auto* display = simulator_frame.display();
#else
    auto* display = init_device_display();
#endif
    if (!display) {
        LOG_ERROR("failed to initialize display");
        return 1;
    }

    auto* standard_font = assets.load_standard_font(14);
    view::apply_lvgl_theme(display,
                           view_model.is_dark_mode(),
                           standard_font ? standard_font : LV_FONT_DEFAULT);

#if USE_DESKTOP
    simulator_frame.bind_dark_mode(view_model.dark_mode_subject());
#endif

    LOG_INFO("startup: display ready at {} ms", elapsed_ms());

    services::Services app_services;
    LOG_INFO("data dir: {}", app_services.store.root().string());

    // The UI language is known before any screen or content is built.
    const auto app_settings = model::settings::load(app_services.store);
    i18n::set_language(i18n::language_from_id(app_settings.language));
    LOG_INFO("startup: ui language {}", i18n::language_id(i18n::language()));

    load_content(app_services.content, assets, app_services.store);
    LOG_INFO("startup: content loaded at {} ms", elapsed_ms());
    app_services.sound.set_player(make_sound_player());
    app_services.sound.set_effects_enabled(app_settings.roll_sound);

    // Load the timers before any screen can show them.
    TimerAlerts timer_alerts(view_model, assets, app_services);

    ScreenManager screen_manager(view_model, assets, app_services);
    screen_manager.start();
    ShortcutController shortcuts(view_model, assets, screen_manager);
    if (!app_services.content.issues().empty()) {
        const auto count = app_services.content.issues().size();
        shortcuts.toast().show(std::to_string(count) + (count == 1 ? i18n::tr(" content file has") : i18n::tr(" content files have")) +
                                   i18n::tr(" problems, see the log"),
                               view::widgets::ToastTone::Warning,
                               4000);
    }

    DarkModePersistence dark_mode_persistence{user_config_path, view_model.is_dark_mode()};
    auto* dark_mode_observer = lv_subject_add_observer(view_model.dark_mode_subject(),
                                                        persist_dark_mode_observer,
                                                        &dark_mode_persistence);

    // The first frame: the home screen is built and drawn.
    lv_timer_handler();
    lv_refr_now(display);
    LOG_INFO("startup: first frame at {} ms, rss {} KiB", elapsed_ms(), platform::resident_memory_kib());

    bool running = true;
    auto* quit_observer = lv_subject_add_observer(view_model.quit_requested_subject(),
                                                  quit_requested_observer,
                                                  &running);

    LOG_INFO("LVGL app started at {}x{}", lv_display_get_horizontal_resolution(display),
             lv_display_get_vertical_resolution(display));
    while (running
#if USE_DESKTOP
           && simulator_frame.process_events()
#endif
    ) {
        lv_timer_handler();
        lv_delay_ms(5);
    }

    if (quit_observer) {
        lv_observer_remove(quit_observer);
    }
    if (dark_mode_observer) {
        lv_observer_remove(dark_mode_observer);
    }

    return 0;
}

} // namespace app
