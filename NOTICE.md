# Notices, provenance, and licensing

## Upstream origin

Feather is a modification of Mozilla Gecko. The source baseline is:

- Repository: `https://github.com/mozilla-firefox/firefox`
- Commit: `4f6c8bb9a859667fd209b81d795a962dbf656807`
- Product version: Gecko 163.0a1

The patch in `patches/` modifies files that are part of Gecko. Those files
retain their original Mozilla Public License 2.0 headers. The full MPL 2.0 text
is in `licenses/MPL-2.0.txt`. The upstream Gecko `LICENSE` notice is preserved
in `licenses/MOZILLA-LICENSE.txt`.

MPL 2.0 is a file-level copyleft license. Modified Gecko files remain covered by
MPL 2.0. This repository does not remove or replace any upstream license notice.

## Third-party components

The patch references or modifies third-party components that remain under their
own licenses, including:

- NSS and NSPR (Mozilla Public License 2.0);
- SpiderMonkey and the Rust crates shipped by Gecko;
- libcubeb (ISC license);
- FreeType, Skia, libpng, libvpx, libaom, libyuv, ICU, and other Gecko
  dependencies under their respective upstream licenses.

No new third-party source trees are vendored in this repository. Obtain the
complete dependency notices from the corresponding upstream Gecko revision.

## Feather-specific material

The following material was created for the Feather port:

- `widget/qnx/` QNX widget backend;
- `mobile/qnx/` browser launcher, chrome, preferences, packaging metadata, and
  icons;
- build and packaging scripts in `build/`;
- documentation in this repository;
- the Feather logo and icon assets.

The Feather-specific source files that carry an MPL 2.0 header are provided
under MPL 2.0. The remaining Feather-specific files are Copyright (c) 2026 the
Feather project author. No separate outbound license is declared for those
files in this repository. The project author should confirm the intended
license before redistribution outside this repository.

The Feather logo was supplied by the project author. The preserved original is
`mobile/qnx/packaging/feather_logo_orig.png`, SHA-256
`ee6e06920479badee707c1390782bd4f68c48b572f09b3b8d008701df9e92a24`.
No claim is made that it is derived from any Mozilla or BlackBerry asset.

## Trademarks

Mozilla, Firefox, Gecko, BlackBerry, QNX, and related names and logos are
trademarks of their respective owners. This project is independent and is not
affiliated with, sponsored by, or endorsed by Mozilla, BlackBerry, or QNX.

The upstream Gecko notice states:

> You are not granted rights or licenses to the trademarks of the Mozilla
> Foundation or any party, including without limitation the Firefox name or
> logo.

## What is not included

This repository does not include:

- the full Firefox/Gecko source tree or history;
- build outputs, BAR packages, symbol files, or object trees;
- BlackBerry SDKs, debug tokens, signing keys, or credentials;
- device logs, screenshots, profiling captures, or development reports;
- private keys, tokens, local absolute paths, or personal device data.

## Reporting a licensing concern

If you believe a file in this repository is misattributed or cannot be
redistributed, open an issue identifying the file and the basis for the concern.
The file will be reviewed and, if necessary, removed while the issue is
resolved.
