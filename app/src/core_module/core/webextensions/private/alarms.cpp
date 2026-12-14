#include <core/webextensions/private/alarms.h>
#include <core/webextensions/runtime_impl.h>
#include <common/src/dispatch.h>
#include <common/src/cast.h>
#include <common/src/file_system.h>
#include <common/src/log.h>

#include <rfl/json.hpp>

#include <cctype>
#include <fstream>
#include <sstream>

namespace WebExtensions {

namespace {

struct AlarmsFile {
    std::string extension_id;
    std::vector<v2::AlarmStorage> alarms;
};

std::string
file_name_for(const std::string& extension_id)
{
    std::string name;
    for(const char c : extension_id) {
        name += std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' ? c : '_';
    }
    return name + ".json";
}

constexpr double listener_wait_ms = 1000;
constexpr int max_listener_waits = 60;

} // namespace

void
AlarmsImpl::set_profile_world(
    std::weak_ptr<orion::bridge::ProfileWorld> profile_world)
{
    m_profile_world = profile_world;
    // The runtime is still being built here; load once it has its
    // extensions.
    dispatch(orion::on_main_thread(), [profile_world]() {
        auto world = profile_world.lock();
        auto* runtime = world ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime()) : nullptr;
        if(!runtime) return;
        runtime->when_ready([profile_world]() {
            auto world = profile_world.lock();
            auto* runtime = world ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime()) : nullptr;
            if(runtime) static_cast<AlarmsImpl*>(runtime)->load();
        });
    });
}

std::optional<std::filesystem::path>
AlarmsImpl::storage_directory() const
{
    auto world = m_profile_world.lock();
    if(!world || world->private_mode() == orion::PrivateMode::yes) return std::nullopt;
    return std::filesystem::path(orion::get_data_directory_path(world->core_api().app_id().c_str(),
        {"extension-alarms", std::to_string(world->profile_id().value)}));
}

void
AlarmsImpl::load()
{
    if(m_loaded) return;
    m_loaded = true;
    const auto directory = storage_directory();
    if(!directory) return;
    std::error_code ec;
    if(!std::filesystem::is_directory(*directory, ec)) return;
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    updateNowTime();
    for(const auto& entry : std::filesystem::directory_iterator(*directory, ec)) {
        if(entry.path().extension() != ".json") continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        auto file = rfl::json::read<AlarmsFile>(text.str());
        if(!file) {
            orion::log_warning("alarms: cannot read %s", entry.path().string().c_str());
            continue;
        }
        // Alarms of an extension that is gone stay on disk until it is
        // installed again or the profile is removed.
        if(!runtime->extension_for_id(orion::ExtensionId(file->extension_id))) continue;
        ExtensionAlarms& extension_alarms = m_extensions_alarms_map[file->extension_id];
        for(const auto& stored : file->alarms) {
            // An alarm created since startup wins over the stored one.
            if(extension_alarms.alarms.count(stored.name)) continue;
            auto alarm = std::make_shared<AlarmImpl>();
            static_cast<v2::AlarmStorage&>(*alarm) = stored;
            alarm->extension_id = file->extension_id;
            alarm->valid = true;
            // A missed alarm fires once now, as in Chrome; the timer waits
            // for the extension's onAlarm listener.
            alarm->scheduledTime = std::max(alarm->scheduledTime, static_cast<double>(m_now.count()));
            extension_alarms.alarms[stored.name] = alarm;
        }
    }
    scheduleTimer();
}

void
AlarmsImpl::save(const std::string& extension_id)
{
    const auto directory = storage_directory();
    if(!directory) return;
    AlarmsFile file{.extension_id = extension_id, .alarms = {}};
    if(auto it = m_extensions_alarms_map.find(extension_id); it != m_extensions_alarms_map.end()) {
        for(const auto& [name, alarm] : it->second.alarms) {
            if(alarm->valid && alarm->persistAcrossSessions) {
                file.alarms.push_back(static_cast<const v2::AlarmStorage&>(*alarm));
            }
        }
    }
    const std::filesystem::path path = *directory / file_name_for(extension_id);
    std::error_code ec;
    if(file.alarms.empty()) {
        std::filesystem::remove(path, ec);
        return;
    }
    if(orion::ensure_parent_directories(path)) {
        orion::log_warning("alarms: cannot create %s", directory->string().c_str());
        return;
    }
    // Write then rename, so a crash never leaves a half-written file.
    const std::filesystem::path temporary = path.string() + ".tmp";
    {
        std::ofstream out(temporary, std::ios::trunc);
        out << rfl::json::write(file);
        if(!out.good()) {
            orion::log_warning("alarms: cannot write %s", temporary.string().c_str());
            return;
        }
    }
    std::filesystem::rename(temporary, path, ec);
    if(ec) orion::log_warning("alarms: cannot replace %s", path.string().c_str());
}

void
AlarmsImpl::clear(v2::Promise<bool> promise, const std::string* name)
{
    load(); // stored alarms first, so this call sees and changes them
    const std::string& extension_id = promise.extension_id();
    ExtensionAlarms& extension_alarms = m_extensions_alarms_map[extension_id];
    auto it = extension_alarms.alarms.find(name ? *name : "");
    if(it == extension_alarms.alarms.end()) {
        promise.resolve(false);
        return;
    }
    it->second->valid = false;
    extension_alarms.alarms.erase(it);
    save(extension_id);
    promise.resolve(true);
}

void
AlarmsImpl::clearAll(v2::Promise<bool> promise)
{
    load(); // stored alarms first, so this call sees and changes them
    const std::string& extension_id = promise.extension_id();
    ExtensionAlarms& extension_alarms = m_extensions_alarms_map[extension_id];
    for(auto& [name, alarm] : extension_alarms.alarms) {
        alarm->valid = false;
    }
    m_extensions_alarms_map.erase(extension_id);
    save(extension_id);
    promise.resolve(true);
}

void
AlarmsImpl::create(
    v2::Promise<void> promise, const std::string* name, const v2::AlarmCreateInfo& alarm_info)
{
    load(); // stored alarms first, so this call sees and changes them
    if(alarm_info.when && alarm_info.delayInMinutes) {
        promise.reject("AlarmCreateInfo cannot contain both when and delayInMinutes");
        return;
    }

    updateNowTime();
    double scheduled_time = 0;
    if(alarm_info.when) {
        scheduled_time = *alarm_info.when;
    }
    else if(alarm_info.delayInMinutes) {
        scheduled_time = m_now.count() + *alarm_info.delayInMinutes * 60.0 * 1000.0;
    }
    else if(alarm_info.periodInMinutes) {
        scheduled_time = m_now.count() + *alarm_info.periodInMinutes * 60.0 * 1000.0;
    }
    else {
        promise.reject("AlarmCreateInfo requires when, delayInMinutes, or periodInMinutes");
        return;
    }

    const std::string& extension_id = promise.extension_id();
    ExtensionAlarms& extension_alarms = m_extensions_alarms_map[extension_id];
    const std::string alarm_name = name ? *name : "";
    auto& alarm = *(extension_alarms.alarms[alarm_name] = std::make_shared<AlarmImpl>());
    alarm.extension_id = extension_id;
    alarm.name = alarm_name;
    alarm.scheduledTime = scheduled_time;
    if(alarm_info.periodInMinutes) {
        alarm.periodInMinutes = *alarm_info.periodInMinutes;
    }
    alarm.persistAcrossSessions = alarm_info.persistAcrossSessions
        ? *alarm_info.persistAcrossSessions
        : true;
    alarm.valid = true;
    scheduleTimer();
    save(extension_id);
    promise.resolve();
}

void
AlarmsImpl::get(v2::Promise<v2::Alarm> promise, const std::string* name)
{
    load(); // stored alarms first, so this call sees and changes them
    const std::string& extension_id = promise.extension_id();
    ExtensionAlarms& extension_alarms = m_extensions_alarms_map[extension_id];
    auto it = extension_alarms.alarms.find(name ? *name : "");
    if(it == extension_alarms.alarms.end()) {
        promise.resolve();
        return;
    }
    const v2::Alarm alarm = v2::from_storage(*it->second);
    promise.resolve(alarm);
}

void
AlarmsImpl::getAll(v2::Promise<std::vector<v2::Alarm>> promise)
{
    load(); // stored alarms first, so this call sees and changes them
    const std::string& extension_id = promise.extension_id();
    std::vector<v2::Alarm> alarms;
    ExtensionAlarms& extension_alarms = m_extensions_alarms_map[extension_id];
    for(const auto& [name, alarm] : extension_alarms.alarms) {
        alarms.push_back(v2::from_storage(*alarm));
    }
    promise.resolve(alarms);
}

void
AlarmsImpl::triggerAlarm(const std::shared_ptr<AlarmImpl>& alarm)
{
    // alarm is null when the weak_ptr timer hint outlived the alarm
    // (cleared/erased before the timer fired).
    if(!alarm) {
        return;
    }
    if(alarm->valid && alarm->scheduled) {
        const v2::Alarm alarm_view = v2::from_storage(*alarm);
        onAlarm.notify_extension(alarm->extension_id, alarm_view);
        if(alarm->periodInMinutes) {
            alarm->scheduledTime = m_now.count() + *alarm->periodInMinutes * 60.0 * 1000.0;
        }
        else {
            alarm->valid = false;
        }
    }
    alarm->scheduled = false;
}

void
AlarmsImpl::pruneAlarms()
{
    ExtensionsAlarmMap extensions_alarms_map;
    for(auto& [extension_id, extension_alarms] : m_extensions_alarms_map) {
        Alarms alarms;
        for(const auto& [name, alarm] : extension_alarms.alarms) {
            if(!alarm->valid) {
                continue;
            }
            alarms[name] = alarm;
        }
        if(!alarms.empty()) {
            extensions_alarms_map[extension_id].alarms = alarms;
        }
    }
    m_extensions_alarms_map = extensions_alarms_map;
}

void
AlarmsImpl::scheduleTimer()
{
    std::shared_ptr<AlarmImpl> earliestAlarm;
    for(const auto& [extension_id, extension_alarms] : m_extensions_alarms_map) {
        for(const auto& [name, alarm] : extension_alarms.alarms) {
            if(!alarm->valid) {
                continue;
            }
            if(!earliestAlarm || alarm->scheduledTime < earliestAlarm->scheduledTime) {
                earliestAlarm = alarm;
            }
        }
    }
    if(!earliestAlarm || earliestAlarm->scheduled) {
        return;
    }
    double waitFor = earliestAlarm->scheduledTime - m_now.count();
    waitFor = std::max(0.0, waitFor);
    earliestAlarm->scheduled = true;
    std::weak_ptr<AlarmImpl> hint = earliestAlarm;
    auto profile_world = m_profile_world;
    dispatch(orion::on_main_thread(), orion::after(std::chrono::milliseconds((int64_t)waitFor)), [profile_world, hint]() {
        auto world = profile_world.lock();
        std::shared_ptr<AlarmImpl> alarm = hint.lock();
        if(!alarm) return;
        auto* runtime = world
            ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
            : nullptr;
        if(!runtime) return;
        auto* alarms = static_cast<AlarmsImpl*>(runtime);
        alarms->updateNowTime();
        // After startup the background script may not have added its
        // onAlarm listener yet (alarms restored from disk are due at once).
        // Wait for it, up to a minute, instead of firing into the void.
        const bool has_listener = alarms->onAlarm.count_extension_if(alarm->extension_id,
            [](orion::bridge::WebViewBridge&, const auto&) { return true; }) > 0;
        if(!has_listener && alarm->valid && alarm->listener_waits < max_listener_waits) {
            ++alarm->listener_waits;
            alarm->scheduled = false;
            alarm->scheduledTime = alarms->m_now.count() + listener_wait_ms;
            alarms->scheduleTimer();
            return;
        }
        alarm->listener_waits = 0;
        alarms->triggerAlarm(alarm);
        alarms->pruneAlarms();
        alarms->save(alarm->extension_id);
        alarms->scheduleTimer();
    });
}

void
AlarmsImpl::updateNowTime()
{
    m_now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch());
}

} // namespace WebExtensions
