#include "backup.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "aim/common/collections.h"
#include "aim/common/times.h"

namespace aim {
namespace {

struct BackupDate {
  std::string date;
  int date_num;
};

struct ExistingBackupWithDate {
  ExistingBackup backup;
  int date_num;
};

bool SortDates(const BackupDate& lhs, const BackupDate& rhs) {
  return lhs.date_num < rhs.date_num;
}

bool SortExistingBackups(const ExistingBackupWithDate& lhs, const ExistingBackupWithDate& rhs) {
  if (lhs.date_num != rhs.date_num) {
    return lhs.date_num < rhs.date_num;
  }
  return lhs.backup.path < rhs.backup.path;
}

}  // namespace

SimpleBackupActions GetSimpleBackupActions(const std::vector<std::string>& existing_backups,
                                           const BackupOptions& options,
                                           const std::string& now_date) {
  if (VectorContains(existing_backups, now_date)) {
    // Backup for today exists. Don't do anything.
    return {};
  }
  if (options.backup_every_n_days <= 0 || options.max_backups <= 0) {
    // Not supported
    return {};
  }

  int now = IsoDateToEpochDays(now_date);
  if (now <= 0) {
    return {};
  }

  if (existing_backups.empty()) {
    SimpleBackupActions actions;
    actions.make_new_backup = true;
    return actions;
  }

  std::vector<BackupDate> existing_dates;
  existing_dates.reserve(existing_backups.size());
  for (const std::string& val : existing_backups) {
    BackupDate d;
    d.date = val;
    d.date_num = IsoDateToEpochDays(val);
    existing_dates.push_back(std::move(d));
  }

  absl::c_sort(existing_dates, &SortDates);

  int most_recent_backup = existing_dates.back().date_num;
  int most_recent_backup_age = now - most_recent_backup;

  if (most_recent_backup_age < options.backup_every_n_days) {
    // Too soon to make a new backup. Do nothing.
    return {};
  }

  // Making a new backup. See how many of old backups we should drop.
  SimpleBackupActions actions;
  actions.make_new_backup = true;

  int target_backups_size = options.max_backups - 1;  // Minus the new backup we are making.
  int num_to_delete = static_cast<int>(existing_dates.size()) - target_backups_size;
  if (num_to_delete <= 0) {
    return actions;
  }

  for (int i = 0; i < num_to_delete && i < static_cast<int>(existing_dates.size()); ++i) {
    actions.delete_backups.push_back(existing_dates[i].date);
  }

  return actions;
}

std::optional<std::string> ParseDateFromBackupName(const std::string& backup_name,
                                                   const std::string& prefix) {
  if (!backup_name.starts_with(prefix)) {
    return {};
  }

  constexpr size_t kDateLen = 10;
  if (backup_name.size() < prefix.size() + kDateLen) {
    return {};
  }

  std::string date = backup_name.substr(prefix.size(), kDateLen);
  int date_num = IsoDateToEpochDays(date);
  if (date_num > 0) {
    return date;
  }
  return {};
}

std::vector<ExistingBackup> GetExistingBackups(const std::filesystem::path& backup_dir,
                                               const std::string& name_prefix) {
  std::vector<ExistingBackup> backups;
  std::error_code ec;
  if (!std::filesystem::exists(backup_dir, ec) || ec) {
    return backups;
  }
  if (!std::filesystem::is_directory(backup_dir, ec) || ec) {
    return backups;
  }

  std::filesystem::directory_iterator it(backup_dir, ec);
  if (ec) {
    return backups;
  }
  for (std::filesystem::directory_iterator end; it != end; it.increment(ec)) {
    if (ec) {
      break;
    }
    const auto& entry = *it;
    std::error_code entry_ec;
    if (!entry.is_regular_file(entry_ec) || entry_ec) {
      continue;
    }
    auto u8 = entry.path().filename().u8string();
    std::string filename(reinterpret_cast<const char*>(u8.data()), u8.size());
    auto maybe_date = ParseDateFromBackupName(filename, name_prefix);
    if (maybe_date) {
      ExistingBackup backup;
      backup.path = entry.path();
      backup.date = *maybe_date;
      backups.push_back(std::move(backup));
    }
  }
  return backups;
}

BackupActions GetBackupActions(const std::filesystem::path& backup_dir,
                               const std::string& name_prefix,
                               const BackupOptions& options,
                               const std::string& now_date) {
  if (options.backup_every_n_days <= 0 || options.max_backups <= 0) {
    return {};
  }

  int now = IsoDateToEpochDays(now_date);
  if (now <= 0) {
    return {};
  }

  std::vector<ExistingBackup> existing_backups = GetExistingBackups(backup_dir, name_prefix);
  if (existing_backups.empty()) {
    BackupActions actions;
    actions.make_new_backup = true;
    return actions;
  }

  std::vector<ExistingBackupWithDate> dated_backups;
  dated_backups.reserve(existing_backups.size());
  for (ExistingBackup& backup : existing_backups) {
    if (backup.date == now_date) {
      // Backup for today exists. Don't do anything.
      return {};
    }
    int date_num = IsoDateToEpochDays(backup.date);
    dated_backups.push_back(ExistingBackupWithDate{std::move(backup), date_num});
  }

  absl::c_sort(dated_backups, &SortExistingBackups);

  int most_recent_backup = dated_backups.back().date_num;
  int most_recent_backup_age = now - most_recent_backup;
  if (most_recent_backup_age < options.backup_every_n_days) {
    // Too soon to make a new backup. Do nothing.
    return {};
  }

  BackupActions actions;
  actions.make_new_backup = true;

  int target_backups_size = options.max_backups - 1;  // Minus the new backup we are making.
  int num_to_delete = static_cast<int>(dated_backups.size()) - target_backups_size;
  if (num_to_delete <= 0) {
    return actions;
  }

  for (int i = 0; i < num_to_delete && i < static_cast<int>(dated_backups.size()); ++i) {
    actions.delete_backups.push_back(dated_backups[i].backup.path);
  }

  return actions;
}

std::string GetNowBackupDate() {
  absl::TimeZone tz = absl::LocalTimeZone();
  return EpochSecondsToIsoDate(GetNowEpochSeconds(), tz);
}

}  // namespace aim
