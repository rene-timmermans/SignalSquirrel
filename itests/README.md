# Integration tests

Real cfg80211/mac80211 in a throwaway VM, with a kernel built for finding bugs:
KASAN, KFENCE, UBSAN, lockdep and list debugging. Everything runs locally.

    itests/run.sh

- `kernel.sh` builds the kernel from the local tarball in `~/.config/kernelbuild/linux/`
  into `~/.cache/signalsquirrel/kernel/` (first run only, about 15 minutes).
- `run.sh` builds `ssq-itest` with ASan/UBSan and boots the kernel with virtme-ng.
- `guest.sh` runs as root inside the VM: three `mac80211_hwsim` radios, two hostapd access
  points (same SSID, FT-PSK, mobility domain a1b2, 802.11k neighbour/beacon reports,
  802.11v BTM) and wpa_supplicant as the station.
- `itest.cpp` checks interface and station data, a fresh nl80211 scan (the non-NetworkManager
  path), the k/v/r parsing on real beacons, an FT roam reconstructed from MLME events and a
  hard roam after a deauthentication.

The run fails when a test fails or when the guest kernel log contains a KASAN, UBSAN,
lockdep, WARN or BUG report. Results, hostapd/wpa_supplicant logs and dmesg land in
`build-itest/itest-results/<timestamp>/`.

Requirements (Arch): `virtme-ng hostapd iw wpa_supplicant qemu-base` and access to `/dev/kvm`.
