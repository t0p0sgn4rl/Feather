/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "BinaryPath.h"
#include "mozilla/Bootstrap.h"

using namespace mozilla;

static bool IsFlag(const char* aArg, const char* aFlag) {
  if (!aArg || *aArg != '-') {
    return false;
  }
  ++aArg;
  if (*aArg == '-') {
    ++aArg;
  }
  return strcmp(aArg, aFlag) == 0;
}

static bool IsSafeHttpUri(const char* aArg) {
  if (!aArg) {
    return false;
  }
  size_t len = strlen(aArg);
  if (len == 0 || len > 4096) {
    return false;
  }
  for (size_t i = 0; i < len; ++i) {
    unsigned char ch = static_cast<unsigned char>(aArg[i]);
    if (ch < 0x20 || ch == 0x7F) {
      return false;
    }
  }
  return strncasecmp(aArg, "http://", 7) == 0 ||
         strncasecmp(aArg, "https://", 8) == 0;
}

int main(int argc, char* argv[], char* envp[]) {
  (void)envp;

  // Single-process verified baseline for QNX BB10.
  if (!getenv("MOZ_FORCE_DISABLE_E10S")) {
    setenv("MOZ_FORCE_DISABLE_E10S", "1", 1);
  }
  // Skip offline Remote Settings bundle pulls and worker verification overhead.
  if (!getenv("MOZ_REMOTE_SETTINGS_DISABLED")) {
    setenv("MOZ_REMOTE_SETTINGS_DISABLED", "1", 1);
  }

  for (int i = 1; i < argc; ++i) {
    if (IsFlag(argv[i], "headless")) {
      setenv("MOZ_HEADLESS", "1", 1);
      break;
    }
  }

  UniqueFreePtr<char> exePath = BinaryPath::Get();
  if (!exePath) {
    fprintf(stderr, "QNXBrowserMain: BinaryPath::Get() failed.\n");
    return 255;
  }

  char exeDir[PATH_MAX];
  snprintf(exeDir, sizeof(exeDir), "%s", exePath.get());
  char* slash = strrchr(exeDir, '/');
  if (slash) {
    *slash = '\0';
  }

  // Ensure BB10 app sandbox has a writable HOME/profile if launched from UI.
  if (!getenv("HOME") || !*getenv("HOME")) {
    setenv("HOME", ".", 1);
  }

  char appIniBuf[PATH_MAX];
  const char* appDataPath = getenv("QNX_APP_INI");
  if ((!appDataPath || !*appDataPath) && argc > 2 && IsFlag(argv[1], "app")) {
    appDataPath = argv[2];
    argv[2] = argv[0];
    argv += 2;
    argc -= 2;
  }
  if (!appDataPath || !*appDataPath) {
    int n = snprintf(appIniBuf, sizeof(appIniBuf),
                     "%s/qnx-browser/application.ini", exeDir);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(appIniBuf)) {
      fprintf(stderr, "QNXBrowserMain: application.ini path too long.\n");
      return 255;
    }
    appDataPath = appIniBuf;
  }

  auto bootstrapResult = mozilla::GetBootstrap(exePath.get());
  if (bootstrapResult.isErr()) {
    fprintf(stderr, "QNXBrowserMain: GetBootstrap failed.\n");
    return 255;
  }

  Bootstrap::UniquePtr bootstrap = bootstrapResult.unwrap();
  bootstrap->NS_LogInit();

  bool hasChromeArg = false;
  bool hasProfileArg = false;
  for (int i = 1; i < argc; ++i) {
    if (IsFlag(argv[i], "chrome")) {
      hasChromeArg = true;
      ++i;
    } else if (IsFlag(argv[i], "profile")) {
      hasProfileArg = true;
      ++i;
    } else if (IsFlag(argv[i], "headless") || IsFlag(argv[i], "no-remote")) {
      continue;
    } else if (argv[i][0] != '-' && !getenv("QNX_BROWSER_START_URL") &&
               IsSafeHttpUri(argv[i])) {
      setenv("QNX_BROWSER_START_URL", argv[i], 1);
    }
  }

  const char* chromeUri = "chrome://qnxbrowser/content/browser.xhtml";

  char profileBuf[PATH_MAX];
  if (!hasProfileArg) {
    const char* customProfile = getenv("QNX_BROWSER_PROFILE_DIR");
    if (customProfile && *customProfile && customProfile[0] == '/') {
      snprintf(profileBuf, sizeof(profileBuf), "%s", customProfile);
      for (char* p = profileBuf + 1; *p; ++p) {
        if (*p == '/') {
          *p = '\0';
          mkdir(profileBuf, 0700);
          *p = '/';
        }
      }
    } else {
      const char* home = getenv("HOME");
      snprintf(profileBuf, sizeof(profileBuf), "%s/gecko-qnx-profile",
               (home && *home) ? home : ".");
    }
    mkdir(profileBuf, 0700);
  }

  char** xreArgv = argv;
  int xreArgc = argc;
  char** ownedArgv = nullptr;
  if (!hasChromeArg || !hasProfileArg) {
    ownedArgv = static_cast<char**>(
        malloc(sizeof(char*) * (static_cast<size_t>(argc) + 8)));
    if (!ownedArgv) {
      fprintf(stderr, "QNXBrowserMain: Out of memory building argv.\n");
      return 255;
    }
    int out = 0;
    for (int i = 0; i < argc; ++i) {
      ownedArgv[out++] = argv[i];
    }
    if (!hasChromeArg) {
      ownedArgv[out++] = const_cast<char*>("-chrome");
      ownedArgv[out++] = const_cast<char*>(chromeUri);
    }
    if (!hasProfileArg) {
      ownedArgv[out++] = const_cast<char*>("-profile");
      ownedArgv[out++] = profileBuf;
      ownedArgv[out++] = const_cast<char*>("-no-remote");
    }
    ownedArgv[out] = nullptr;
    xreArgv = ownedArgv;
    xreArgc = out;
  }

  BootstrapConfig config{};
  config.appData = nullptr;
  config.appDataPath = appDataPath;

  int result = bootstrap->XRE_main(xreArgc, xreArgv, config);

  free(ownedArgv);
  bootstrap->NS_LogTerm();
  bootstrap.reset();
  return result;
}
