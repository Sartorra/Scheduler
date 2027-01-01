#include "settings.h"

#ifdef __ANDROID__
#include "android/jni.h"
#endif
#include "components/schedule/auto_sync.h"


#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <utility>

namespace scheduler::components {

SettingsController::SettingsController(slint::ComponentHandle<AppWindow> ui, scheduler::auth::AuthService& auth_service,
    ConfirmController& confirm, scheduler::vault::KeyStore& store, scheduler::reminders::ReminderService& reminders,
    scheduler::settings::SettingsService& settings, ScheduleController& schedule)
    : ui_(ui), auth_service_(auth_service), confirm_(confirm), store_(store), reminders_(reminders),
      settings_(settings), schedule_(schedule), items_(std::make_shared<slint::VectorModel<SettingItem>>()) {

    ui->set_settings(items_);
    show_settings();

    ui->on_logout_requested([this]() {
        log_out();
    });
    ui->on_signed_in([this]() {
        sign_in();
    });
    ui->on_settings_opened([this]() {
        show_settings();
        sync_settings();
    });
    ui->on_sync_now_requested([this]() {
        schedule_.refresh_current_day(scheduler::schedule_handler::SyncMode::Everything);
        sync_settings();
    });
    ui->on_setting_toggled([this](slint::SharedString key, bool on) {
        const std::string name(key);
        if (settings_.set(name, on)) {
            show_settings();
            settings_.notify(name);
            sync_settings();
        }
    });
    ui->on_setting_chosen([this](slint::SharedString key, int index) {
        const std::string name(key);
        for (const auto& setting : settings_.list()) {
            const auto& choices = setting.definition.choices;
            if (setting.definition.key != name || index < 0 || index >= static_cast<int>(choices.size())) {
                continue;
            }
            if (settings_.set_choice(name, choices[index].value)) {
                show_settings();
                settings_.notify(name);
                sync_settings();
            }
            return;
        }
    });
    ui->on_sync_settings_toggled([this](bool on) {
        settings_.set_sync_enabled(on);
        if (auto ui = ui_.lock()) {
            (*ui)->set_settings_error("");
        }
        sync_settings();
    });

    auth_service_.on_expired([this]() {
        slint::invoke_from_event_loop([this]() { report_expiry(); });
    });
    // It may have happened before now, or while the app was closed.
    slint::invoke_from_event_loop([this]() { report_expiry(); });

    timer_.start(slint::TimerMode::Repeated, std::chrono::minutes(15), [this]() {
        sync_settings();
    });

    settings_.on_change(kAutoSyncSetting, [this](bool) { update_token_timer(); });

    if (auth_service_.is_authenticated()) {
        sign_in();
    }
    if (token_timer_.running()) {
        check_token();
    }
}

void SettingsController::update_token_timer() {
    const bool wanted = settings_.get(kAutoSyncSetting) && auth_service_.current_session().authenticated;
    if (!wanted) {
        token_timer_.stop();
    } else if (!token_timer_.running()) {
        token_timer_.start(slint::TimerMode::Repeated, std::chrono::minutes(1), [this]() {
            check_token();
        });
    }
}

void SettingsController::check_token() {
#ifdef __ANDROID__
    // Only while the app is on screen; left behind, background sync is what checks.
    if (!scheduler::android::app_visible()) {
        return;
    }
#endif
    // A token ended early must be noticed before it expires: after that it looks
    // like any other expired one, and the saved login would replace it.
    std::thread([this]() {
        auth_service_.check_session();
    }).detach();
}

void SettingsController::show_settings() {
    auto ui = ui_.lock();
    if (!ui) {
        return;
    }
    const auto settings = settings_.list();
    for (std::size_t i = 0; i < settings.size(); ++i) {
        const auto& [definition, value, choice, shown] = settings[i];
        SettingItem item;
        item.key = slint::SharedString(definition.key);
        item.category = slint::SharedString(definition.category);
        item.label = slint::SharedString(definition.label);
        item.detail = slint::SharedString(definition.detail);
        item.value = value;
        item.shown = shown;
        std::vector<slint::SharedString> names;
        for (std::size_t c = 0; c < definition.choices.size(); ++c) {
            names.emplace_back(definition.choices[c].label);
            if (definition.choices[c].value == choice) {
                item.choice = static_cast<int>(c);
            }
        }
        item.choices = std::make_shared<slint::VectorModel<slint::SharedString>>(std::move(names));
        // Rows are updated in place, so a switch holding the focus isn't replaced.
        if (i < items_->row_count()) {
            items_->set_row_data(i, item);
        } else {
            items_->push_back(item);
        }
    }
    (*ui)->set_sync_settings(settings_.sync_enabled());
}

void SettingsController::notify(const std::vector<std::string>& keys) {
    for (const auto& key : keys) {
        settings_.notify(key);
    }
}

void SettingsController::sign_in() {
    if (!auth_service_.is_authenticated()) {
        return;
    }
    const auto changed = settings_.use_account(auth_service_.current_session().username);
    update_token_timer();
    show_settings();
    notify(changed);
    sync_settings();
}

void SettingsController::sync_settings() {
    std::thread([this]() {
        const auto result = settings_.sync();

        slint::invoke_from_event_loop([this, result]() {
            auto ui = ui_.lock();
            if (!ui || !(*ui)->get_is_authenticated()) {
                return;
            }
            (*ui)->set_settings_error(slint::SharedString(result.error));
            show_settings();
            notify(result.changed);
        });
    }).detach();
}

void SettingsController::report_expiry() {
    // Asked first: logging out forgets it.
    if (!auth_service_.take_expired() || auth_service_.is_authenticated()) {
        return;
    }
    log_out();
    if (auto ui = ui_.lock()) {
        (*ui)->invoke_show_session_expired();
    }
}

void SettingsController::log_out() {
    auth_service_.logout();
    const auto changed = settings_.reset();
    update_token_timer();
    store_.forget();
    reminders_.clear();
    confirm_.dismiss();
    schedule_.reset_draft();

    if (auto ui = ui_.lock()) {
        (*ui)->set_is_authenticated(false);
        (*ui)->set_current_username("");
        (*ui)->set_schedule_items(std::make_shared<slint::VectorModel<ScheduleItem>>());
        (*ui)->set_is_pushing(false);
        (*ui)->set_push_error("");
        (*ui)->set_is_saving(false);
        (*ui)->invoke_close_entry();
        (*ui)->invoke_close_pin();
        (*ui)->invoke_close_sessions();
        (*ui)->set_pin("");
        (*ui)->set_pin_confirmation("");
        (*ui)->set_no_pin(false);
        (*ui)->set_edit_title("");
        (*ui)->set_edit_date({});
        (*ui)->set_edit_start(-1);
        (*ui)->set_edit_end(-1);
        (*ui)->set_edit_location("");
        (*ui)->set_edit_all_day(false);
        (*ui)->set_edit_zone("");
        (*ui)->set_edit_hint("");
        (*ui)->set_edit_error("");
        (*ui)->set_is_entry_busy(false);
        (*ui)->set_settings_error("");
    }
    show_settings();
    notify(changed);
}

}
