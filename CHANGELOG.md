# Changelog

All notable changes to this repository will be documented here.
Format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

### Added
- Initial open-source export of self-written kernel drivers (HX83102E touch, sgm-bl backlight, qpnp-lcdb regulator).
- Kernel patches against upstream Linux 7.3.9, including Venus encoder quirk reference patch.
- Boot image toolchain: unpack/pack, manifest, 31-item image assertions, hybrid DTB generation, GPT helpers.
- Userspace fixes: GDM graphics wait, polkit/udev desktop mount, power-key daemon, modem/Wi-Fi init.
- Sanitized hardware facts, build guide, working discipline and project retrospective.

### Notes
- No vendor binaries, firmware blobs, device backups or credentials are included.
- Repository initialized locally only; no remote configured.
