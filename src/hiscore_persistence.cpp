#include <srl_log.hpp>
#include <stdint.h>

#include <backup.hpp>

#include "attractmanager.h"
#include "hiscore_persistence.h"
#include "hiscore_persistence_format.h"

using namespace SRL::Backup;

namespace
{
unsigned char kBackupFileName[13] = "NOIZ2SAHS";
unsigned char kBackupComment[11] = "HISCORE";

static Device *gBackupDevice = nullptr;
static bool gBackupInitFailed = false;

/** @brief Returns whether the specified backup device is mounted. */
static bool isDeviceMounted(const BupDevice device)
{
  return Device::BupState[device].isMounted;
}

/** @brief Returns the singleton backup device wrapper, creating it on demand. */
static Device *getBackupDevice(bool allowInitialize)
{
  if (gBackupInitFailed)
  {
    return nullptr;
  }

  if (!allowInitialize)
  {
    return gBackupDevice;
  }

  if (gBackupDevice == nullptr)
  {
    gBackupDevice = new Device(kBackupFileName, kBackupComment, sizeof(HiScoreBackupData), English);
    if (gBackupDevice == nullptr)
    {
      gBackupInitFailed = true;
      SRL::Logger::LogWarning("[HISCORE] Failed to allocate backup device wrapper");
      return nullptr;
    }
    SRL::Logger::LogInfo("[HISCORE] BUP init=%d internal status=%d mounted=%d cartridge status=%d mounted=%d",
                         Device::Initialized ? 1 : 0,
                         Device::BupState[InternalMemoryBackup].Status, isDeviceMounted(InternalMemoryBackup) ? 1 : 0,
                         Device::BupState[CartridgeMemoryBackup].Status, isDeviceMounted(CartridgeMemoryBackup) ? 1 : 0);
  }

  return gBackupDevice;
}

/** @brief Attempts to load hi-score data from a specific backup device. */
static HiScoreLoadStatus tryLoadFromDevice(Device *device, const BupDevice bupDevice, HiScore *outHiScore)
{
  HiScoreBackupData data{};
  data.colorTheme = -1; // what a save without options leaves
  data.screenOrientation = -1;

  // BUP_Read writes the whole file into data, so a save of another size (another
  // format version) would overrun this stack buffer: check the size first. A save
  // from before the options (smaller) still holds the scores.
  const int32_t fileSize = Device::DirInfo(bupDevice, kBackupFileName);
  if (fileSize < 0)
  {
    return HiScoreLoadStatus::NotFound;
  }
  if (fileSize != (int32_t)sizeof(data) && fileSize != (int32_t)kHiScoreBackupSizeNoOptions)
  {
    SRL::Logger::LogWarning("[HISCORE] Ignoring save of %ld bytes on device=%d (expected %u)",
                            (long)fileSize, (int)bupDevice, (unsigned)sizeof(data));
    return HiScoreLoadStatus::InvalidData;
  }

  const int32_t readStatus = device->Read(bupDevice, kBackupFileName, (uint8_t *)&data);
  if (readStatus == NotFound)
  {
    return HiScoreLoadStatus::NotFound;
  }
  if (readStatus != Success)
  {
    return HiScoreLoadStatus::IoError;
  }

  if (!decodeHiScoreBackupData(&data, outHiScore))
  {
    SRL::Logger::LogWarning("[HISCORE] Invalid hi-score backup payload on device=%d", (int)bupDevice);
    return HiScoreLoadStatus::InvalidData;
  }

  SRL::Logger::LogInfo("[HISCORE] Loaded hi-score from device=%d", (int)bupDevice);
  return HiScoreLoadStatus::Loaded;
}

/** @brief Attempts to save hi-score data to a specific backup device. */
static HiScoreSaveStatus trySaveToDevice(Device *device, const BupDevice bupDevice, const HiScore *hiScore)
{
  HiScoreBackupData data{};
  encodeHiScoreBackupData(&data, hiScore);

  const int32_t saveStatus = device->Save(bupDevice, &data, true);
  if (saveStatus != Success)
  {
    SRL::Logger::LogWarning("[HISCORE] Save failed on device=%d status=%d", (int)bupDevice, (int)saveStatus);
    return HiScoreSaveStatus::IoError;
  }

  SRL::Logger::LogInfo("[HISCORE] Saved hi-score to device=%d", (int)bupDevice);
  return HiScoreSaveStatus::Saved;
}
} // namespace

/** @brief Loads the persistent hi-score record. */
HiScoreLoadStatus loadHiScorePersistence(HiScore *outHiScore)
{
  if (outHiScore == nullptr)
  {
    return HiScoreLoadStatus::InvalidData;
  }

  // Load can be the first persistence operation at boot, so allow lazy init.
  Device *device = getBackupDevice(true);
  if (device == nullptr)
  {
    return HiScoreLoadStatus::BackendUnavailable;
  }

  const BupDevice candidates[] = {InternalMemoryBackup, CartridgeMemoryBackup};

  bool hasMountedDevice = false;
  bool sawNotFound = false;
  for (const BupDevice candidate : candidates)
  {
    if (!isDeviceMounted(candidate))
    {
      continue;
    }

    hasMountedDevice = true;
    const HiScoreLoadStatus status = tryLoadFromDevice(device, candidate, outHiScore);
    if (status == HiScoreLoadStatus::Loaded)
    {
      return status;
    }
    if (status == HiScoreLoadStatus::NotFound)
    {
      sawNotFound = true;
      continue;
    }
    if (status == HiScoreLoadStatus::InvalidData)
    {
      return status;
    }
  }

  if (!hasMountedDevice)
  {
    return HiScoreLoadStatus::BackendUnavailable;
  }

  return sawNotFound ? HiScoreLoadStatus::NotFound : HiScoreLoadStatus::IoError;
}

/** @brief Saves the persistent hi-score record. */
HiScoreSaveStatus saveHiScorePersistence(const HiScore *hiScore)
{
  if (hiScore == nullptr)
  {
    return HiScoreSaveStatus::IoError;
  }

  Device *device = getBackupDevice(true);
  if (device == nullptr)
  {
    return HiScoreSaveStatus::BackendUnavailable;
  }

  // The BIOS leaves internal memory unformatted after its battery dies or is
  // replaced. Unformatted memory holds no readable saves, so formatting loses nothing.
  if (!isDeviceMounted(InternalMemoryBackup) && Device::BupState[InternalMemoryBackup].Status == Unformatted)
  {
    const bool formatted = device->Format(InternalMemoryBackup);
    SRL::Logger::LogWarning("[HISCORE] Internal backup memory was unformatted: format %s", formatted ? "OK" : "FAILED");
  }

  const BupDevice candidates[] = {InternalMemoryBackup, CartridgeMemoryBackup};

  bool hasMountedDevice = false;
  for (const BupDevice candidate : candidates)
  {
    if (!isDeviceMounted(candidate))
    {
      continue;
    }

    hasMountedDevice = true;
    if (trySaveToDevice(device, candidate, hiScore) == HiScoreSaveStatus::Saved)
    {
      return HiScoreSaveStatus::Saved;
    }
  }

  if (!hasMountedDevice)
  {
    SRL::Logger::LogWarning("[HISCORE] No backup device mounted: hi-score not saved");
    return HiScoreSaveStatus::BackendUnavailable;
  }
  return HiScoreSaveStatus::IoError;
}
