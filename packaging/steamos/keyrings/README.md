Public Valve package-signing keys from holo-keyring installed on SteamOS 3.9.5
(20261023.100), copied on 2026-12-02 from /usr/share/pacman/keyrings/.
No secret keys are included. Upstream: https://steamdeck-packages.steamos.cloud/.
The trusted fingerprints are in holo-trusted; signatures remain mandatory.
Review key changes together with SteamOS baseline changes. The release manifest
hashes the complete packaging inputs, including these files.

Trusted fingerprints, as listed by `gpg --show-keys --with-fingerprint holo.gpg`
(holo.gpg also holds keys that are not trusted, such as revoked or encryption-only ones):

| Fingerprint | User ID |
|---|---|
| 21CC B1E3 7CDE DA6E 7F85 27BE DE5A DAE0 004B 20B8 | Jeremy Whiting (Collabora) |
| 21F9 4268 CDDE 1750 B5A5 7834 E016 D87C 776D A51F | Vivek Dasmohapatra (Collabora) |
| 5684 7CCF B6F5 8BEB 9554 50AC 974E 9966 847B 6169 | Alvaro Soliverez (Collabora) |
| 8703 B670 0E7E E06D 7A39 B8D6 EDAE 37B0 2CEB 490D | Emil Velikov (Collabora) |
| DA98 F25C 0871 C49A 59EA FF2C 4DE8 FF2A 63C7 CC90 | Simon McVittie |

Update this table with every change to holo-trusted.

## Independent verification (2026-12-07)

The copy from the Steam Deck was compared with sources other than that device:

- `holo-keyring-20250801-2-any.pkg.tar.zst` from
  `https://steamdeck-packages.steamos.cloud/archlinux-mirror/holo-3.9/os/x86_64/`
  (SHA256 `cc21dbcbe1b4130438bbb109bb8382a1513c6e116a9e59ad0b139475ccad4252`, equal to the
  `holo-3.9.db` entry) contains `holo.gpg`, `holo-trusted` and `holo-revoked` byte for byte
  identical to the files here.
- All five trusted fingerprints are on keyserver.ubuntu.com with the user IDs above;
  8703B670… and DA98F25C… are also on keys.openpgp.org, and DA98F25C… (Simon McVittie)
  is in the Debian developer keyring on keyring.debian.org.
- Valve's packages are signed by `GitLab CI Package Builder <ci-package-builder-1@steamos.cloud>`
  (889B 5EBD DD50 5A68 3621 900D AF1D 2199 EF0A 3CCF), which is in `holo.gpg` but not in
  `holo-trusted`. Pacman trusts it through certifications by four of the five trusted keys
  (4DE8FF2A, DE5ADAE0, E016D87C, EDAE37B0). The package signature of `holo-keyring` itself
  verifies against that key.

Repeat this check when `holo-trusted` changes: compare with the package on the mirror,
and look up any new fingerprint outside Valve's infrastructure.

Rechecked on 2026-12-09 for 1.0: `holo-keyring-20250801-2` is still the newest on the
holo-3.9 mirror, with the same SHA256, and its three files are identical to the ones here.
