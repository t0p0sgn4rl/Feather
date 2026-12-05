// BlackBerry 10 Native Browser Preferences for Gecko 163 on Q10 (Feather)
pref("toolkit.defaultChromeURI", "chrome://qnxbrowser/content/browser.xhtml");
pref("toolkit.defaultChromeFeatures", "chrome,dialog=no,width=360,height=360");

pref("general.useragent.override", "Mozilla/5.0 (Mobile; QNX; rv:163.0) Gecko/163.0 Firefox/163.0");

// Single-process execution (e10s disabled)
pref("browser.tabs.remote.autostart", false);
pref("browser.tabs.remote.autostart.2", false);
pref("browser.tabs.remote.separateFileUriProcess", false);
pref("browser.tabs.remote.separatePrivilegedMozillaWebContentProcess", false);
pref("dom.ipc.processPrelaunch.enabled", false);
pref("dom.ipc.processCount", 1);
pref("fission.autostart", false);
pref("media.rdd-process.enabled", false);
pref("media.utility-process.enabled", false);
pref("network.process.enabled", false);
pref("layers.gpu-process.enabled", false);
pref("security.sandbox.content.level", 0);

// WebRender + SWGL software compositor + single-process APZ & mobile viewport
pref("gfx.webrender.software", true);
pref("gfx.webrender.enabled", false);
pref("gfx.webrender.all", false);
pref("gfx.webrender.compositor", false);
pref("layers.offmainthreadcomposition.enabled", true);
pref("layers.offmainthreadcomposition.force-disabled", false);
pref("layers.async-pan-zoom.enabled", true);
pref("gfx.content.azure.backends", "skia");
pref("gfx.canvas.azure.backends", "skia");

// Mobile viewport, scaling, pinch/zoom, and coarse touch pointer media queries
pref("dom.meta-viewport.enabled", true);
pref("browser.viewport.desktopWidth", 980);
pref("apz.allow_zooming", true);
pref("apz.allow_zooming_out", true);
pref("dom.w3c_touch_events.enabled", 1);
pref("apz.touch_start_tolerance", "0.1");
pref("ui.primaryPointerCapabilities", 1);
pref("ui.allPointerCapabilities", 1);
pref("ui.touchDeviceSupportPresent", 1);

// QNX system fonts (FreeType2)
pref("gfx.bundled-fonts.activate", 0);
pref("font.default.x-western", "sans-serif");
pref("font.name.sans-serif.x-western", "DejaVu Sans");
pref("font.name.serif.x-western", "DejaVu Serif");
pref("font.name.monospace.x-western", "DejaVu Sans Mono");
pref("gfx.font_rendering.opentype_svg.enabled", true);

// Disable desktop telemetry/updater/devtools/experiments startup clutter
pref("browser.startup.firstrunSkipsHomepage", true);
pref("browser.startup.page", 0);
pref("toolkit.startup.max_resumed_crashes", -1);
pref("browser.suppress_first_window_animation", true);
pref("browser.laterrun.enabled", false);
pref("startup.homepage_welcome_url", "");
pref("startup.homepage_welcome_url.additional", "");
pref("network.dns.native-is-localhost", false);
pref("app.update.enabled", false);
pref("app.update.auto", false);
pref("app.normandy.enabled", false);
pref("app.shield.optoutstudies.enabled", false);
pref("nimbus.rollouts.enabled", false);
pref("nimbus.telemetry.targetingContextEnabled", false);
pref("devtools.performance.popup.feature-flag", false);
pref("devtools.jsonview.enabled", false);
pref("devtools.policy.disabled", true);
pref("places.loglevel", "Warn");
pref("datareporting.healthreport.uploadEnabled", false);
pref("datareporting.policy.dataSubmissionEnabled", false);
pref("toolkit.telemetry.enabled", false);
pref("toolkit.telemetry.unified", false);
pref("toolkit.telemetry.archive.enabled", false);
pref("toolkit.telemetry.bhrPing.enabled", false);
pref("toolkit.telemetry.firstShutdownPing.enabled", false);
pref("toolkit.telemetry.newProfilePing.enabled", false);
pref("toolkit.telemetry.shutdownPingSender.enabled", false);
pref("toolkit.telemetry.updatePing.enabled", false);
pref("toolkit.telemetry.reportingpolicy.firstRun", false);
pref("extensions.enabledScopes", 0);
pref("extensions.systemAddon.update.enabled", false);
pref("browser.shell.checkDefaultBrowser", false);
pref("browser.dom.window.dump.enabled", true);
pref("devtools.console.stdout.content", true);
pref("devtools.console.stdout.chrome", true);

// Persistent Places (bookmarks & history)
pref("places.history.enabled", true);

// Downloads -> BB10 shared downloads directory
pref("browser.download.folderList", 2);
pref("browser.download.dir", "/accounts/1000/shared/downloads");
pref("browser.download.useDownloadDir", true);
pref("browser.download.always_ask_before_handling_new_types", false);
pref("browser.download.start_downloads_in_tmp_dir", false);
pref("browser.download.force_save_internally_handled_attachments", true);
pref("browser.download.enable_spam_prevention", false);

// Optional tab session restore (disabled by default)
pref("feather.session.restoreOnStartup", false);

// Qualcomm OpenMAX IL hardware H.264 decoder (Milestone H experimental;
// standalone OMX probe passes, Gecko OmxDataDecoder integration stalls at total=0
// so kept gated off until Milestone I).
pref("media.omx.core-lib-path", "/base/lib/libOmxCore.so");
pref("media.omx.enabled", false);
