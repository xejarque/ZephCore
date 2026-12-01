# ZephtaCore 1.18.2-ztc.3

Based on ZephCore `1.18.2-zephcore`.

---

## Meshtastic

- A repeater answers a Meshtastic app's "request user info" with its NodeInfo, as an official router does. It used to
  ignore it.
- Companion and repeater answer a NodeInfo request, and send their periodic NodeInfo, with the limits of Meshtastic's
  own firmware: no answer to a node that already asked in the last 12 hours, nothing within 30 minutes of our last
  NodeInfo (longer on a mesh of more than 40 nodes, except for a router), and nothing with the channel busy 40 % of
  the last minute. A request sent to everyone is answered too. The companion's limit of one answer per node per hour
  is gone.
- A repeater now has a Meshtastic key, as every official node does: the app shows it, a direct message to it is
  acknowledged, and it keeps the keys of up to 120 nodes it hears.
- A message to the node that it cannot open, when the sender asks for an ACK, is answered as an official node
  answers it: "unknown public key" when we lack the sender's key, so it sends us its NodeInfo at once and the next
  message opens; "no channel" otherwise. The companion no longer asks such a node for its NodeInfo once an hour.
- A Meshtastic app's traceroute to a companion or repeater is answered; it used to time out. A traceroute that a
  repeater passes on now names it, with the SNR it heard it at, instead of an unknown hop.
- `mt.trace <node>` starts a Meshtastic traceroute from a companion or repeater, as an official node does. The node
  can be its number, its last 4 hex digits, or a contact mentioned as `@[name]` on a companion. The route out and back,
  with the SNR of each hop, comes back to the console and to the companion's v-contact chat; `mt.trace` shows it again.
- The node's ACKs, NAKs and answers to NodeInfo, position and traceroute requests go out in the window of its own
  frames, as an official node sends them: within the first few slots on a quiet channel. They used to wait as long as a repeat, up to about 7.6 s on LongFast, long enough
  for the sender to give up on the ACK and send its message again.
- What the node sends on Meshtastic waits longer before it goes out when the channel is busy, as an official node
  does: from up to 8 slots on a quiet channel to up to 256 when it is full. Only Meshtastic traffic counts, as for an
  official node, so a sender waiting for our ACK and our answer keep the same timing.
- A Meshtastic app's "request position" to a companion or repeater is answered with the position its MeshCore adverts
  share, at most once every 3 minutes; a node that shares none says so at once. A companion that shares its location
  in adverts now also sends it on Meshtastic after each NodeInfo.

- Run `mt.nodeinfo` to queue a NodeInfo broadcast on demand. The command is available over MeshCore remote admin on repeaters and from the console on repeaters and companions.

## Companion

- The messages a companion keeps while the app is away take only their own length. The queue uses about half the
  RAM (22 KB) and holds about 300 typical messages instead of 256; never fewer than 128. On the T-Beam it is 16 KB,
  about 230 messages. The longest messages no longer lose their last 4 characters in the queue. Build option `CONFIG_ZEPHCORE_OFFLINE_QUEUE_BYTES` replaces `CONFIG_ZEPHCORE_OFFLINE_QUEUE_SIZE`.

## CLI

- Extensions now use `mt.*`, `mc.*` or `zc.*`. Run a setting alone to read it, or add a value to change it. For example, `mt.relay essential` sets the relay mode. Use `help` and `help <key>` to browse the tree.
- The web configurator and node backup tool detect the command syntax used by the connected firmware. Existing backup files still work.
- The previous `get z.*` and `set z.*` syntax is removed from the CLI. Update scripts before running them on this release.
- A repeater's `mc.neighbors` shows each neighbour's name, from its last advert (up to 10 bytes), instead of the
  first bytes of its key in hex. The repeater now learns those names with the ping bot off too.
