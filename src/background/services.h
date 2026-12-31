#pragma once

#include "auth/auth_service.h"
#include "schedule_handler/schedule_service.h"
#include "settings/settings_service.h"
#include "vault/key_store.h"

#include <string>

namespace scheduler::background {

/// @return Where to keep a file the app writes. On Android, Java names the app's private directory.
std::string data_path(const std::string& name);

/// @return The file the pending reminders are written to; see reminders::deliver().
std::string reminders_path();

/// What both the app and a background sync work with, read from the saved files.
/// Only one may exist at a time; see DataLock.
struct Services {
    /// Loads the saved schedule and settings. The session is not loaded.
    Services();

    Services(const Services&) = delete;
    Services& operator=(const Services&) = delete;

    scheduler::auth::AuthService auth;
    scheduler::vault::KeyStore keys;
    scheduler::schedule_handler::ScheduleService schedule;
    scheduler::settings::SettingsService settings;
};

}
