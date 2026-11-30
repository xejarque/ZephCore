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
