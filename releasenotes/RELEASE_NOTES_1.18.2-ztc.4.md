# ZephtaCore 1.18.2-ztc.4

Based on ZephCore `1.18.2-zephcore`.

---

## Companion

- Companions with external flash or a 384 KB file system, and the RAM for it, keep up to 510 contacts instead of
  350, the most the app is told: T-Echo, T-Impulse Plus, MeshTracker X1, SenseCAP Solar, ThinkNode M1, Wio Tracker
  L1 (and 1W), XIAO nRF52840, Heltec V4 (V4.3, V4 R8), T3-S3, W12, Station G2, ThinkNode M9 and XIAO ESP32-S3.
  Going back to a firmware with fewer contacts keeps only the first ones it loads; the rest are lost at its next save.
- When the contact list is full, a new contact takes the place of the Meshtastic node heard longest ago, then of a
  MeshCore contact not heard for 3 days, even with "overwrite oldest" off. Meshtastic nodes heard across the country
  no longer keep MeshCore nodes out of the list, so their messages and room posts show a name instead of a key.
  Favourites are never removed, and a Meshtastic node never takes the place of a MeshCore contact heard in the last
  3 days.
