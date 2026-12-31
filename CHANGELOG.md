# Changelog

All notable changes to this project are documented here. Each version
links to its full release notes on GitHub.

The format is based on [Keep a Changelog](https://keepachangelog.com/).

## Unreleased

- A setting changed at the moment when the app looked through its settings, which it
  did every 30 seconds, could take 20 seconds or more to save, and the app stood still
  that long. The app no longer looks on a timer: the camera tells it about each change.

## 1.2.22 - 2026-12-23

- Changes to the app; still upstream v0.0.0-20261024220952-b3bc704ef0ee.
- **Security:** another website could change the app's settings through the
  browser of somebody who was logged in to the camera. Changes now need the
  header `X-WireGuard-Action`, which other websites can't send. Scripts that change
  settings through `api/` must send it too, with any value.
  The camera's own API can still be misused this way, which Axis
  [can't change](https://www.axis.com/files/faq/Advisory_Cross-Site_Request_Forgery.pdf):
  don't open other websites while logged in as an administrator.
- New **Preshared Key** setting for servers that use one for this camera. It is empty by default, hidden after saving like the private key, and read from an imported `.conf` file. A key that is not 44 characters of base64 is refused.
- Importing a `.conf` file with several peers now takes all values from the first one and says so, and an empty line such as `Endpoint =` no longer takes the next line as its value.
- The app's settings API now answers with an error when a setting could not be saved, instead of `OK`.
- Stopping the VPN process now signals its whole process group (the child is started with setpgid, the bridge uses kill(-pid)), so helper processes are not left running after a stop or restart, as in the OpenVPN and OpenConnect apps.
- The config file with the private key is now created owner-only (0600) from the start, instead of being tightened after it is written. A file left by an older build is tightened on the next write.
- Declared minimum AXIS OS (`compatibleOsVersions`) lowered from 12.10.68 to 11.11, the oldest AXIS OS the app is device-tested on. AXIS OS before 12.10 ignores the field; on 10.x the settings page cannot reach the app (reverse proxies need 11.8 or later).
- A setting changed through the camera's own API (`param.cgi`) in the moment the
  app starts is now used about 5 seconds later. Before, the app could miss it
  and work with the old value until its next restart.
- New look for the app's page, like Event Engine and the camera's own pages: a
  menu on the left (Connection, Settings, Log), the state of the tunnel always
  at the top, and a layout for phones. An app that is not set up yet opens on
  Settings. All settings and functions are the same.
- Update check: it compares versions like 1.2.3-1 and 1.2.3-2 correctly, takes the
  installed version from the camera, asks GitHub at most once a day, and a version
  can be dismissed.
- The menu can be reduced to its icons, with the button at the left of the header.
- Asked to stop while it was still starting, as right after an update, the app
  could miss that and stop only after up to 90 seconds. It now stops at once.
- Opened right after a start, the page could say that no key or password was saved. It now asks
  the app again until it answers.
- When the **Listen Port** was already in use on the camera, for example by another VPN app, the
  tunnel could now and then start on some other port instead. It is now always an error, and the
  log says so: set another port then.
- After an update, the browser fetches the page's new style and script files by itself.
  Before, it could go on using the old ones, and the page looked wrong until a forced refresh.

## 1.2.21 - 2026-11-29

- Settings can no longer hold a line break, whoever set it (settings page,
  API or `param.cgi`): the app removes it within 30 s. AXIS OS cannot read a
  line break back from a setting, so the next install or upgrade failed,
  AXIS OS removed the app, and installing it again could fail the same way.
- Update to upstream v0.0.0-20261024220952-b3bc704ef0ee.
- The private key never leaves the camera. `param.cgi` lists it as `******`,
  the settings API returns it blank with `PrivateKeySet`, and the settings page
  shows the camera's public key instead. Before, both returned the key in
  clear text, although the README said it was hidden.
- Saving with the key field blank keeps the saved key. **Remove saved key** on
  the settings page deletes it, through `param.cgi` or, on devices without it,
  the app's settings API.

## 1.2.20 - 2026-11-13

- Update to upstream v0.0.0-20261024220952-b3bc704ef0ee.
- Fix HTTPS over the tunnel on AXIS OS 13. Its web server answers `127.0.0.1`
  in plain HTTP on every port, 443 included, so HTTPS to the camera through
  the tunnel failed. Forwarded ports and the inbound SOCKS5 proxy now connect
  to `[::1]`, which every AXIS OS version serves like the network (with TLS on
  443). Forwarded ports fall back to `127.0.0.1` for services that listen only
  there (such as port 80 on an HTTPS-only device).
- The inbound SOCKS5 proxy no longer reaches services that listen only on
  `127.0.0.1`, such as apps' settings back ends, which have no login of their
  own; a peer on the VPN could otherwise read or change them without the
  camera's credentials. For services that listen only on IPv4 it falls back to
  `127.0.0.2`, so every service reachable from the camera's LAN stays
  reachable over the VPN.

## [1.2.19] - 2026-11-11 - Local forwards for syslog

- New **Local Forwards** setting: fixed TCP/UDP relays from `127.0.0.1` on
  the camera to a host through the tunnel, written as comma-separated
  `proto:localport:host:port`. Use it for camera services that cannot use a
  proxy, mainly remote syslog: add `udp:5514:<server-tunnel-ip>:514`, then in
  **System > Logs > Remote system log** set the server to `127.0.0.1`, protocol
  UDP and port `5514`. The destination must be inside **Allowed IPs**
  ([#9](https://github.com/Mo3he/Axis_Cam_WireGuard/issues/9)).
- NTP still cannot be routed through the tunnel: the camera always sends it to
  port 123, which an unprivileged app cannot listen on.

## 1.2.18 - 2026-10-26

- Update to upstream v0.0.0-20261024220952-b3bc704ef0ee.

## 1.2.17 - 2026-10-07

- Update to upstream v0.0.0-20261006164505-2631ce99a06f.

## [1.2.16] - 2026-09-25 - Private key no longer written to the system log

- Security fix: earlier versions wrote the WireGuard **private key** to the
  camera's system log in plain text. Because AXIS OS reports every app
  parameter whenever any setting is saved, this happened on every save from the
  Settings page, not only when the key was changed. Recorders and other devices
  without `param.cgi` save through the app's own endpoint and were not affected.
  The log now records only whether a key is set.
- **If you have shared a system log or server report from a camera running an
  earlier version** (for example with support), treat that key as exposed:
  generate a new key pair, update the camera and the peer, and remove the old
  public key from the peer.

## [1.2.15] - 2026-09-14 - Startup retry and configurable MTU

- Fix: the tunnel now recovers on its own when it fails to start. Previously a
  failed start was final, and the app only tried again if the configuration
  changed, so a camera that booted before its network was ready stayed
  disconnected until someone restarted the app. This mattered most on cellular
  uplinks, where the endpoint hostname cannot be resolved yet at boot. The app
  now retries every 30 seconds until the tunnel comes up. A camera that has not
  been configured yet does not retry.
- The tunnel **MTU** is now configurable, under Settings or through the `MTU`
  parameter. It defaults to `1420` as before, so existing installations are
  unchanged. Lower it when the tunnel reports connected but traffic stalls or is
  unreliable under load, which is common on cellular and other constrained
  paths; `1320` is a good starting point. Values outside 576 to 1500 fall back to
  the default. An `MTU` line in an imported `.conf` is picked up automatically.

Both issues were reported, diagnosed and field-tested by
[@ascnetops](https://github.com/ascnetops) across 12 AXIS Q61-E cameras on
cellular uplinks. See [#13](https://github.com/Mo3he/Axis_Cam_WireGuard/issues/13).

## 1.2.14 - 2026-08-21

- Update to upstream v0.0.0-20260522210424-ecfc5a8d5446.

## [1.2.13] - 2026-08-19 - Configurable forwarded ports

- The directly forwarded ports are now configurable instead of fixed at 80, 443,
  and 554. Add port 22 to reach SSH over WireGuard, or any other camera service.
  Set them under **Forwarded Ports** in Settings, or through the `ForwardPorts`
  parameter. Up to 16 ports; clearing the field restores the default.

## [1.2.12] - 2026-07-24 - Save settings on recorder / access-control devices

- Fix: settings can now be saved on Axis devices that do not expose
  `/axis-cgi/param.cgi`, such as recorder/NVR products (e.g. S3008) and
  access-control controllers (e.g. A1610, A1710, A1810). The web UI previously
  appeared unable to persist configuration on those devices.
- The app now exposes a small settings endpoint at
  `/local/wireguardconfig/api/settings` through a manifest reverse-proxy. The
  web UI uses `param.cgi` when available and transparently falls back to this
  endpoint when it is not, writing configuration through the ACAP parameter
  store. The embedded server listens on port 2203 to stay clear of the other
  VPN ACAPs' settings servers.

## [1.2.11-Signed] - 2026-07-21 - WireGuard VPN 1.2.11 (Signed)

- Packages are now signed with the Axis ACAP signing service and install
  normally on AXIS OS 12.10 and later.
- Vendor updated to `moshe@mohome.net` with the registered vendor ID.
- The `acap3` variant remains unsigned (manifest schema v1.x).
- Upgrading from an earlier unsigned version can fail with "Couldn't
  install: app" (device log: "Vendor ID in manifest does not match the
  vendor ID of the previous version"). Back up your config, uninstall the
  old version, then install this one.

## [1.2.11] - 2026-07-07 - AXIS OS 13 ready

## [1.2.10] - 2026-05-11

## [1.2.9] - 2026-04-23

## [1.2.8] - 2026-04-17 - WireGuard VPN v1.2.8

## [1.2.7] - 2026-04-17 - User-configurable proxy ports

## [1.2.6] - 2026-04-17

## [1.2.5] - 2026-04-16

## [1.2.4] - 2026-04-14

## [1.2.1] - 2026-04-14 - WireGuard VPN v1.2.1

## [1.2.0] - 2026-04-13 - ZeroTier-style web UI

## [1.1.0] - 2026-04-12 - Axis OS 12 support (no root)

## [1.0.0] - 2025-04-17

[1.2.16]: https://github.com/Mo3he/Axis_Cam_WireGuard/releases/tag/v1.2.16
[1.2.11]: https://github.com/Mo3he/Axis_Cam_WireGuard/releases/tag/v1.2.11
[1.2.10]: https://github.com/Mo3he/Axis_Cam_WireGuard/releases/tag/v1.2.10
[1.2.9]: https://github.com/Mo3he/Axis_Cam_WireGuard/releases/tag/v1.2.9
[1.2.8]: https://github.com/Mo3he/Axis_Cam_WireGuard/releases/tag/v1.2.8
[1.2.7]: https://github.com/Mo3he/Axis_Cam_WireGuard/releases/tag/v1.2.7
[1.2.6]: https://github.com/Mo3he/Axis_Cam_WireGuard/releases/tag/v1.2.6
[1.2.5]: https://github.com/Mo3he/Axis_Cam_WireGuard/releases/tag/v1.2.5
[1.2.4]: https://github.com/Mo3he/Axis_Cam_WireGuard/releases/tag/v1.2.4
[1.2.1]: https://github.com/Mo3he/Axis_Cam_WireGuard/releases/tag/v1.2.1
[1.2.0]: https://github.com/Mo3he/Axis_Cam_WireGuard/releases/tag/v1.2.0
[1.1.0]: https://github.com/Mo3he/Axis_Cam_WireGuard/releases/tag/v1.1.0
[1.0.0]: https://github.com/Mo3he/Axis_Cam_WireGuard/releases/tag/V1.0.0
