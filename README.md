# WireGuard ACAP for Axis Cameras

[![Release](https://img.shields.io/github/v/release/Mo3he/Axis_Cam_WireGuard?style=flat)](https://github.com/Mo3he/Axis_Cam_WireGuard/releases)
[![License](https://img.shields.io/github/license/Mo3he/Axis_Cam_WireGuard?style=flat)](LICENSE)
[![Build](https://github.com/Mo3he/Axis_Cam_WireGuard/actions/workflows/build.yml/badge.svg)](https://github.com/Mo3he/Axis_Cam_WireGuard/actions/workflows/build.yml)
[![Super-Linter](https://github.com/Mo3he/Axis_Cam_WireGuard/actions/workflows/super-linter.yml/badge.svg)](https://github.com/Mo3he/Axis_Cam_WireGuard/actions/workflows/super-linter.yml)
[![Sponsor](https://img.shields.io/badge/Sponsor%20My%20Work-EA4AAA?style=flat&logo=github&logoColor=white)](https://github.com/sponsors/Mo3he)
[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-FFDD00?style=flat&logo=buy-me-a-coffee&logoColor=black)](https://www.buymeacoffee.com/mo3he)

A WireGuard VPN client that runs directly on Axis cameras as an ACAP
application, enabling secure remote access without requiring any other equipment
or network configuration. WireGuard achieves this in a secure, simple, and
lightweight way.

**[Visit the Homepage](https://axis.mohome.net/Axis_Cam_WireGuard/)**

> **Disclaimer:** Independent, community-developed ACAP package. Not an official
> Axis product and not affiliated with, endorsed by, or supported by Axis
> Communications AB or the WireGuard project. Use at your own risk.

> **WireGuard Notice:** WireGuard is a registered trademark of Jason A.
> Donenfeld. This package independently redistributes
> [wireguard-go](https://github.com/WireGuard/wireguard-go) and related
> components under the MIT License and is not affiliated with, endorsed by, or
> supported by the WireGuard project or Jason A. Donenfeld. For the official
> WireGuard project, visit [wireguard.com](https://www.wireguard.com).

## Table of Contents

- [Overview](#overview)
- [Compatibility](#compatibility)
- [Installation](#installation)
- [Configuration](#configuration)
- [Config API](#config-api)
- [Ports & security](#ports--security)
- [How it works](#how-it-works)
- [Build from source](#build-from-source)
- [Links](#links)
- [License](#license)

## Overview

The app runs entirely in userspace using
[wireguard-go](https://github.com/WireGuard/wireguard-go) +
[gVisor netstack](https://gvisor.dev/), which means:

- **No root required:** runs as the standard unprivileged `sdk` ACAP user (ACAP
  4 builds).
- **Compatible with AXIS OS 9.x–10.x (ACAP 3 build, armv7hf) and 11.11–13:**
  see the Compatibility section below.
- **No kernel TUN device:** all networking is handled inside the process.

## Compatibility

| Build | AXIS OS | Architecture | Notes |
|---|---|---|---|
| ACAP 4 (native SDK) | 11.11 – 13 | aarch64 | Standard build |
| ACAP 4 (native SDK) | 11.11 – 13 | armv7hf | Standard build |
| ACAP 3 (legacy SDK) | 9.x – 10.x | armv7hf | Legacy cameras (`EmbeddedDevelopment.Version=2.x`) |

> Most cameras use the **ACAP 4** build. Use the **ACAP 3** build only on legacy
> cameras that don't support ACAP 4 (typically AXIS OS 9–10).
>
> On the ACAP 3 build the settings page cannot show the public key of a saved
> private key, and has no **Remove saved key** button for it. Copy the public key
> when you generate or paste the key. To remove a saved private key, set
> `root.wireguardconfig.PrivateKey` to an empty value with `param.cgi`. A saved
> preshared key has its own **Remove saved preshared key** button.
>
> **aarch64 cameras on AXIS OS 10.x:** no package fits. The ACAP 3 build is
> armv7hf only, and the settings page of the ACAP 4 package needs AXIS OS 11.8
> or later. Upgrade the camera to AXIS OS 11.11 LTS or later and use the ACAP 4
> build.

The ACAP 4 package declares AXIS OS 11.11, the oldest version it is tested on, as
its minimum (enforced from AXIS OS 12.10). It still installs on 10.x, but the
settings page cannot reach the app there because that needs AXIS OS 11.8 or
later.

Tested on AXIS OS 11.11, 12.11 and 13.

## Installation

> **Signed packages:** The standard `aarch64` and `armv7hf` release packages
> are signed with the Axis ACAP signing service and install normally on AXIS OS
> 12.10 and later. The `_acap3` package for legacy cameras is unsigned.
>
> **Upgrading from an earlier version?** The signing vendor changed, so
> installing over a previously installed unsigned build can fail with
> **"Couldn't install: app"** (device log: *"Vendor ID in manifest does not
> match the vendor ID of the previous version"*). To upgrade: back up your app
> configuration, **uninstall** the old version, then install the signed one.

Download the `.eap` for your camera from the
[latest release](https://github.com/Mo3he/Axis_Cam_WireGuard/releases/latest) and
install via the camera's web interface under **Apps -> Add app**.

> [!NOTE]
> EAP files are not included in the repository. Always download from the
> [Releases](https://github.com/Mo3he/Axis_Cam_WireGuard/releases) page.

| SDK | Architecture | File |
|---|---|---|
| ACAP 4 (OS 11.11 – 13) | aarch64 | `signed_WireGuard_VPN_<version>_aarch64.eap` |
| ACAP 4 (OS 11.11 – 13) | armv7hf | `signed_WireGuard_VPN_<version>_armv7hf.eap` |
| ACAP 3 (OS 9.x – 10.x) | armv7hf | `WireGuard_VPN_<version>_armv7hf_acap3.eap` |

The settings page tells when there is a newer version. For that, the browser that
shows the page (not the camera) asks GitHub for the newest release, at most once a day
and when you press *Check for updates*. GitHub then sees your browser's IP address
and the camera's address as you typed it (`Origin`, for example `http://192.168.1.50`).

## Configuration

Open the app's settings page in the camera web UI and fill in:

| Parameter | Description |
|---|---|
| **Private Key** | Your WireGuard private key for this camera (keep secret) |
| **Listen Port** | Local UDP port (default: `51820`) |
| **Endpoint** | WireGuard server address and port, e.g. `vpn.example.com:51820` |
| **Peer Public Key** | Public key of your WireGuard server |
| **Preshared Key** | Optional extra key shared with the server for this camera (`wg genpsk`). It must be the same on both sides. Empty by default: no preshared key |
| **Allowed IPs** | Routes to send through the VPN (default: `0.0.0.0/0` for all traffic) |
| **Client IP** | This camera's IP address on the VPN network, e.g. `10.0.0.2/24` |
| **HTTP Proxy Port** | Port for the HTTP CONNECT proxy on localhost (default: `8080`) |
| **Outbound SOCKS5 Port** | Port for the outbound SOCKS5 proxy on localhost (default: `1080`) |
| **MTU** | Tunnel MTU (default: `1420`, valid range `576` to `1500`) |
| **Forwarded Ports** | Camera ports reachable over WireGuard (default: `80,443,554`) |
| **Local Forwards** | Fixed TCP/UDP relays from `127.0.0.1` on the camera to a host through the tunnel, as comma-separated `proto:localport:host:port` (e.g. `udp:5514:10.0.0.1:514`). Local ports must be `1024` or above. Empty by default |

The Private Key field appears blank when you revisit the settings: the key never
leaves the camera, and neither `param.cgi` nor the app's API returns it. The
settings page shows the camera's **public key** instead. Leave the field blank
to keep the saved key; click **Remove saved key** to delete it (the tunnel stops
until a new key is saved). The Preshared Key is hidden the same way: leave it
blank to keep the saved one, and click **Remove saved preshared key** if the
server stops using it. A preshared key is 44 characters long; the settings page
and the app's own API refuse anything else. `param.cgi` saves it as it is, and
the app log then shows `invalid preshared key`. This works on devices without `param.cgi` too: the
page falls back to the app's own settings API.

> [!TIP]
> Click **Import .conf** on the settings page to load all fields from a standard
> WireGuard `.conf` file at once.

> [!TIP]
> If the tunnel reports connected but traffic stalls or is unreliable under
> load, the path cannot carry 1420 byte packets. This is common on cellular
> uplinks. Lower the MTU, `1320` is a good starting point.

### Generating keys

```sh
# Generate a private key for the camera
wg genkey | tee camera-private.key | wg pubkey > camera-public.key

# The private key goes into the ACAP settings
# The public key goes into your server's peer config
```

### Server-side peer config (example)

```ini
[Peer]
PublicKey = <camera-public.key contents>
AllowedIPs = 10.0.0.2/32
# Optional: the output of "wg genpsk", also saved as Preshared Key in the app
# PresharedKey = <base64>
```

## Config API

The app exposes its configuration through the standard VAPIX `param.cgi`
endpoint. It also runs its own settings API on `127.0.0.1:2203`, which the
settings page uses. Any HTTP client with camera credentials can read or write
the config.

### Read current config

```sh
curl --digest -u admin:password \
  'https://<camera-ip>/axis-cgi/param.cgi?action=list&group=root.wireguardconfig'
```

Example response:

```ini
root.wireguardconfig.AllowedIPs=0.0.0.0/0
root.wireguardconfig.ClientIP=10.0.0.2/24
root.wireguardconfig.Endpoint=vpn.example.com:51820
root.wireguardconfig.ListenPort=51820
root.wireguardconfig.PeerPublicKey=<base64>
root.wireguardconfig.PresharedKey=******
root.wireguardconfig.PrivateKey=******
```

The private key and the preshared key are listed as `******`. On the ACAP 4 build, the camera's public
key is available from
`https://<camera-ip>/local/wireguardconfig/api/settings` (`PublicKey`).

### Push a new config

```sh
curl --digest -u admin:password \
  --data-urlencode 'action=update' \
  --data-urlencode 'root.wireguardconfig.PrivateKey=<base64-private-key>' \
  --data-urlencode 'root.wireguardconfig.PeerPublicKey=<base64-peer-pubkey>' \
  --data-urlencode 'root.wireguardconfig.Endpoint=vpn.example.com:51820' \
  --data-urlencode 'root.wireguardconfig.ClientIP=10.0.0.2/24' \
  --data-urlencode 'root.wireguardconfig.AllowedIPs=0.0.0.0/0' \
  --data-urlencode 'root.wireguardconfig.ListenPort=51820' \
  'https://<camera-ip>/axis-cgi/param.cgi'
```

The app watches for parameter changes and automatically applies the new config,
no restart required. A successful update returns `OK`.

### Push config from a `.conf` file (shell helper)

```sh
#!/bin/sh
# Usage: ./push-config.sh vpn.conf <camera-ip> <username> <password>
CONF=$1; CAM=$2; USER=$3; PASS=$4

get() { grep -m1 "^\s*$1" "$CONF" | sed 's/^[^=]*= *//' | tr -d '\r'; }

curl --digest -u "$USER:$PASS" \
  --data-urlencode 'action=update' \
  --data-urlencode "root.wireguardconfig.PrivateKey=$(get PrivateKey)" \
  --data-urlencode "root.wireguardconfig.PeerPublicKey=$(get PublicKey)" \
  --data-urlencode "root.wireguardconfig.PresharedKey=$(get PresharedKey)" \
  --data-urlencode "root.wireguardconfig.Endpoint=$(get Endpoint)" \
  --data-urlencode "root.wireguardconfig.ClientIP=$(get Address)" \
  --data-urlencode "root.wireguardconfig.AllowedIPs=$(get AllowedIPs)" \
  --data-urlencode "root.wireguardconfig.ListenPort=$(get ListenPort)" \
  "https://$CAM/axis-cgi/param.cgi"
```

## Ports & security

| Service | Default address | Purpose |
|---|---|---|
| **HTTP CONNECT proxy** | `http://127.0.0.1:<HTTPProxyPort>` | Routes outbound HTTP/HTTPS camera traffic and the camera's MQTT client through WireGuard |
| **Outbound SOCKS5** | `127.0.0.1:<OutboundSOCKS5Port>` | Routes outbound TCP from apps that support SOCKS5 through WireGuard |
| **Forwarded ports** | `<wireguard-ip>:80 / 443 / 554` | Camera web UI, HTTPS and RTSP over the tunnel; change the list with **Forwarded Ports** |
| **Inbound SOCKS5** | `<wireguard-ip>:1080` | Allows WireGuard peers to reach camera ports, except services bound to `127.0.0.1` only |
| **Local forwards** | `127.0.0.1:<localport>` (TCP or UDP) | Relays camera services that cannot use a proxy (e.g. syslog) to a fixed host through WireGuard |
| **Settings API** | `127.0.0.1:2203` | The settings page's API, reached through the camera's reverse proxy (admin only) |

> **Security:** the forwarded ports and the inbound SOCKS5 proxy are bound to the
> tunnel IP and are therefore reachable by any WireGuard peer. Restrict access with
> your VPN's own peer allow-lists, and keep the camera behind its normal
> authentication.

## How it works

Once connected, three proxy services start on the camera (see the ports table
above). The HTTP proxy and outbound SOCKS5 ports are user-configurable in the
settings (defaults: `8080` and `1080`). If the configured port is already in use
by another application, the proxy will fail to start and log an error; change
the port in settings to resolve the conflict. The actual bound addresses are
shown in the connection details panel in the UI.

Forwarded ports connect to the camera on `[::1]` first, because the AXIS OS 13
web server answers `127.0.0.1` in plain HTTP on every port, including 443.

### Saving config

Click **Save** in the UI; the app stops the tunnel, applies the new config, and
restarts within a few seconds. All eleven fields are saved as a single operation so
only one restart occurs.

### Routing outbound camera traffic through WireGuard

**Global HTTP/HTTPS proxy:** set in **System -> Network -> Global proxies**:

```ini
HTTP proxy:  http://127.0.0.1:<HTTPProxyPort>
HTTPS proxy: http://127.0.0.1:<HTTPProxyPort>
```

**Built-in MQTT client:** set in **System -> MQTT -> Broker**:

```ini
HTTP proxy:  http://127.0.0.1:<HTTPProxyPort>
HTTPS proxy: http://127.0.0.1:<HTTPProxyPort>
```

**ACAP apps using SOCKS5:** set their proxy to
`127.0.0.1:<OutboundSOCKS5Port>`. The camera's own MQTT client needs the HTTP
proxy above; it did not connect through SOCKS5 on AXIS OS 11.11, 12.11 and
13.0.

**Remote syslog:** syslog cannot use a proxy, so relay it with a local forward.
Add `udp:5514:<server-tunnel-ip>:514` to **Local Forwards** (or
`tcp:5514:<server-tunnel-ip>:601` for TCP), then in **System -> Logs -> Remote
system log** set the server to `127.0.0.1`, the protocol to match, and the port
to `5514`. The destination must be inside **Allowed IPs**. TLS syslog also
works over a `tcp` forward, but the camera then checks the server certificate
against `127.0.0.1`, so the certificate must allow that name.

> [!NOTE]
> NTP cannot be routed this way: the camera always sends it to port 123, which
> an unprivileged app cannot listen on.

## Build from source

Requires Docker. Two separate build scripts cover the two SDK generations.

**ACAP 4 native SDK** (AXIS OS 11.11 through 13, aarch64 + armv7hf):

```sh
./build.sh
```

**ACAP 3 SDK** (AXIS OS 9.x – 10.x, armv7hf only):

```sh
cd acap3 && ./build.sh
```

## Links

- [WireGuard](https://www.wireguard.com/)
- [wireguard-go](https://github.com/WireGuard/wireguard-go)
- [Axis Communications](https://www.axis.com/)

## License

The packaging code in this repository is licensed under BSD 3-Clause (see
[LICENSE](LICENSE)). Bundled upstream components (wireguard-go, gVisor,
golang.org/x, btree) are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
