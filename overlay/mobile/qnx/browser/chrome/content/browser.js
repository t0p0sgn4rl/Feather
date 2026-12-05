"use strict";

const env = Cc["@mozilla.org/process/environment;1"].getService(Ci.nsIEnvironment);
const HOME_URL = "chrome://qnxbrowser/content/start.html";
const DEFAULT_DOWNLOAD_DIR = "/accounts/1000/shared/downloads";
const SESSION_FILE_NAME = "feather-session.json";
const SESSION_MAX_TABS = 25;
const SESSION_MAX_URL_LEN = 4096;
const SESSION_MAX_TITLE_LEN = 256;
const SESSION_MAX_BYTES = 65536;

const lazy = {};
ChromeUtils.defineESModuleGetters(lazy, {
  DownloadPaths: "resource://gre/modules/DownloadPaths.sys.mjs",
  Downloads: "resource://gre/modules/Downloads.sys.mjs",
  FileUtils: "resource://gre/modules/FileUtils.sys.mjs",
  PlacesUtils: "resource://gre/modules/PlacesUtils.sys.mjs",
});

const state = {
  tabs: [],
  activeId: 0,
  nextId: 1,
  theme: "dark",
  zoom: 1.0,
  toastTimer: null,
  downloadList: null,
  downloads: [],
  placesError: null,
  sessionTimer: null,
  sessionWriteChain: Promise.resolve(),
  restoringSession: false,
  dlConfirmResolve: null,
  permResolve: null,
  notifTimer: null,
  activeNotif: null,
  xpcomRegistered: false,
};

const el = {};

function log(msg) {
  dump(`[FEATHER] ${msg}\n`);
}

function showToast(msg, durationMs = 2600) {
  if (!el.toastBar) {
    return;
  }
  el.toastBar.textContent = msg;
  el.toastBar.classList.remove("hidden");
  if (state.toastTimer) {
    clearTimeout(state.toastTimer);
  }
  state.toastTimer = setTimeout(() => {
    el.toastBar.classList.add("hidden");
    state.toastTimer = null;
  }, durationMs);
}

function hideErrorBanner() {
  if (el.errorBanner) {
    el.errorBanner.classList.add("hidden");
  }
}

function showErrorBanner(title, detail) {
  if (!el.errorBanner) {
    return;
  }
  el.errorTitle.textContent = title || "Page failed to load";
  el.errorDetail.textContent = detail || "";
  el.errorBanner.classList.remove("hidden");
}

function normalizeUrlOrSearch(raw) {
  const s = (raw || "").trim();
  if (!s) {
    return HOME_URL;
  }
  if (/^[a-zA-Z][a-zA-Z0-9+.-]*:/.test(s)) {
    return s;
  }
  if (s === "localhost" || s.startsWith("localhost:") || s.startsWith("localhost/") ||
      (/^[^\s]+\.[^\s]{2,}$/.test(s) && !s.includes(" "))) {
    return `https://${s}`;
  }
  return `https://duckduckgo.com/?q=${encodeURIComponent(s)}`;
}

function activeTab() {
  return state.tabs.find((t) => t.id === state.activeId) || null;
}

function isTrackableUrl(url) {
  return !!url && (url.startsWith("http://") || url.startsWith("https://"));
}

function setProgress(pct, active) {
  el.progressFill.style.width = `${Math.max(0, Math.min(100, pct))}%`;
  el.progressFill.classList.toggle("active", !!active);
}

function closeDrawers() {
  el.tabsDrawer.classList.add("hidden");
  el.menuDrawer.classList.add("hidden");
  el.bookmarksDrawer.classList.add("hidden");
  el.historyDrawer.classList.add("hidden");
  el.downloadsDrawer.classList.add("hidden");
  el.dlConfirmDrawer?.classList.add("hidden");
  el.permDrawer?.classList.add("hidden");
  el.backdrop.classList.add("hidden");
  if (state.dlConfirmResolve) {
    const res = state.dlConfirmResolve;
    state.dlConfirmResolve = null;
    res(false);
  }
  if (state.permResolve) {
    const res = state.permResolve;
    state.permResolve = null;
    res(false);
  }
}

function openDrawer(drawerEl) {
  const wasOpen = !drawerEl.classList.contains("hidden");
  closeDrawers();
  if (!wasOpen) {
    drawerEl.classList.remove("hidden");
    el.backdrop.classList.remove("hidden");
    if (drawerEl === el.bookmarksDrawer) {
      refreshBookmarksDrawer();
    } else if (drawerEl === el.historyDrawer) {
      refreshHistoryDrawer();
    } else if (drawerEl === el.downloadsDrawer) {
      renderDownloadsDrawer();
    }
  }
}

function updateToolbar() {
  const tab = activeTab();
  el.tabCount.textContent = String(state.tabs.length);
  if (!tab) {
    el.btnBack.disabled = true;
    el.btnForward.disabled = true;
    el.urlInput.value = "";
    el.securityDot.classList.add("hidden");
    return;
  }
  const br = tab.browser;
  el.btnBack.disabled = !br.canGoBack;
  el.btnForward.disabled = !br.canGoForward;
  el.iconReload.classList.toggle("hidden", !!tab.loading);
  el.iconStop.classList.toggle("hidden", !tab.loading);
  if (document.activeElement !== el.urlInput) {
    el.urlInput.value = tab.url === HOME_URL ? "" : tab.url;
  }
  el.securityDot.classList.toggle("hidden", !(tab.url || "").startsWith("https://"));
  const zoomPct = Math.round(state.zoom * 100);
  el.zoomReset.textContent = `${zoomPct}%`;
  if (el.zoomPill) {
    el.zoomPill.textContent = `${zoomPct}%`;
    el.zoomPill.classList.toggle("hidden", zoomPct === 100);
  }
  updateUrlClearButton();
  el.statusChip.textContent = tab.loading ? "Loading..." : "Ready";
  refreshBookmarkButtons();
}

function updateUrlClearButton() {
  if (!el.urlClear || !el.urlInput) return;
  const show = document.activeElement === el.urlInput && el.urlInput.value.length > 0;
  el.urlClear.classList.toggle("hidden", !show);
}

function renderTabsDrawer() {
  el.tabsList.textContent = "";
  for (const tab of state.tabs) {
    const row = document.createElement("div");
    row.className = `tab-row${tab.id === state.activeId ? " active" : ""}`;

    const meta = document.createElement("div");
    meta.className = "tab-meta";
    const title = document.createElement("div");
    title.className = "tab-title";
    title.textContent = tab.title || tab.url || "New Tab";
    const url = document.createElement("div");
    url.className = "tab-url";
    url.textContent = tab.url || "about:blank";
    meta.appendChild(title);
    meta.appendChild(url);
    meta.addEventListener("click", () => {
      switchToTab(tab.id);
      closeDrawers();
    });

    const closeBtn = document.createElement("button");
    closeBtn.className = "icon-btn small";
    closeBtn.textContent = "✕";
    closeBtn.addEventListener("click", (e) => {
      e.stopPropagation();
      closeTab(tab.id);
    });

    row.appendChild(meta);
    row.appendChild(closeBtn);
    el.tabsList.appendChild(row);
  }
}

async function recordHistoryVisit(url, title) {
  if (!isTrackableUrl(url)) {
    return;
  }
  try {
    const existing = await lazy.PlacesUtils.history.fetch(url);
    if (!existing) {
      await lazy.PlacesUtils.history.insert({
        url,
        title: title || url,
        visits: [{ date: new Date() }],
      });
    } else if (title && existing.title !== title) {
      await lazy.PlacesUtils.history.update({ url, title });
    }
    state.placesError = null;
  } catch (e) {
    state.placesError = String(e?.message || e);
    log(`Places history error: ${state.placesError}`);
  }
}

async function refreshBookmarkButtons() {
  const tab = activeTab();
  const url = tab?.url || "";
  if (!isTrackableUrl(url)) {
    el.menuBookmark.textContent = "☆ Bookmark";
    el.bmToggleBtn.textContent = "★ Save";
    el.menuBookmark.disabled = true;
    el.bmToggleBtn.disabled = true;
    return;
  }
  el.menuBookmark.disabled = false;
  el.bmToggleBtn.disabled = false;
  try {
    const existing = await lazy.PlacesUtils.bookmarks.fetch({ url });
    const saved = !!existing;
    el.menuBookmark.textContent = saved ? "★ Bookmarked" : "☆ Bookmark";
    el.bmToggleBtn.textContent = saved ? "★ Remove" : "★ Save";
  } catch (e) {
    el.menuBookmark.textContent = "☆ Bookmark";
    el.bmToggleBtn.textContent = "★ Save";
  }
}

async function toggleCurrentBookmark() {
  const tab = activeTab();
  const url = tab?.url || "";
  if (!isTrackableUrl(url)) {
    showToast("Open a web page to bookmark it");
    return;
  }
  try {
    const existing = await lazy.PlacesUtils.bookmarks.fetch({ url });
    if (existing) {
      await lazy.PlacesUtils.bookmarks.remove(existing.guid);
      showToast("Bookmark removed");
      log(`BOOKMARK_REMOVED url=${url}`);
    } else {
      await lazy.PlacesUtils.bookmarks.insert({
        parentGuid: lazy.PlacesUtils.bookmarks.unfiledGuid,
        url,
        title: tab.title || url,
      });
      showToast("Bookmarked");
      log(`BOOKMARK_ADDED url=${url}`);
    }
    state.placesError = null;
    await refreshBookmarkButtons();
    if (!el.bookmarksDrawer.classList.contains("hidden")) {
      await refreshBookmarksDrawer();
    }
  } catch (e) {
    state.placesError = String(e?.message || e);
    log(`BOOKMARK_ERROR ${state.placesError}`);
    showToast("Bookmarks unavailable");
  }
}

async function refreshBookmarksDrawer() {
  el.bookmarksList.textContent = "";
  el.bookmarksStatus.classList.add("hidden");
  try {
    const bookmarkUrlStr = (u) =>
      typeof u === "string" ? u : u && u.href ? u.href : String(u || "");
    const items = await lazy.PlacesUtils.bookmarks.search({});
    const bookmarks = items
      .filter(
        (b) =>
          b.type === lazy.PlacesUtils.bookmarks.TYPE_BOOKMARK &&
          b.url &&
          !bookmarkUrlStr(b.url).startsWith("place:")
      )
      .sort((a, b) => (b.dateAdded || 0) - (a.dateAdded || 0));

    if (bookmarks.length === 0) {
      const empty = document.createElement("div");
      empty.className = "list-empty";
      empty.textContent = "No bookmarks saved yet.";
      el.bookmarksList.appendChild(empty);
      return;
    }

    for (const bm of bookmarks) {
      const bmUrl = bookmarkUrlStr(bm.url);
      const row = document.createElement("div");
      row.className = "item-row";

      const meta = document.createElement("div");
      meta.className = "item-meta";
      const title = document.createElement("div");
      title.className = "item-title";
      title.textContent = bm.title || bmUrl;
      const sub = document.createElement("div");
      sub.className = "item-sub";
      sub.textContent = bmUrl;
      meta.appendChild(title);
      meta.appendChild(sub);
      meta.addEventListener("click", () => {
        if (activeTab()) {
          navigateTab(activeTab(), bmUrl);
        } else {
          createTab(bmUrl, true);
        }
        closeDrawers();
      });

      const delBtn = document.createElement("button");
      delBtn.className = "icon-btn small";
      delBtn.textContent = "✕";
      delBtn.title = "Remove bookmark";
      delBtn.addEventListener("click", async (e) => {
        e.stopPropagation();
        try {
          await lazy.PlacesUtils.bookmarks.remove(bm.guid);
          await refreshBookmarksDrawer();
          await refreshBookmarkButtons();
        } catch (err) {
          showToast("Failed to remove bookmark");
        }
      });

      row.appendChild(meta);
      row.appendChild(delBtn);
      el.bookmarksList.appendChild(row);
    }
  } catch (e) {
    state.placesError = String(e?.message || e);
    el.bookmarksStatus.textContent = `Places error: ${state.placesError}`;
    el.bookmarksStatus.classList.remove("hidden");
  }
}

async function refreshHistoryDrawer() {
  el.historyList.textContent = "";
  el.historyStatus.classList.add("hidden");
  try {
    const rows = await lazy.PlacesUtils.withConnectionWrapper(
      "Feather:history",
      async (db) => {
        return db.execute(
          "SELECT url, title, last_visit_date FROM moz_places " +
          "WHERE last_visit_date IS NOT NULL AND hidden = 0 " +
          "ORDER BY last_visit_date DESC LIMIT 100"
        );
      }
    );
    if (!rows.length) {
      const empty = document.createElement("div");
      empty.className = "list-empty";
      empty.textContent = "History is empty.";
      el.historyList.appendChild(empty);
      return;
    }
    for (const r of rows) {
      const url = r.getResultByName("url");
      const titleText = r.getResultByName("title") || url;
      const row = document.createElement("div");
      row.className = "item-row";

      const meta = document.createElement("div");
      meta.className = "item-meta";
      const title = document.createElement("div");
      title.className = "item-title";
      title.textContent = titleText;
      const sub = document.createElement("div");
      sub.className = "item-sub";
      sub.textContent = url;
      meta.appendChild(title);
      meta.appendChild(sub);
      meta.addEventListener("click", () => {
        if (activeTab()) {
          navigateTab(activeTab(), url);
        } else {
          createTab(url, true);
        }
        closeDrawers();
      });

      row.appendChild(meta);
      el.historyList.appendChild(row);
    }
  } catch (e) {
    state.placesError = String(e?.message || e);
    el.historyStatus.textContent = `History unavailable: ${state.placesError}`;
    el.historyStatus.classList.remove("hidden");
  }
}

async function clearBrowsingHistory() {
  try {
    await lazy.PlacesUtils.history.clear();
    showToast("History cleared");
    log("HISTORY_CLEARED");
    await refreshHistoryDrawer();
  } catch (e) {
    state.placesError = String(e?.message || e);
    el.historyStatus.textContent = `Failed to clear history: ${state.placesError}`;
    el.historyStatus.classList.remove("hidden");
  }
}

function formatBytes(n) {
  if (!n || n < 0) return "0 B";
  if (n < 1024) return `${n} B`;
  if (n < 1048576) return `${(n / 1024).toFixed(1)} KB`;
  return `${(n / 1048576).toFixed(1)} MB`;
}

function getDownloadsDir() {
  try {
    return Services.prefs.getStringPref("browser.download.dir", DEFAULT_DOWNLOAD_DIR) ||
           DEFAULT_DOWNLOAD_DIR;
  } catch (e) {
    return DEFAULT_DOWNLOAD_DIR;
  }
}

function updateDownloadsMenuLabel() {
  const activeCount = state.downloads.filter((d) => !d.stopped).length;
  el.menuDownloads.textContent = activeCount > 0
    ? `Downloads (${activeCount})`
    : "Downloads";
}

function isViewableDownload(path) {
  return /\.(html?|txt|json|xml|svg|png|jpe?g|gif|webp|pdf)$/i.test(path || "");
}

function renderDownloadsDrawer() {
  el.downloadsDirNote.textContent = `Saved to ${getDownloadsDir()}`;
  el.downloadsList.textContent = "";
  if (state.downloads.length === 0) {
    const empty = document.createElement("div");
    empty.className = "list-empty";
    empty.textContent = "No downloads yet.";
    el.downloadsList.appendChild(empty);
    return;
  }

  for (const dl of [...state.downloads].reverse()) {
    const row = document.createElement("div");
    row.className = "item-row";

    const meta = document.createElement("div");
    meta.className = "item-meta";
    const name = PathUtils.filename(dl.target?.path || dl.source?.url || "download");
    const title = document.createElement("div");
    title.className = "item-title";
    title.textContent = name;

    const sub = document.createElement("div");
    sub.className = "item-sub";
    if (dl.succeeded) {
      sub.textContent = `Saved (${formatBytes(dl.totalBytes || dl.currentBytes)})`;
    } else if (dl.error) {
      sub.textContent = `Failed: ${dl.error.message || "Transfer error"}`;
    } else if (dl.canceled) {
      sub.textContent = "Canceled";
    } else {
      const pct = dl.hasProgress ? `${dl.progress}%` : formatBytes(dl.currentBytes);
      sub.textContent = `Downloading ${pct}`;
    }

    meta.appendChild(title);
    meta.appendChild(sub);

    if (!dl.stopped) {
      const track = document.createElement("div");
      track.className = "dl-progress-track";
      const fill = document.createElement("div");
      fill.className = "dl-progress-fill";
      fill.style.width = `${dl.hasProgress ? dl.progress : 30}%`;
      track.appendChild(fill);
      meta.appendChild(track);
    }

    const actBtn = document.createElement("button");
    actBtn.className = "menu-item compact-btn";
    if (!dl.stopped) {
      actBtn.textContent = "Cancel";
      actBtn.addEventListener("click", (e) => {
        e.stopPropagation();
        dl.cancel().catch(() => {});
      });
    } else if (dl.succeeded) {
      actBtn.textContent = isViewableDownload(dl.target.path) ? "Open" : "Path";
      actBtn.addEventListener("click", (e) => {
        e.stopPropagation();
        if (isViewableDownload(dl.target.path)) {
          const uri = Services.io.newFileURI(new lazy.FileUtils.File(dl.target.path)).spec;
          createTab(uri, true);
          closeDrawers();
        } else {
          showToast(dl.target.path, 3500);
        }
      });
    } else {
      actBtn.textContent = "Retry";
      actBtn.addEventListener("click", (e) => {
        e.stopPropagation();
        dl._featherNotified = false;
        log(`DL_RETRY path=${dl.target?.path || ""}`);
        dl.start().catch(() => {});
      });
    }

    row.appendChild(meta);
    row.appendChild(actBtn);
    el.downloadsList.appendChild(row);
  }
}

async function initDownloads() {
  try {
    const dir = getDownloadsDir();
    try {
      await IOUtils.makeDirectory(dir, { ignoreExisting: true });
    } catch (dirErr) {
      log(`Download dir notice (${dir}): ${dirErr}`);
    }

    const list = await lazy.Downloads.getList(lazy.Downloads.PUBLIC);
    state.downloadList = list;
    state.downloads = await list.getAll();
    updateDownloadsMenuLabel();

    await list.addView({
      onDownloadAdded(dl) {
        if (!state.downloads.includes(dl)) {
          state.downloads.push(dl);
        }
        const name = PathUtils.filename(dl.target?.path || dl.source?.url || "file");
        log(`DL_ADDED name=${name} target=${dl.target?.path || ""}`);
        showToast(`Downloading ${name}`);
        updateDownloadsMenuLabel();
        if (!el.downloadsDrawer.classList.contains("hidden")) {
          renderDownloadsDrawer();
        }
      },
      onDownloadChanged(dl) {
        updateDownloadsMenuLabel();
        if (dl.succeeded && !dl._featherNotified) {
          dl._featherNotified = true;
          const name = PathUtils.filename(dl.target?.path || "file");
          log(`DL_DONE path=${dl.target.path} bytes=${dl.totalBytes || dl.currentBytes}`);
          showToast(`Saved ${name}`);
        } else if (dl.error && !dl._featherNotified) {
          dl._featherNotified = true;
          const name = PathUtils.filename(dl.target?.path || "file");
          log(`DL_ERROR path=${dl.target?.path || ""} err=${dl.error.message || dl.error}`);
          showToast(`Download failed: ${name}`, 3500);
        }
        if (!el.downloadsDrawer.classList.contains("hidden")) {
          renderDownloadsDrawer();
        }
      },
      onDownloadRemoved(dl) {
        state.downloads = state.downloads.filter((d) => d !== dl);
        updateDownloadsMenuLabel();
        if (!el.downloadsDrawer.classList.contains("hidden")) {
          renderDownloadsDrawer();
        }
      },
    });
  } catch (e) {
    log(`initDownloads failed: ${e}`);
  }
}

function isAlwaysAskDownloads() {
  try {
    return Services.prefs.getBoolPref("browser.download.always_ask_before_handling_new_types", false);
  } catch (e) {
    return false;
  }
}

function updatePreferenceLabels() {
  if (el.menuSessionRestore) {
    el.menuSessionRestore.textContent = `Restore: ${isSessionRestoreEnabled() ? "On" : "Off"}`;
  }
  if (el.menuAskDl) {
    el.menuAskDl.textContent = `Ask DL: ${isAlwaysAskDownloads() ? "On" : "Off"}`;
  }
}

function promptDownloadConfirm({ filename, sizeBytes, host }) {
  return new Promise((resolve) => {
    closeDrawers();
    el.dlConfirmName.textContent = filename || "download.bin";
    const sizeText = sizeBytes > 0 ? formatBytes(sizeBytes) : "Unknown size";
    el.dlConfirmInfo.textContent = host ? `${sizeText} • ${host}` : sizeText;
    el.dlConfirmDrawer.classList.remove("hidden");
    el.backdrop.classList.remove("hidden");
    log(`DL_CONFIRM_SHOWN name=${filename} size=${sizeBytes} host=${host || ""}`);
    state.dlConfirmResolve = (accepted) => {
      el.dlConfirmDrawer.classList.add("hidden");
      el.backdrop.classList.add("hidden");
      state.dlConfirmResolve = null;
      log(accepted ? `DL_CONFIRM_SAVE name=${filename}` : `DL_CONFIRM_CANCEL name=${filename}`);
      resolve(accepted);
    };
  });
}

function promptNotificationPermission(origin) {
  return new Promise((resolve) => {
    closeDrawers();
    el.permOrigin.textContent = origin || "Unknown site";
    el.permDesc.textContent = "Allow this site to show notifications?";
    el.permDrawer.classList.remove("hidden");
    el.backdrop.classList.remove("hidden");
    log(`PERM_PROMPT_SHOWN type=desktop-notification origin=${origin}`);
    state.permResolve = (allowed) => {
      el.permDrawer.classList.add("hidden");
      el.backdrop.classList.add("hidden");
      state.permResolve = null;
      resolve(allowed);
    };
  });
}

function hideNotifBanner(reason = "closed") {
  if (!el.notifBanner || el.notifBanner.classList.contains("hidden")) {
    return;
  }
  el.notifBanner.classList.add("hidden");
  if (state.notifTimer) {
    clearTimeout(state.notifTimer);
    state.notifTimer = null;
  }
  const active = state.activeNotif;
  state.activeNotif = null;
  if (active) {
    try {
      if (active.listener) {
        active.listener.observe(null, "alertfinished", active.cookie || "");
      }
      if (active.callbacks) {
        if (reason === "closed") active.callbacks.onAlertClosed();
        active.callbacks.onAlertFinished();
      }
    } catch (e) {}
  }
}

function showInAppNotification(aAlert, aListener, aCallbacks) {
  hideNotifBanner("replaced");
  const title = aAlert.title || "Notification";
  const text = aAlert.text || "";
  const cookie = aAlert.cookie || "";
  el.notifTitle.textContent = title;
  el.notifBody.textContent = text;
  el.notifBanner.classList.remove("hidden");
  state.activeNotif = {
    name: aAlert.name || "",
    cookie,
    listener: aListener || null,
    callbacks: aCallbacks || null,
  };
  log(`NOTIF_SHOWN title=${JSON.stringify(title)} text=${JSON.stringify(text)}`);
  try {
    if (aListener) {
      aListener.observe(null, "alertshow", cookie);
    }
    if (aCallbacks) {
      aCallbacks.onAlertShow();
    }
  } catch (e) {}
  state.notifTimer = setTimeout(() => hideNotifBanner("timeout"), 5000);
}

function createUniqueDownloadTarget(dir, suggestedName) {
  let leaf = (suggestedName || "").replace(/[\\/]+/g, "_").trim();
  if (!leaf) {
    leaf = "download.bin";
  }
  return lazy.DownloadPaths.createNiceUniqueFile(
    new lazy.FileUtils.File(PathUtils.join(dir, leaf))
  );
}

function registerFeatherXpcomOverrides() {
  if (state.xpcomRegistered) {
    return;
  }
  state.xpcomRegistered = true;
  const registrar = Components.manager.QueryInterface(Ci.nsIComponentRegistrar);
  const uuidGen = Cc["@mozilla.org/uuid-generator;1"].getService(Ci.nsIUUIDGenerator);

  const registerOverride = (contractId, factory) => {
    try {
      const cid = uuidGen.generateUUID();
      registrar.registerFactory(cid, `Feather ${contractId}`, contractId, factory);
    } catch (e) {
      log(`XPCOM override failed for ${contractId}: ${e}`);
    }
  };

  // G1.2: Download confirmation dialog override
  registerOverride("@mozilla.org/helperapplauncherdialog;1", {
    createInstance(aIID) {
      return {
        QueryInterface: ChromeUtils.generateQI(["nsIHelperAppLauncherDialog"]),
        async show(aLauncher) {
          const dir = getDownloadsDir();
          try {
            await IOUtils.makeDirectory(dir, { ignoreExisting: true });
          } catch (e) {}
          const filename = aLauncher.suggestedFileName || "download.bin";
          const sizeBytes = aLauncher.contentLength >= 0 ? aLauncher.contentLength : -1;
          let host = "";
          try { host = aLauncher.source?.host || ""; } catch (e) {}
          if (isAlwaysAskDownloads()) {
            const ok = await promptDownloadConfirm({ filename, sizeBytes, host });
            if (!ok) {
              aLauncher.cancel(Cr.NS_BINDING_ABORTED);
              return;
            }
          }
          const target = createUniqueDownloadTarget(dir, filename);
          aLauncher.saveDestinationAvailable(target);
        },
        async promptForSaveToFileAsync(aLauncher, aContext, aDefaultName, aExt, aForcePrompt) {
          const dir = getDownloadsDir();
          try {
            await IOUtils.makeDirectory(dir, { ignoreExisting: true });
          } catch (e) {}
          const filename = aDefaultName || aLauncher.suggestedFileName || "download.bin";
          const sizeBytes = aLauncher.contentLength >= 0 ? aLauncher.contentLength : -1;
          let host = "";
          try { host = aLauncher.source?.host || ""; } catch (e) {}
          if (aForcePrompt || isAlwaysAskDownloads()) {
            const ok = await promptDownloadConfirm({ filename, sizeBytes, host });
            if (!ok) {
              aLauncher.saveDestinationAvailable(null);
              return;
            }
          }
          const target = createUniqueDownloadTarget(dir, filename);
          aLauncher.saveDestinationAvailable(target);
        },
      }.QueryInterface(aIID);
    },
  });

  // G1.3: Content permission prompt (notifications only; fail closed on unsupported)
  registerOverride("@mozilla.org/content-permission/prompt;1", {
    createInstance(aIID) {
      return {
        QueryInterface: ChromeUtils.generateQI(["nsIContentPermissionPrompt"]),
        async prompt(request) {
          let origin = "";
          try {
            origin = request.principal?.originNoSuffix || request.principal?.asciiSpec || "";
          } catch (e) {}
          let requestedTypes = [];
          try {
            const arr = request.types.QueryInterface(Ci.nsIArray);
            for (let i = 0; i < arr.length; i++) {
              requestedTypes.push(arr.queryElementAt(i, Ci.nsIContentPermissionType).type);
            }
          } catch (e) {
            request.cancel();
            return;
          }
          if (requestedTypes.length !== 1 || requestedTypes[0] !== "desktop-notification") {
            log(`PERM_DENIED_UNSUPPORTED types=${requestedTypes.join(",")} origin=${origin}`);
            request.cancel();
            return;
          }
          try { request.notifyShown(); } catch (e) {}
          const allowed = await promptNotificationPermission(origin);
          if (allowed) {
            try {
              if (request.principal) {
                Services.perms.addFromPrincipal(
                  request.principal,
                  "desktop-notification",
                  Ci.nsIPermissionManager.ALLOW_ACTION
                );
              }
            } catch (e) {}
            log(`PERM_ALLOW type=desktop-notification origin=${origin}`);
            request.allow();
          } else {
            try {
              if (request.principal) {
                Services.perms.addFromPrincipal(
                  request.principal,
                  "desktop-notification",
                  Ci.nsIPermissionManager.DENY_ACTION
                );
              }
            } catch (e) {}
            log(`PERM_DENY type=desktop-notification origin=${origin}`);
            request.cancel();
          }
        },
      }.QueryInterface(aIID);
    },
  });

  // G1.3: In-app alerts backend for Web Notifications
  const alertsSvc = {
    QueryInterface: ChromeUtils.generateQI(["nsIAlertsService", "nsIAlertsDoNotDisturb"]),
    manualDoNotDisturb: false,
    suppressForScreenSharing: false,
    showAlert(aAlert, aAlertListener) {
      if (this.manualDoNotDisturb || this.suppressForScreenSharing) {
        try { aAlertListener?.observe(null, "alertfinished", aAlert?.cookie || ""); } catch (e) {}
        return;
      }
      showInAppNotification(aAlert, aAlertListener, null);
    },
    showAlertWithCallbacks(aAlert, aAlertCallbacks) {
      if (this.manualDoNotDisturb || this.suppressForScreenSharing) {
        try { aAlertCallbacks?.onAlertFinished(); } catch (e) {}
        return;
      }
      showInAppNotification(aAlert, null, aAlertCallbacks);
    },
    closeAlert(aName) {
      if (state.activeNotif && (!aName || state.activeNotif.name === aName)) {
        hideNotifBanner("closed");
      }
    },
    getHistory() { return []; },
    teardown() { hideNotifBanner("closed"); },
    pbmTeardown() {},
    isFullscreen() { return false; },
  };
  registerOverride("@mozilla.org/alerts-service;1", {
    createInstance(aIID) { return alertsSvc.QueryInterface(aIID); },
  });
}

async function startDownloadUrl(sourceUrl, suggestedName = "", dirOverride = "") {
  const destDir = dirOverride || getDownloadsDir();
  try {
    await IOUtils.makeDirectory(destDir, { ignoreExisting: true });
    const probe = PathUtils.join(destDir, `.feather-write-check-${Date.now()}`);
    await IOUtils.writeUTF8(probe, "ok");
    await IOUtils.remove(probe);
  } catch (e) {
    log(`DL_DIR_INACCESSIBLE dir=${destDir} err=${e}`);
    showToast(`Cannot write to ${destDir}`, 3500);
    throw e;
  }

  let leaf = (suggestedName || "").replace(/[\\/]+/g, "_").trim();
  if (!leaf) {
    try {
      const u = new URL(sourceUrl);
      leaf = decodeURIComponent(u.pathname.split("/").pop() || "").trim();
    } catch (e) {}
  }
  if (!leaf) {
    leaf = "download.bin";
  }

  if (!dirOverride && isAlwaysAskDownloads()) {
    let host = "";
    try { host = new URL(sourceUrl).host; } catch (e) {}
    const ok = await promptDownloadConfirm({ filename: leaf, sizeBytes: -1, host });
    if (!ok) {
      log(`DL_CONFIRM_ABORTED url=${sourceUrl}`);
      return null;
    }
  }

  const targetFile = createUniqueDownloadTarget(destDir, leaf);
  const dl = await lazy.Downloads.createDownload({
    source: sourceUrl,
    target: {
      path: targetFile.path,
      partPath: `${targetFile.path}.part`,
    },
  });
  const list = state.downloadList || await lazy.Downloads.getList(lazy.Downloads.PUBLIC);
  await list.add(dl);
  try {
    await dl.start();
  } catch (e) {
    log(`DL_START_FAILED path=${targetFile.path} err=${e}`);
  }
  return dl;
}

function attachBrowserListeners(tab) {
  const br = tab.browser;
  const listener = {
    QueryInterface: ChromeUtils.generateQI([
      Ci.nsIWebProgressListener,
      Ci.nsISupportsWeakReference,
    ]),
    onStateChange(webProgress, request, stateFlags, status) {
      if (stateFlags & Ci.nsIWebProgressListener.STATE_START &&
          stateFlags & Ci.nsIWebProgressListener.STATE_IS_NETWORK) {
        tab.loading = true;
        if (tab.id === state.activeId) {
          hideErrorBanner();
          setProgress(25, true);
          updateToolbar();
        }
      } else if (stateFlags & Ci.nsIWebProgressListener.STATE_STOP &&
                 stateFlags & Ci.nsIWebProgressListener.STATE_IS_WINDOW) {
        tab.loading = false;
        try {
          tab.title = br.contentTitle || br.currentURI?.spec || "Untitled";
          tab.url = br.currentURI?.spec || tab.url;
        } catch (e) {}
        if (status && !Components.isSuccessCode(status) &&
            status !== Cr.NS_BINDING_ABORTED) {
          if (tab.id === state.activeId) {
            showErrorBanner("Could not load page", `${tab.url} (0x${(status >>> 0).toString(16)})`);
          }
        } else {
          recordHistoryVisit(tab.url, tab.title);
        }
        if (tab.id === state.activeId) {
          setProgress(100, true);
          setTimeout(() => setProgress(0, false), 120);
          updateToolbar();
        }
        renderTabsDrawer();
        scheduleSessionSave();
      }
    },
    onProgressChange(webProgress, request, curSelf, maxSelf, curTotal, maxTotal) {
      if (tab.id !== state.activeId || maxTotal <= 0) {
        return;
      }
      const pct = Math.max(20, Math.min(95, Math.round((curTotal / maxTotal) * 100)));
      setProgress(pct, true);
    },
    onLocationChange(webProgress, request, location) {
      if (location) {
        tab.url = location.spec;
        if (tab.id === state.activeId) {
          updateToolbar();
        }
      }
    },
  };
  const bind = () => {
    if (!br.webProgress) {
      setTimeout(bind, 10);
      return;
    }
    br.webProgress.addProgressListener(listener, Ci.nsIWebProgress.NOTIFY_ALL);
    if (tab.pendingUrl) {
      navigateTab(tab, tab.pendingUrl);
      tab.pendingUrl = null;
    }
  };
  bind();
}

function isSessionRestoreEnabled() {
  try {
    return Services.prefs.getBoolPref("feather.session.restoreOnStartup", false);
  } catch (e) {
    return false;
  }
}

function getSessionFilePath() {
  return PathUtils.join(PathUtils.profileDir, SESSION_FILE_NAME);
}

function buildSessionPayload() {
  const entries = [];
  let selectedIndex = 0;
  for (const tab of state.tabs) {
    const rawUrl = (tab.url || "").trim();
    if (!isTrackableUrl(rawUrl) || rawUrl.length > SESSION_MAX_URL_LEN) {
      continue;
    }
    if (tab.id === state.activeId) {
      selectedIndex = entries.length;
    }
    entries.push({
      url: rawUrl,
      title: String(tab.title || rawUrl).slice(0, SESSION_MAX_TITLE_LEN),
    });
    if (entries.length >= SESSION_MAX_TABS) {
      break;
    }
  }
  if (selectedIndex >= entries.length) {
    selectedIndex = Math.max(0, entries.length - 1);
  }
  return {
    version: 1,
    savedAt: Date.now(),
    selectedIndex,
    tabs: entries,
  };
}

function saveSessionNow() {
  if (state.restoringSession || !isSessionRestoreEnabled()) {
    return state.sessionWriteChain;
  }
  const payload = buildSessionPayload();
  const path = getSessionFilePath();
  state.sessionWriteChain = state.sessionWriteChain
    .then(() => IOUtils.writeJSON(path, payload, { tmpPath: `${path}.tmp` }))
    .catch((e) => {
      log(`SESSION_SAVE_ERR ${e}`);
    });
  return state.sessionWriteChain;
}

function scheduleSessionSave() {
  if (state.restoringSession || !isSessionRestoreEnabled()) {
    return;
  }
  if (state.sessionTimer) {
    clearTimeout(state.sessionTimer);
  }
  state.sessionTimer = setTimeout(() => {
    state.sessionTimer = null;
    saveSessionNow();
  }, 350);
}

async function loadSavedSession() {
  if (!isSessionRestoreEnabled()) {
    return null;
  }
  const path = getSessionFilePath();
  try {
    if (!(await IOUtils.exists(path))) {
      return null;
    }
    const stat = await IOUtils.stat(path);
    if (stat.size <= 0 || stat.size > SESSION_MAX_BYTES) {
      log(`SESSION_CORRUPT size=${stat.size}`);
      return null;
    }
    const data = await IOUtils.readJSON(path);
    if (!data || data.version !== 1 || !Array.isArray(data.tabs)) {
      log("SESSION_CORRUPT invalid_schema");
      return null;
    }
    const validTabs = [];
    for (const item of data.tabs) {
      if (!item || typeof item.url !== "string") continue;
      const u = item.url.trim();
      if (!isTrackableUrl(u) || u.length > SESSION_MAX_URL_LEN) {
        log(`SESSION_SKIP_UNSAFE url=${u.slice(0, 64)}`);
        continue;
      }
      validTabs.push({
        url: u,
        title: typeof item.title === "string"
          ? item.title.slice(0, SESSION_MAX_TITLE_LEN)
          : u,
      });
      if (validTabs.length >= SESSION_MAX_TABS) break;
    }
    if (validTabs.length === 0) {
      return null;
    }
    let sel = Number.isInteger(data.selectedIndex) ? data.selectedIndex : 0;
    if (sel < 0 || sel >= validTabs.length) {
      sel = 0;
    }
    return { tabs: validTabs, selectedIndex: sel };
  } catch (e) {
    log(`SESSION_CORRUPT err=${e}`);
    return null;
  }
}

function navigateTab(tab, inputUrl) {
  const spec = normalizeUrlOrSearch(inputUrl);
  tab.url = spec;
  hideErrorBanner();
  if (!tab.browser.webProgress) {
    tab.pendingUrl = spec;
    return;
  }
  try {
    tab.browser.fullZoom = state.zoom;
    const principal = spec.startsWith("file://")
      ? Services.scriptSecurityManager.createNullPrincipal({})
      : Services.scriptSecurityManager.getSystemPrincipal();
    tab.browser.loadURI(Services.io.newURI(spec), {
      triggeringPrincipal: principal,
    });
  } catch (e) {
    log(`loadURI failed for ${spec}: ${e}`);
    showErrorBanner("Invalid address", String(e));
  }
  updateToolbar();
  scheduleSessionSave();
}

function createTab(initialUrl = HOME_URL, activate = true) {
  const br = document.createXULElement("browser");
  br.setAttribute("type", "content");
  br.className = "tab-browser";
  el.browserStack.appendChild(br);

  const tab = {
    id: state.nextId++,
    browser: br,
    url: initialUrl,
    pendingUrl: initialUrl,
    title: "New Tab",
    loading: false,
  };
  state.tabs.push(tab);
  attachBrowserListeners(tab);

  if (activate) {
    switchToTab(tab.id);
  } else {
    br.classList.add("hidden");
  }
  renderTabsDrawer();
  updateToolbar();
  scheduleSessionSave();
  return tab;
}

function switchToTab(id) {
  state.activeId = id;
  hideErrorBanner();
  for (const tab of state.tabs) {
    const active = tab.id === id;
    tab.browser.classList.toggle("hidden", !active);
    if (active) {
      tab.browser.setAttribute("primary", "true");
      tab.browser.focus();
    } else {
      tab.browser.removeAttribute("primary");
    }
  }
  renderTabsDrawer();
  updateToolbar();
  scheduleSessionSave();
}

function closeTab(id) {
  const idx = state.tabs.findIndex((t) => t.id === id);
  if (idx === -1) {
    return;
  }
  const [removed] = state.tabs.splice(idx, 1);
  removed.browser.remove();
  if (state.tabs.length === 0) {
    createTab(HOME_URL, true);
    scheduleSessionSave();
    return;
  }
  if (state.activeId === id) {
    const next = state.tabs[Math.min(idx, state.tabs.length - 1)];
    switchToTab(next.id);
  } else {
    renderTabsDrawer();
    updateToolbar();
    scheduleSessionSave();
  }
}

function applyTheme(theme) {
  state.theme = theme === "light" ? "light" : "dark";
  document.body.classList.toggle("theme-dark", state.theme === "dark");
  document.body.classList.toggle("theme-light", state.theme === "light");
  if (el.menuTheme) {
    el.menuTheme.textContent = `Theme: ${state.theme === "dark" ? "Dark" : "Light"}`;
  }
  try {
    Services.prefs.setStringPref("feather.theme", state.theme);
  } catch (e) {}
}

function toggleTheme() {
  applyTheme(state.theme === "dark" ? "light" : "dark");
}

function applyZoom(next) {
  state.zoom = Math.max(0.5, Math.min(2.0, Math.round(next * 10) / 10));
  const tab = activeTab();
  if (tab?.browser) {
    tab.browser.fullZoom = state.zoom;
  }
  updateToolbar();
}

function runFind(backwards = false) {
  const q = el.findInput.value;
  const tab = activeTab();
  if (!q || !tab?.browser?.contentWindow) {
    return;
  }
  try {
    tab.browser.contentWindow.find(q, false, backwards, true, false, false, false);
  } catch (e) {}
}

function scrollFocusedContentIntoView() {
  const tab = activeTab();
  const doc = tab?.browser?.contentDocument;
  const active = doc?.activeElement;
  if (active && active !== doc.body && active !== doc.documentElement &&
      typeof active.scrollIntoView === "function") {
    try {
      active.scrollIntoView({ block: "center", behavior: "instant" });
    } catch (e) {}
  }
}

const observer = {
  observe(subject, topic, data) {
    switch (topic) {
      case "qnx-navigator-swipe-down":
        openDrawer(el.menuDrawer);
        break;
      case "qnx-navigator-back":
        if (state.dlConfirmResolve) {
          state.dlConfirmResolve(false);
        } else if (state.permResolve) {
          state.permResolve(false);
        } else if (!el.tabsDrawer.classList.contains("hidden") ||
            !el.menuDrawer.classList.contains("hidden") ||
            !el.bookmarksDrawer.classList.contains("hidden") ||
            !el.historyDrawer.classList.contains("hidden") ||
            !el.downloadsDrawer.classList.contains("hidden")) {
          closeDrawers();
        } else if (!el.findBar.classList.contains("hidden")) {
          el.findBar.classList.add("hidden");
        } else if (activeTab()?.browser?.canGoBack) {
          activeTab().browser.goBack();
        }
        break;
      case "qnx-navigator-invoke":
        if (data) {
          createTab(data, true);
          closeDrawers();
          showToast(`Opened ${data}`);
        }
        break;
      case "qnx-window-state":
        if (data === "thumbnail" || data === "invisible") {
          saveSessionNow();
        }
        break;
      case "quit-application-granted":
        saveSessionNow();
        break;
      case "qnx-virtual-keyboard": {
        const physH = Math.max(0, parseInt(data || "0", 10) || 0);
        const dpr = window.devicePixelRatio || 1;
        const cssH = physH > 0 ? Math.round(physH / dpr) : 0;
        document.documentElement.style.setProperty("--vkb-height", `${cssH}px`);
        if (cssH > 0) {
          setTimeout(scrollFocusedContentIntoView, 30);
        }
        break;
      }
      default:
        break;
    }
  },
};

function setupShortcuts() {
  window.addEventListener("keydown", (e) => {
    const mod = e.ctrlKey || e.metaKey;
    const k = e.key.toLowerCase();
    if (mod && k === "l") {
      e.preventDefault();
      closeDrawers();
      el.urlInput.focus();
      el.urlInput.select();
    } else if (mod && k === "t") {
      e.preventDefault();
      closeDrawers();
      createTab(HOME_URL, true);
      el.urlInput.focus();
    } else if (mod && k === "w") {
      e.preventDefault();
      closeTab(state.activeId);
    } else if (mod && k === "r") {
      e.preventDefault();
      activeTab()?.browser?.reload();
    } else if (mod && k === "f") {
      e.preventDefault();
      closeDrawers();
      el.findBar.classList.remove("hidden");
      el.findInput.focus();
    } else if (mod && k === "d") {
      e.preventDefault();
      toggleCurrentBookmark();
    } else if (mod && k === "b") {
      e.preventDefault();
      openDrawer(el.bookmarksDrawer);
    } else if (mod && k === "h") {
      e.preventDefault();
      openDrawer(el.historyDrawer);
    } else if (mod && k === "j") {
      e.preventDefault();
      openDrawer(el.downloadsDrawer);
    } else if (e.altKey && e.key === "ArrowLeft") {
      e.preventDefault();
      if (activeTab()?.browser?.canGoBack) activeTab().browser.goBack();
    } else if (e.altKey && e.key === "ArrowRight") {
      e.preventDefault();
      if (activeTab()?.browser?.canGoForward) activeTab().browser.goForward();
    } else if (e.key === "Escape") {
      closeDrawers();
      el.findBar.classList.add("hidden");
      if (activeTab()?.loading) activeTab().browser.stop();
      if (document.activeElement === el.urlInput) el.urlInput.blur();
    }
  });
}

window.featherBrowser = {
  state,
  openDrawer: (name) => openDrawer(el[`${name}Drawer`]),
  closeDrawers,
  toggleCurrentBookmark,
  clearBrowsingHistory,
  startDownloadUrl,
  applyTheme,
  applyZoom,
  createTab,
  switchToTab,
  closeTab,
  navigateTab,
  saveSessionNow,
  getPlacesCounts: async () => {
    const bms = await lazy.PlacesUtils.bookmarks.search({});
    const urlStr = (u) => typeof u === "string" ? u : u?.href ? u.href : String(u || "");
    const bmCount = bms.filter((b) =>
      b.type === lazy.PlacesUtils.bookmarks.TYPE_BOOKMARK &&
      b.url && !urlStr(b.url).startsWith("place:")
    ).length;
    const rows = await lazy.PlacesUtils.withConnectionWrapper("Feather:cnt", (db) =>
      db.execute("SELECT COUNT(*) AS c FROM moz_places WHERE last_visit_date IS NOT NULL AND hidden = 0")
    );
    return { bookmarks: bmCount, history: rows[0].getResultByName("c") };
  },
};

window.addEventListener("load", () => {
  el.browserStack = document.getElementById("browser-stack");
  el.progressFill = document.getElementById("progress-fill");
  el.errorBanner = document.getElementById("error-banner");
  el.errorTitle = document.getElementById("error-title");
  el.errorDetail = document.getElementById("error-detail");
  el.errorRetry = document.getElementById("error-retry");
  el.errorDismiss = document.getElementById("error-dismiss");
  el.toastBar = document.getElementById("toast-bar");
  el.btnBack = document.getElementById("btn-back");
  el.btnForward = document.getElementById("btn-forward");
  el.urlForm = document.getElementById("url-form");
  el.securityDot = document.getElementById("security-dot");
  el.urlInput = document.getElementById("url-input");
  el.urlClear = document.getElementById("url-clear");
  el.zoomPill = document.getElementById("zoom-pill");
  el.bottomBar = document.getElementById("bottom-bar");
  el.btnReload = document.getElementById("btn-reload");
  el.iconReload = document.getElementById("icon-reload");
  el.iconStop = document.getElementById("icon-stop");
  el.btnTabs = document.getElementById("btn-tabs");
  el.tabCount = document.getElementById("tab-count");
  el.btnMenu = document.getElementById("btn-menu");
  el.backdrop = document.getElementById("drawer-backdrop");
  el.tabsDrawer = document.getElementById("tabs-drawer");
  el.tabsList = document.getElementById("tabs-list");
  el.newTabBtn = document.getElementById("new-tab-btn");
  el.bookmarksDrawer = document.getElementById("bookmarks-drawer");
  el.bookmarksStatus = document.getElementById("bookmarks-status");
  el.bookmarksList = document.getElementById("bookmarks-list");
  el.bmToggleBtn = document.getElementById("bm-toggle-btn");
  el.bmCloseBtn = document.getElementById("bm-close-btn");
  el.historyDrawer = document.getElementById("history-drawer");
  el.historyStatus = document.getElementById("history-status");
  el.historyList = document.getElementById("history-list");
  el.historyClearBtn = document.getElementById("history-clear-btn");
  el.historyCloseBtn = document.getElementById("history-close-btn");
  el.downloadsDrawer = document.getElementById("downloads-drawer");
  el.downloadsDirNote = document.getElementById("downloads-dir-note");
  el.downloadsList = document.getElementById("downloads-list");
  el.dlClearBtn = document.getElementById("dl-clear-btn");
  el.dlCloseBtn = document.getElementById("dl-close-btn");
  el.menuDrawer = document.getElementById("menu-drawer");
  el.menuCloseBtn = document.getElementById("menu-close-btn");
  el.menuBookmark = document.getElementById("menu-bookmark");
  el.menuBookmarks = document.getElementById("menu-bookmarks");
  el.menuHistory = document.getElementById("menu-history");
  el.menuDownloads = document.getElementById("menu-downloads");
  el.menuHome = document.getElementById("menu-home");
  el.menuReload = document.getElementById("menu-reload");
  el.menuSessionRestore = document.getElementById("menu-session-restore");
  el.menuAskDl = document.getElementById("menu-ask-dl");
  el.menuClearCache = document.getElementById("menu-clear-cache");
  el.menuTheme = document.getElementById("menu-theme");
  el.dlConfirmDrawer = document.getElementById("dl-confirm-drawer");
  el.dlConfirmName = document.getElementById("dl-confirm-name");
  el.dlConfirmInfo = document.getElementById("dl-confirm-info");
  el.dlConfirmCancel = document.getElementById("dl-confirm-cancel");
  el.dlConfirmSave = document.getElementById("dl-confirm-save");
  el.permDrawer = document.getElementById("perm-drawer");
  el.permOrigin = document.getElementById("perm-origin");
  el.permDesc = document.getElementById("perm-desc");
  el.permDeny = document.getElementById("perm-deny");
  el.permAllow = document.getElementById("perm-allow");
  el.notifBanner = document.getElementById("notif-banner");
  el.notifTitle = document.getElementById("notif-title");
  el.notifBody = document.getElementById("notif-body");
  el.notifDismiss = document.getElementById("notif-dismiss");
  el.menuFind = document.getElementById("menu-find");
  el.zoomOut = document.getElementById("zoom-out");
  el.zoomReset = document.getElementById("zoom-reset");
  el.zoomIn = document.getElementById("zoom-in");
  el.statusChip = document.getElementById("status-chip");
  el.menuQuit = document.getElementById("menu-quit");
  el.findBar = document.getElementById("find-bar");
  el.findInput = document.getElementById("find-input");
  el.findPrev = document.getElementById("find-prev");
  el.findNext = document.getElementById("find-next");
  el.findClose = document.getElementById("find-close");

  applyTheme(Services.prefs.getStringPref("feather.theme", "dark"));

  el.btnBack.addEventListener("click", () => activeTab()?.browser?.goBack());
  el.btnForward.addEventListener("click", () => activeTab()?.browser?.goForward());
  el.btnReload.addEventListener("click", () => {
    const tab = activeTab();
    if (!tab) return;
    if (tab.loading) tab.browser.stop();
    else tab.browser.reload();
  });
  el.errorRetry.addEventListener("click", () => {
    hideErrorBanner();
    activeTab()?.browser?.reload();
  });
  el.errorDismiss.addEventListener("click", hideErrorBanner);
  el.urlForm.addEventListener("submit", (e) => {
    e.preventDefault();
    const tab = activeTab();
    if (tab) navigateTab(tab, el.urlInput.value);
    el.urlInput.blur();
  });
  el.urlInput.addEventListener("focus", () => {
    el.urlInput.select();
    updateUrlClearButton();
  });
  el.urlInput.addEventListener("input", updateUrlClearButton);
  el.urlInput.addEventListener("blur", () => {
    setTimeout(() => {
      updateUrlClearButton();
      if (document.activeElement !== el.urlInput) {
        const tab = activeTab();
        if (tab) el.urlInput.value = tab.url === HOME_URL ? "" : tab.url;
      }
    }, 120);
  });
  el.urlClear?.addEventListener("click", () => {
    el.urlInput.value = "";
    updateUrlClearButton();
    el.urlInput.focus();
  });
  el.zoomPill?.addEventListener("click", () => applyZoom(1.0));
  if (el.bottomBar) {
    let barTouchX = 0;
    let barTouchY = 0;
    el.bottomBar.addEventListener("touchstart", (e) => {
      if (e.touches.length === 1) {
        barTouchX = e.touches[0].clientX;
        barTouchY = e.touches[0].clientY;
      }
    }, { passive: true });
    el.bottomBar.addEventListener("touchend", (e) => {
      if (state.tabs.length <= 1 || e.changedTouches.length !== 1) return;
      const dx = e.changedTouches[0].clientX - barTouchX;
      const dy = e.changedTouches[0].clientY - barTouchY;
      if (Math.abs(dx) >= 48 && Math.abs(dx) > Math.abs(dy) * 1.5) {
        const idx = state.tabs.findIndex((t) => t.id === state.activeId);
        if (idx >= 0) {
          const nextIdx = (idx + (dx < 0 ? 1 : -1) + state.tabs.length) % state.tabs.length;
          switchToTab(state.tabs[nextIdx].id);
          showToast(`Tab ${nextIdx + 1}/${state.tabs.length}`);
        }
      }
    }, { passive: true });
  }
  el.btnTabs.addEventListener("click", () => openDrawer(el.tabsDrawer));
  el.btnMenu.addEventListener("click", () => openDrawer(el.menuDrawer));
  el.backdrop.addEventListener("click", closeDrawers);
  el.menuCloseBtn.addEventListener("click", closeDrawers);
  el.bmCloseBtn.addEventListener("click", closeDrawers);
  el.historyCloseBtn.addEventListener("click", closeDrawers);
  el.dlCloseBtn.addEventListener("click", closeDrawers);
  el.newTabBtn.addEventListener("click", () => {
    createTab(HOME_URL, true);
    closeDrawers();
    el.urlInput.focus();
  });
  el.menuBookmark.addEventListener("click", () => toggleCurrentBookmark());
  el.bmToggleBtn.addEventListener("click", () => toggleCurrentBookmark());
  el.menuBookmarks.addEventListener("click", () => openDrawer(el.bookmarksDrawer));
  el.menuHistory.addEventListener("click", () => openDrawer(el.historyDrawer));
  el.historyClearBtn.addEventListener("click", () => clearBrowsingHistory());
  el.menuDownloads.addEventListener("click", () => openDrawer(el.downloadsDrawer));
  el.dlClearBtn.addEventListener("click", async () => {
    if (state.downloadList) {
      await state.downloadList.removeFinished();
      renderDownloadsDrawer();
    }
  });
  el.menuHome.addEventListener("click", () => {
    if (activeTab()) navigateTab(activeTab(), HOME_URL);
    closeDrawers();
  });
  el.menuReload.addEventListener("click", () => {
    activeTab()?.browser?.reload();
    closeDrawers();
  });
  el.menuTheme.addEventListener("click", toggleTheme);
  el.menuSessionRestore.addEventListener("click", () => {
    const next = !isSessionRestoreEnabled();
    Services.prefs.setBoolPref("feather.session.restoreOnStartup", next);
    updatePreferenceLabels();
    if (next) {
      saveSessionNow();
    }
    showToast(`Session restore: ${next ? "On" : "Off"}`);
  });
  el.menuAskDl.addEventListener("click", () => {
    const next = !isAlwaysAskDownloads();
    Services.prefs.setBoolPref("browser.download.always_ask_before_handling_new_types", next);
    updatePreferenceLabels();
    showToast(`Ask before download: ${next ? "On" : "Off"}`);
  });
  el.menuClearCache?.addEventListener("click", () => {
    try {
      Services.cache2.clear();
      log("CACHE_CLEARED=1");
      closeDrawers();
      showToast("Cache cleared");
    } catch (e) {
      log(`CACHE_CLEAR_ERR ${e}`);
      showToast("Failed to clear cache");
    }
  });
  el.dlConfirmCancel.addEventListener("click", () => state.dlConfirmResolve?.(false));
  el.dlConfirmSave.addEventListener("click", () => state.dlConfirmResolve?.(true));
  el.permDeny.addEventListener("click", () => state.permResolve?.(false));
  el.permAllow.addEventListener("click", () => state.permResolve?.(true));
  el.notifBanner.querySelector(".notif-copy").addEventListener("click", () => {
    const active = state.activeNotif;
    if (active) {
      try {
        active.listener?.observe(null, "alertclickcallback", active.cookie || "");
        active.callbacks?.onAlertClick();
      } catch (e) {}
    }
    hideNotifBanner("clicked");
  });
  el.notifDismiss.addEventListener("click", () => hideNotifBanner("closed"));
  updatePreferenceLabels();
  el.menuFind.addEventListener("click", () => {
    closeDrawers();
    el.findBar.classList.remove("hidden");
    el.findInput.focus();
  });
  el.zoomOut.addEventListener("click", () => applyZoom(state.zoom - 0.1));
  el.zoomReset.addEventListener("click", () => applyZoom(1.0));
  el.zoomIn.addEventListener("click", () => applyZoom(state.zoom + 0.1));
  el.menuQuit.addEventListener("click", () =>
    Services.startup.quit(Ci.nsIAppStartup.eAttemptQuit));
  el.findPrev.addEventListener("click", () => runFind(true));
  el.findNext.addEventListener("click", () => runFind(false));
  el.findInput.addEventListener("keydown", (e) => {
    if (e.key === "Enter") {
      e.preventDefault();
      runFind(e.shiftKey);
    }
  });
  el.findClose.addEventListener("click", () => el.findBar.classList.add("hidden"));

  Services.obs.addObserver(observer, "qnx-navigator-swipe-down");
  Services.obs.addObserver(observer, "qnx-navigator-back");
  Services.obs.addObserver(observer, "qnx-navigator-invoke");
  Services.obs.addObserver(observer, "qnx-virtual-keyboard");
  Services.obs.addObserver(observer, "qnx-window-state");
  Services.obs.addObserver(observer, "quit-application-granted");
  setupShortcuts();
  registerFeatherXpcomOverrides();
  initDownloads();

  const startUrlEnv = env.get("QNX_BROWSER_START_URL");
  const startUrl = startUrlEnv || HOME_URL;

  (async () => {
    let restored = false;
    if (!startUrlEnv && isSessionRestoreEnabled()) {
      const saved = await loadSavedSession();
      if (saved && saved.tabs.length > 0) {
        state.restoringSession = true;
        try {
          const created = [];
          for (const item of saved.tabs) {
            created.push(createTab(item.url, false));
          }
          const selTab = created[saved.selectedIndex] || created[0];
          switchToTab(selTab.id);
          restored = true;
          log(`SESSION_RESTORED count=${created.length} selected=${saved.selectedIndex}`);
        } finally {
          state.restoringSession = false;
        }
      }
    }
    if (!restored) {
      createTab(startUrl, true);
    }
    Services.obs.notifyObservers(null, "qnx-browser-ready", "");
  })();

  window.addEventListener("unload", () => saveSessionNow(), { once: true });


}, { once: true });
