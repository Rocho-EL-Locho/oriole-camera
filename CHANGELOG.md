# Changelog

## 1.2.0 (2026-12-31)

- gcam AE service: a client can name a place in the picture that counts more, e.g. where the user tapped. Google's library takes such
  places itself, that is what Android's camera applications use. The request keeps its size: older clients leave the two fields 0 and get
  the whole picture as before, older services ignore them. Needs a rebuild of the service in the private package. Tried on a PC with
  Google's library and synthetic scenes: a dark spot in a bright scene gets three times the exposure, a bright half next to a dark
  one half of it. On the phone the service
  runs, **the exposure at the tapped place is not tried there yet**.

## 1.1.0 (2026-12-22)

- GNOME Snapshot records videos with the hardware encoder by default (`enable-hardware-encoding`, GSettings override).
  With the driver `gs101-mfc` of linux-gs101 v7.3.9-r331 it takes `v4l2h264enc`; without the driver it still finds x264.

## 1.0.0 (2026-12-18)

First release as a separate repository, moved from `tools/` of the main project and from the private package `gcam-google-oriole` r3.
Behaviour and wire protocols are unchanged (socket paths, struct layouts and constants are identical); sources, comments, log messages
and names were translated to English.

Renames:

- `gcam-ae-dienst(.c)` -> `gcam-ae-service(.c)`, `pdaf-dienst(.c)` -> `pdaf-service(.c)`
- `gcam-ae-protokoll.h` -> `gcam-ae-protocol.h`, `pdaf-protokoll.h` -> `pdaf-protocol.h`
- `attrappen.sh` -> `stubs.sh`, stub directory `pdaf-attrappen` -> `pdaf-stubs` (stub message prefix `pdaf-attrappe:` -> `pdaf-stub:`;
  the unit `pdaf.service` uses the new directory, so the private package must ship `pdaf-stubs/`)
- `hdrnet_gewichte.py` -> `hdrnet_weights.py`
- protocol names: `GCAM_AE_MAGIE` -> `GCAM_AE_MAGIC`, `GCAM_AE_MAX_ZONEN` -> `GCAM_AE_MAX_ZONES`, `GCAM_AE_VOLL` -> `GCAM_AE_FULL`,
  `GCAM_AE_ZERLEGEN` -> `GCAM_AE_FACTORIZE`, `PDAF_MAGIE` -> `PDAF_MAGIC`, `PDAF_BILD` -> `PDAF_FRAME`,
  `PDAF_MAX_KACHELN` -> `PDAF_MAX_TILES`, `struct gcam_ae_anfrage/antwort` -> `gcam_ae_request/response`,
  `struct pdaf_anfrage/antwort` -> `pdaf_request/response`, and all struct fields (e.g. `zonen_h` -> `zones_h`, `kacheln` -> `tiles`,
  `dcc_versatz` -> `dcc_offset`, `dauer_ms` -> `duration_ms`)
- `pdaf-test` and `pdaf-client.py`: argument `voll` -> `full` (any value other than `bin` still means the full PD stream)
- Unit names (`gcam-ae.socket/.service`, `pdaf.socket/.service`) and the install directory `/usr/lib/gcam-oriole` are unchanged;
  the program names in `ExecStart=` follow the renames.
