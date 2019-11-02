/* -*- Mode: C++; tab-width: 2; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

/* PluginFinder.cpp - manages finding plugins on disk, and keeping plugin
 * lists in the host updated. */

#include "PluginFinder.h"

#include "nsIFile.h"
#include "nsISimpleEnumerator.h"
#include "nsXULAppAPI.h"
#include "nsIXULRuntime.h"
#if defined(XP_MACOSX)
#  include "nsILocalFileMac.h"
#endif
#include "nsIWritablePropertyBag2.h"

#include "mozilla/ClearOnShutdown.h"
#include "mozilla/Preferences.h"
#include "mozilla/Result.h"
#include "mozilla/ResultExtensions.h"

#include "nscore.h"
#include "prio.h"

#include "nsAppDirectoryServiceDefs.h"
#include "nsDirectoryServiceDefs.h"
#include "nsPluginDirServiceProvider.h"
#include "nsPluginHost.h"
#include "nsPluginLogging.h"
#include "nsPluginManifestLineReader.h"
#include "nsPrintfCString.h"
#include "nsUnicharUtils.h"
#include "nsThreadUtils.h"
#include "xpcpublic.h"


using namespace mozilla;

static const char* kPluginRegistryVersion = "0.19";

StaticRefPtr<nsIFile> sPluginRegFile;

#define kPluginRegistryFilename NS_LITERAL_CSTRING("pluginreg.dat")

#define NS_ITERATIVE_UNREF_LIST(type_, list_, mNext_) \
  {                                                   \
    while (list_) {                                   \
      type_ temp = list_->mNext_;                     \
      list_->mNext_ = nullptr;                        \
      list_ = temp;                                   \
    }                                                 \
  }

/* to cope with short read */
/* we should probably put this into a global library now that this is the second
   time we need this. */
static int32_t busy_beaver_PR_Read(PRFileDesc* fd, void* start, int32_t len) {
  int n;
  int32_t remaining = len;

  while (remaining > 0) {
    n = PR_Read(fd, start, remaining);
    if (n < 0) {
      /* may want to repeat if errno == EINTR */
      if ((len - remaining) == 0)  // no octet is ever read
        return -1;
      break;
    }
    remaining -= n;
    char* cp = (char*)start;
    cp += n;
    start = cp;
  }
  return len - remaining;
}

NS_IMPL_ISUPPORTS0(nsInvalidPluginTag)

nsInvalidPluginTag::nsInvalidPluginTag(const char* aFullPath,
                                       int64_t aLastModifiedTime)
    : mFullPath(aFullPath),
      mLastModifiedTime(aLastModifiedTime),
      mSeen(false) {}

nsInvalidPluginTag::~nsInvalidPluginTag() = default;

// flat file reg funcs
static bool ReadSectionHeader(nsPluginManifestLineReader& reader,
                              const char* token) {
  do {
    if (*reader.LinePtr() == '[') {
      char* p = reader.LinePtr() + (reader.LineLength() - 1);
      if (*p != ']') break;
      *p = 0;

      char* values[1];
      if (1 != reader.ParseLine(values, 1)) break;
      // ignore the leading '['
      if (PL_strcmp(values[0] + 1, token)) {
        break;  // it's wrong token
      }
      return true;
    }
  } while (reader.NextLine());
  return false;
}

nsPluginTag* PluginFinder::FirstPluginWithPath(const nsCString& path) {
  for (nsPluginTag* tag = mPlugins; tag; tag = tag->mNext) {
    if (tag->mFullPath.Equals(path)) {
      return tag;
    }
  }
  return nullptr;
}

NS_IMPL_ISUPPORTS(PluginFinder, nsIRunnable, nsIAsyncShutdownBlocker)

// nsIAsyncShutdownBlocker
nsresult PluginFinder::GetName(nsAString& aName) {
  aName.AssignLiteral("PluginFinder: finding plugins to load");
  return NS_OK;
}

NS_IMETHODIMP PluginFinder::BlockShutdown(
    nsIAsyncShutdownClient* aBarrierClient) {
  // Finding plugins isn't interruptable, but we can attempt to prevent loading
  // the plugins in nsPluginHost.
  mShutdown = true;
  return NS_OK;
}

NS_IMETHODIMP PluginFinder::GetState(nsIPropertyBag** aBagOut) {
  MOZ_ASSERT(aBagOut);
  nsCOMPtr<nsIWritablePropertyBag2> propertyBag =
      do_CreateInstance("@mozilla.org/hash-property-bag;1");

  if (NS_WARN_IF(!propertyBag)) {
    return NS_ERROR_OUT_OF_MEMORY;
  }
  propertyBag->SetPropertyAsBool(NS_LITERAL_STRING("Finding"),
                                 !mFinishedFinding);
  propertyBag->SetPropertyAsBool(NS_LITERAL_STRING("CreatingList"),
                                 mCreateList);
  propertyBag->SetPropertyAsBool(NS_LITERAL_STRING("HavePlugins"), !!mPlugins);
  propertyBag.forget(aBagOut);
  return NS_OK;
}

PluginFinder::PluginFinder()
    : mCreateList(false),
      mPluginsChanged(false),
      mFinishedFinding(false),
      mCalledOnMainthread(false),  // overwritten from Run()
      mShutdown(false) {}

nsresult PluginFinder::DoFullSearch(const FoundPluginCallback& aCallback) {
  MOZ_ASSERT(XRE_IsParentProcess() && NS_IsMainThread());
  mCreateList = true;
  mFoundPluginCallback = std::move(aCallback);

  nsresult rv = EnsurePluginReg();
  // We pass this back to the caller, and ignore all other errors.
  if (rv == NS_ERROR_NOT_AVAILABLE) {
    return rv;
  }

  // Figure out plugin directories:
  MOZ_TRY(DeterminePluginDirs());
  // If we're only interested in flash, provide an initial update from
  // cache. We'll do a scan async, away from the main thread, and if
  // there are updates then we'll pass them in.
  // Don't do a blocklist check until we're done scanning,
  // as the version might change anyway.
  nsTArray<mozilla::Pair<bool, RefPtr<nsPluginTag>>> arr;
  mFoundPluginCallback(!!mPlugins, mPlugins, arr);
  // We've passed ownership of the flash plugin to the host, so make sure
  // we don't accidentally try to use it when we leave the mainthread.
  mPlugins = nullptr;
  return NS_OK;
}

nsresult PluginFinder::HavePluginsChanged(
    const PluginChangeCallback& aCallback) {
  MOZ_ASSERT(XRE_IsParentProcess() && NS_IsMainThread());
  mChangeCallback = std::move(aCallback);

  nsresult rv = EnsurePluginReg();
  // We pass this back to the caller, and ignore all other errors.
  if (rv == NS_ERROR_NOT_AVAILABLE) {
    return rv;
  }

  // Figure out plugin directories:
  MOZ_TRY(DeterminePluginDirs());
  return NS_OK;
}

nsresult PluginFinder::Run() {
  if (!mFinishedFinding) {
    mCalledOnMainthread = NS_IsMainThread();
    mFinishedFinding = true;
    FindPlugins();  // Will call WritePluginInfo()
    if (!mCalledOnMainthread) {
      return NS_DispatchToMainThread(this);
    }
  }
  
  MOZ_ASSERT(NS_IsMainThread());
  if (!mShutdown) {
    if (mCreateList) {
      mFoundPluginCallback(mPluginsChanged, mPlugins, mPluginBlocklistRequests);
    } else {
      mChangeCallback(mPluginsChanged);
    }
  }

  // The host will adopt these plugin tag instances when given them,
  // so we should delete our references.
  mPlugins = nullptr;  // Don't iterate over these as the host needs them.
  NS_ITERATIVE_UNREF_LIST(RefPtr<nsInvalidPluginTag>, mInvalidPlugins, mNext);
  NS_ITERATIVE_UNREF_LIST(RefPtr<nsPluginTag>, mCachedPlugins, mNext);

  // We need to tell the host we're done. We're on the main thread,
  // but we could still be in the process of creating the pluginhost,
  // if we were called synchronously. In that case, the host is
  // responsible for cleaning us up, as we can't tell it to do so.
  // So if we were called *async*, tell the host we're done:
  if (mCreateList && !mCalledOnMainthread) {
    RefPtr<nsPluginHost> host = nsPluginHost::GetInst();
    host->FindingFinished();
  }
  return NS_OK;
}

namespace {

int64_t GetPluginLastModifiedTime(const nsCOMPtr<nsIFile>& localfile) {
  PRTime fileModTime = 0;

#if defined(XP_MACOSX)
  // On OS X the date of a bundle's "contents" (i.e. of its Info.plist file)
  // is a much better guide to when it was last modified than the date of
  // its package directory.  See bug 313700.
  nsCOMPtr<nsILocalFileMac> localFileMac = do_QueryInterface(localfile);
  if (localFileMac) {
    localFileMac->GetBundleContentsLastModifiedTime(&fileModTime);
  } else {
    localfile->GetLastModifiedTime(&fileModTime);
  }
#else
  localfile->GetLastModifiedTime(&fileModTime);
#endif

  return fileModTime;
}

struct CompareFilesByTime {
  bool LessThan(const nsCOMPtr<nsIFile>& a, const nsCOMPtr<nsIFile>& b) const {
    return GetPluginLastModifiedTime(a) < GetPluginLastModifiedTime(b);
  }

  bool Equals(const nsCOMPtr<nsIFile>& a, const nsCOMPtr<nsIFile>& b) const {
    return GetPluginLastModifiedTime(a) == GetPluginLastModifiedTime(b);
  }
};

}  // namespace

bool PluginFinder::ShouldAddPlugin(const nsPluginInfo& info) {
  return false;
}

nsresult PluginFinder::ScanPluginsDirectory(nsIFile* pluginsDir,
                                            bool* aPluginsChanged) {
  MOZ_ASSERT(XRE_IsParentProcess());

  NS_ENSURE_ARG_POINTER(aPluginsChanged);
  nsresult rv;

  *aPluginsChanged = false;

#ifdef PLUGIN_LOGGING
  nsAutoCString dirPath;
  pluginsDir->GetNativePath(dirPath);
  PLUGIN_LOG(PLUGIN_LOG_BASIC,
  ("PluginFinder::ScanPluginsDirectory dir=%s\n", dirPath.get()));
#endif

  nsCOMPtr<nsISimpleEnumerator> iter;
  rv = pluginsDir->GetDirectoryEntries(getter_AddRefs(iter));
  if (NS_FAILED(rv))
    return rv;

  AutoTArray<nsCOMPtr<nsIFile>, 6> pluginFiles;

  bool hasMore;
  while (NS_SUCCEEDED(iter->HasMoreElements(&hasMore)) && hasMore) {
    nsCOMPtr<nsISupports> supports;
    rv = iter->GetNext(getter_AddRefs(supports));
    if (NS_FAILED(rv))
      continue;
    nsCOMPtr<nsIFile> dirEntry(do_QueryInterface(supports, &rv));
    if (NS_FAILED(rv))
      continue;

    // Sun's JRE 1.3.1 plugin must have symbolic links resolved or else it'll crash.
    // See bug 197855.
    dirEntry->Normalize();

    if (nsPluginsDir::IsPluginFile(dirEntry)) {
      pluginFiles.AppendElement(dirEntry);
    }
  }

  pluginFiles.Sort(CompareFilesByTime());

  for (int32_t i = (pluginFiles.Length() - 1); i >= 0; i--) {
    nsCOMPtr<nsIFile>& localfile = pluginFiles[i];

    nsString utf16FilePath;
    rv = localfile->GetPath(utf16FilePath);
    if (NS_FAILED(rv))
      continue;

    const int64_t fileModTime = GetPluginLastModifiedTime(localfile);

    // Look for it in our cache
    NS_ConvertUTF16toUTF8 filePath(utf16FilePath);
    RefPtr<nsPluginTag> pluginTag;
    RemoveCachedPluginsInfo(filePath.get(), getter_AddRefs(pluginTag));

    bool seenBefore = false;

    if (pluginTag) {
      seenBefore = true;
      // If plugin changed, delete cachedPluginTag and don't use cache
      if (fileModTime != pluginTag->mLastModifiedTime) {
        // Plugins has changed. Don't use cached plugin info.
        pluginTag = nullptr;

        // plugin file changed, flag this fact
        *aPluginsChanged = true;
      }

      // If we're not creating a list and we already know something changed then
      // we're done.
      if (!mCreateList) {
        if (*aPluginsChanged) {
          return NS_OK;
        }
        continue;
      }
    }

    bool isKnownInvalidPlugin = false;
    for (RefPtr<nsInvalidPluginTag> invalidPlugins = mInvalidPlugins;
         invalidPlugins; invalidPlugins = invalidPlugins->mNext) {
      // If already marked as invalid, ignore it
      if (invalidPlugins->mFullPath.Equals(filePath.get()) &&
          invalidPlugins->mLastModifiedTime == fileModTime) {
        if (mCreateList) {
          invalidPlugins->mSeen = true;
        }
        isKnownInvalidPlugin = true;
        break;
      }
    }
    if (isKnownInvalidPlugin) {
      continue;
    }

    // if it is not found in cache info list or has been changed, create a new one
    if (!pluginTag) {
      nsPluginFile pluginFile(localfile);

      // create a tag describing this plugin.
      PRLibrary *library = nullptr;
      nsPluginInfo info;
      memset(&info, 0, sizeof(info));

      // if we don't have mime type don't proceed, this is not a plugin
      RefPtr<nsInvalidPluginTag> invalidTag = new nsInvalidPluginTag(filePath.get(),
                                                                       fileModTime);
      pluginFile.FreePluginInfo(info);

      if (mCreateList) {
        invalidTag->mSeen = true;
      }
      invalidTag->mNext = mInvalidPlugins;
      if (mInvalidPlugins) {
        mInvalidPlugins->mPrev = invalidTag;
      }
      mInvalidPlugins = invalidTag;

      // Mark aPluginsChanged so pluginreg is rewritten
      *aPluginsChanged = true;
      continue;
    }

    // do it if we still want it
    if (!seenBefore) {
      // We have a valid new plugin so report that plugins have changed.
      *aPluginsChanged = true;
    }

    // Don't add the same plugin again if it hasn't changed
    if (nsPluginTag* duplicate = FirstPluginWithPath(pluginTag->mFullPath)) {
      if (pluginTag->mLastModifiedTime == duplicate->mLastModifiedTime) {
        continue;
      }
    }

    // If we're not creating a plugin list, simply looking for changes,
    // then we're done.
    if (!mCreateList) {
      return NS_OK;
    }

    pluginTag->mNext = mPlugins;
    mPlugins = pluginTag;
  }

  return NS_OK;
}

// if mCreateList is false we will just scan for plugins
// and see if any changes have been made to the plugins.
// This is needed in ReloadPlugins to prevent possible recursive reloads
nsresult PluginFinder::FindPlugins() {
  // Read cached plugins info. We ignore failures, as we can proceed
  // without a pluginreg file.
  ReadPluginInfo();

  for (nsIFile* pluginDir : mPluginDirs) {
    if (!pluginDir) {
      continue;
    }
    // Ensure we have a directory; if this isn't a directory, try the parent.
    // We do this because in some cases items in this list of supposed plugin
    // directories can be individual plugin files instead of directories.
    bool isDir = false;
    nsCOMPtr<nsIFile> parent;
    if (NS_FAILED(pluginDir->IsDirectory(&isDir)) || !isDir) {
      pluginDir->GetParent(getter_AddRefs(parent));
      pluginDir = parent;
      if (!pluginDir) {
        continue;
      }
    }
    // pluginDir not existing will be handled transparently in
    // ScanPluginsDirectory

    // don't pass mPluginsChanged directly, to prevent its
    // possible reset in subsequent ScanPluginsDirectory calls
    bool pluginschanged = false;
    ScanPluginsDirectory(pluginDir, &pluginschanged);

    if (pluginschanged) {
      mPluginsChanged = true;
      if (!mCreateList) {
        // We're just looking for changes, so we can stop looking.
        break;
      }
    }
  }

  // if we are just looking for possible changes,
  // no need to proceed if changes are detected
  if (!mCreateList && mPluginsChanged) {
    NS_ITERATIVE_UNREF_LIST(RefPtr<nsPluginTag>, mCachedPlugins, mNext);
    NS_ITERATIVE_UNREF_LIST(RefPtr<nsInvalidPluginTag>, mInvalidPlugins, mNext);
    return NS_OK;
  }

  // We should also consider plugins to have changed if any plugins have been
  // removed. We'll know if any were removed if they weren't taken out of the
  // cached plugins list during our scan, thus we can assume something was
  // removed if the cached plugins list contains anything.
  if (!mPluginsChanged && mCachedPlugins) {
    mPluginsChanged = true;
  }

  // Remove unseen invalid plugins
  RefPtr<nsInvalidPluginTag> invalidPlugins = mInvalidPlugins;
  while (invalidPlugins) {
    if (!invalidPlugins->mSeen) {
      RefPtr<nsInvalidPluginTag> invalidPlugin = invalidPlugins;

      if (invalidPlugin->mPrev) {
        invalidPlugin->mPrev->mNext = invalidPlugin->mNext;
      } else {
        mInvalidPlugins = invalidPlugin->mNext;
      }
      if (invalidPlugin->mNext) {
        invalidPlugin->mNext->mPrev = invalidPlugin->mPrev;
      }

      invalidPlugins = invalidPlugin->mNext;

      invalidPlugin->mPrev = nullptr;
      invalidPlugin->mNext = nullptr;
    } else {
      invalidPlugins->mSeen = false;
      invalidPlugins = invalidPlugins->mNext;
    }
  }

  // if we are not creating the list, there is no need to proceed
  if (!mCreateList) {
    NS_ITERATIVE_UNREF_LIST(RefPtr<nsPluginTag>, mCachedPlugins, mNext);
    NS_ITERATIVE_UNREF_LIST(RefPtr<nsInvalidPluginTag>, mInvalidPlugins, mNext);
    return NS_OK;
  }

  // if we are creating the list, it is already done;
  // update the plugins info cache if changes are detected
  if (mPluginsChanged) {
    WritePluginInfo(mPlugins, mInvalidPlugins);
  }

  return NS_OK;
}

/* static */ nsresult PluginFinder::WritePluginInfo(
    nsPluginTag* aPlugins,
    nsInvalidPluginTag* aInvalidPlugins) {
  MOZ_ASSERT(XRE_IsParentProcess());

  if (!sPluginRegFile) return NS_ERROR_FAILURE;

  // Get the tmp file by getting the parent and then re-appending
  // kPluginRegistryFilename followed by `.tmp`.
  nsCOMPtr<nsIFile> pluginReg;
  nsresult rv = sPluginRegFile->GetParent(getter_AddRefs(pluginReg));
  if (NS_FAILED(rv)) return rv;

  nsAutoCString filename(kPluginRegistryFilename);
  filename.AppendLiteral(".tmp");
  rv = pluginReg->AppendNative(filename);
  if (NS_FAILED(rv)) return rv;

  PRFileDesc* fd = nullptr;
  rv = pluginReg->OpenNSPRFileDesc(PR_WRONLY | PR_CREATE_FILE | PR_TRUNCATE,
                                   0600, &fd);
  if (NS_FAILED(rv)) return rv;

  nsCOMPtr<nsIXULRuntime> runtime = do_GetService("@mozilla.org/xre/runtime;1");
  if (!runtime) {
    return NS_ERROR_FAILURE;
  }

  nsAutoCString arch;
  rv = runtime->GetXPCOMABI(arch);
  if (NS_FAILED(rv)) {
    return rv;
  }

  PR_fprintf(fd, "Generated File. Do not edit.\n");

  PR_fprintf(fd, "\n[HEADER]\nVersion%c%s%c%c%c\nArch%c%s%c%c\n",
             PLUGIN_REGISTRY_FIELD_DELIMITER, kPluginRegistryVersion,
             't', PLUGIN_REGISTRY_FIELD_DELIMITER,
             PLUGIN_REGISTRY_END_OF_LINE_MARKER,
             PLUGIN_REGISTRY_FIELD_DELIMITER, arch.get(),
             PLUGIN_REGISTRY_FIELD_DELIMITER,
             PLUGIN_REGISTRY_END_OF_LINE_MARKER);

  // Store all plugins in the mPlugins list - all plugins currently in use.
  PR_fprintf(fd, "\n[PLUGINS]\n");

  PR_fprintf(fd, "\n[INVALID]\n");

  RefPtr<nsInvalidPluginTag> invalidPlugins = aInvalidPlugins;
  while (invalidPlugins) {
    // fullPath
    PR_fprintf(
        fd, "%s%c%c\n",
        (!invalidPlugins->mFullPath.IsEmpty() ? invalidPlugins->mFullPath.get()
                                              : ""),
        PLUGIN_REGISTRY_FIELD_DELIMITER, PLUGIN_REGISTRY_END_OF_LINE_MARKER);

    // lastModifiedTimeStamp
    PR_fprintf(fd, "%lld%c%c\n", invalidPlugins->mLastModifiedTime,
               PLUGIN_REGISTRY_FIELD_DELIMITER,
               PLUGIN_REGISTRY_END_OF_LINE_MARKER);

    invalidPlugins = invalidPlugins->mNext;
  }

  PRStatus prrc;
  prrc = PR_Close(fd);
  if (prrc != PR_SUCCESS) {
    // we should obtain a refined value based on prrc;
    rv = NS_ERROR_FAILURE;
    MOZ_ASSERT(false, "PR_Close() failed.");
    return rv;
  }
  rv = pluginReg->MoveToNative(nullptr, kPluginRegistryFilename);
  return rv;
}

/* static */ nsresult PluginFinder::EnsurePluginReg() {
  if (sPluginRegFile) {
    return NS_OK;
  }

  if (!NS_IsMainThread()) {
    return NS_ERROR_FAILURE;
  }

  nsresult rv;
  nsCOMPtr<nsIProperties> directoryService(
      do_GetService(NS_DIRECTORY_SERVICE_CONTRACTID, &rv));
  if (NS_FAILED(rv)) return rv;

  nsCOMPtr<nsIFile> pluginRegFile;
  directoryService->Get(NS_APP_USER_PROFILE_50_DIR, NS_GET_IID(nsIFile),
                        getter_AddRefs(pluginRegFile));

  if (!pluginRegFile) {
    // There is no profile yet, this will tell us if there is going to be one
    // in the future.
    directoryService->Get(NS_APP_PROFILE_DIR_STARTUP, NS_GET_IID(nsIFile),
                          getter_AddRefs(pluginRegFile));
    if (!pluginRegFile) {
      return NS_ERROR_FAILURE;
    }

    return NS_ERROR_NOT_AVAILABLE;
  }
  pluginRegFile->AppendNative(kPluginRegistryFilename);
  sPluginRegFile = pluginRegFile;
  ClearOnShutdown(&sPluginRegFile);
  return NS_OK;
}

nsresult PluginFinder::DeterminePluginDirs() {
  nsresult rv;
  nsCOMPtr<nsIProperties> dirService(
      do_GetService(NS_DIRECTORY_SERVICE_CONTRACTID, &rv));
  if (NS_FAILED(rv)) {
    return rv;
  }

  // Get the app-defined list of plugin dirs.
  nsCOMPtr<nsISimpleEnumerator> dirEnum;
  MOZ_TRY(dirService->Get(NS_APP_PLUGINS_DIR_LIST,
                          NS_GET_IID(nsISimpleEnumerator),
                          getter_AddRefs(dirEnum)));

  bool hasMore = false;
  while (NS_SUCCEEDED(dirEnum->HasMoreElements(&hasMore)) && hasMore) {
    nsCOMPtr<nsISupports> supports;
    nsresult rv = dirEnum->GetNext(getter_AddRefs(supports));
    if (NS_SUCCEEDED(rv)) {
      nsCOMPtr<nsIFile> nextDir(do_QueryInterface(supports, &rv));
      if (NS_SUCCEEDED(rv)) {
        mPluginDirs.AppendElement(nextDir);
      }
    }
  }

  // In tests, load plugins from the profile.
  if (xpc::IsInAutomation()) {
    nsCOMPtr<nsIFile> profDir;
    rv = dirService->Get(NS_APP_USER_PROFILE_50_DIR, NS_GET_IID(nsIFile),
                         getter_AddRefs(profDir));
    if (NS_SUCCEEDED(rv)) {
      profDir->Append(NS_LITERAL_STRING("plugins"));
      mPluginDirs.AppendElement(profDir);
    }
  }

  // Get the directories from the windows registry. Note: these can
  // be files instead of directories. We'll have to filter them later.
#ifdef XP_WIN
  bool bScanPLIDs = Preferences::GetBool("plugin.scan.plid.all", false);
  if (bScanPLIDs) {
    GetPLIDDirectories(mPluginDirs);
  }
#endif /* XP_WIN */
  return NS_OK;
}

nsresult PluginFinder::ReadPluginInfo() {
  MOZ_ASSERT(XRE_IsParentProcess());

  // Non-flash-only (for tests that use other plugins) and updates to the list
  // sadly still use the main thread - but assert about the flash startup case:
  if (mCreateList) {
    MOZ_ASSERT(!NS_IsMainThread());
  } else {
    MOZ_ASSERT(NS_IsMainThread());
  }

  nsresult rv = EnsurePluginReg();
  if (NS_FAILED(rv)) {
    return rv;
  }

  // Cloning ensures we don't have a stat cache and get an
  // accurate filesize.
  nsCOMPtr<nsIFile> pluginReg;
  rv = sPluginRegFile->Clone(getter_AddRefs(pluginReg));
  if (NS_FAILED(rv)) return rv;

  int64_t fileSize;
  rv = pluginReg->GetFileSize(&fileSize);
  if (NS_FAILED(rv)) return rv;

  if (fileSize > INT32_MAX) {
    return NS_ERROR_FAILURE;
  }
  int32_t flen = int32_t(fileSize);
  if (flen == 0) {
    NS_WARNING("Plugins Registry Empty!");
    return NS_OK;  // ERROR CONDITION
  }

  nsPluginManifestLineReader reader;
  char* registry = reader.Init(flen);
  if (!registry) return NS_ERROR_OUT_OF_MEMORY;

  PRFileDesc* fd = nullptr;
  rv = pluginReg->OpenNSPRFileDesc(PR_RDONLY, 0444, &fd);
  if (NS_FAILED(rv)) return rv;

  // set rv to return an error on goto out
  rv = NS_ERROR_FAILURE;

  // We know how many octes we are supposed to read.
  // So let use the busy_beaver_PR_Read version.
  int32_t bread = busy_beaver_PR_Read(fd, registry, flen);

  PRStatus prrc;
  prrc = PR_Close(fd);
  if (prrc != PR_SUCCESS) {
    // Strange error: this is one of those "Should not happen" error.
    // we may want to report something more refined than  NS_ERROR_FAILURE.
    MOZ_ASSERT(false, "PR_Close() failed.");
    return rv;
  }

  // short read error, so to speak.
  if (flen > bread) return rv;

  if (!ReadSectionHeader(reader, "HEADER")) return rv;

  if (!reader.NextLine()) return rv;

  char* values[6];

  // VersionLiteral, kPluginRegistryVersion
  if (2 != reader.ParseLine(values, 2)) return rv;

  // VersionLiteral
  if (PL_strcmp(values[0], "Version")) return rv;

  // If we're reading an old registry, ignore it
  // If we flipped the flash-only pref, ignore it
  nsAutoCString expectedVersion(kPluginRegistryVersion);
  expectedVersion.Append('t');

  if (!expectedVersion.Equals(values[1])) {
    return rv;
  }

  char* archValues[6];
  if (!reader.NextLine()) {
    return rv;
  }

  // ArchLiteral, Architecture
  if (2 != reader.ParseLine(archValues, 2)) {
    return rv;
  }

  // ArchLiteral
  if (PL_strcmp(archValues[0], "Arch")) {
    return rv;
  }

  nsCOMPtr<nsIXULRuntime> runtime = do_GetService("@mozilla.org/xre/runtime;1");
  if (!runtime) {
    return rv;
  }

  nsAutoCString arch;
  if (NS_FAILED(runtime->GetXPCOMABI(arch))) {
    return rv;
  }

  // If this is a registry from a different architecture then don't attempt to
  // read it
  if (PL_strcmp(archValues[1], arch.get())) {
    return rv;
  }

  if (!ReadSectionHeader(reader, "PLUGINS")) return rv;

  while (reader.NextLine()) {
    if (*reader.LinePtr() == '[') {
      break;
    }
  }

  if (!ReadSectionHeader(reader, "INVALID")) {
    return rv;
  }

  while (reader.NextLine()) {
    const char* fullpath = reader.LinePtr();
    if (!reader.NextLine()) {
      return rv;
    }

    const char* lastModifiedTimeStamp = reader.LinePtr();
    int64_t lastmod = nsCRT::atoll(lastModifiedTimeStamp);

    RefPtr<nsInvalidPluginTag> invalidTag =
        new nsInvalidPluginTag(fullpath, lastmod);

    invalidTag->mNext = mInvalidPlugins;
    if (mInvalidPlugins) {
      mInvalidPlugins->mPrev = invalidTag;
    }
    mInvalidPlugins = invalidTag;
  }

  return NS_OK;
}

void PluginFinder::RemoveCachedPluginsInfo(const char* filePath,
                                           nsPluginTag** result) {
  RefPtr<nsPluginTag> prev;
  RefPtr<nsPluginTag> tag = mCachedPlugins;
  while (tag) {
    if (tag->mFullPath.Equals(filePath)) {
      // Found it. Remove it from our list
      if (prev)
        prev->mNext = tag->mNext;
      else
        mCachedPlugins = tag->mNext;
      tag->mNext = nullptr;
      *result = tag;
      NS_ADDREF(*result);
      break;
    }
    prev = tag;
    tag = tag->mNext;
  }
}
