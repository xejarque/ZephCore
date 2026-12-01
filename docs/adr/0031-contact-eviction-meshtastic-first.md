# ADR 0031 — A full contact table drops Meshtastic nodes first, and dead MeshCore contacts with overwrite off

Status: accepted (2026-12-02).

## Context

A companion with the Meshtastic bridge makes a contact of every node whose NodeInfo carries a name and a key
(`mt::createsContact`). On a busy mesh several hundred such nodes are heard in a day, more than the contact table
holds. Upstream's rule for a full table depends on the app's "overwrite oldest" setting, off by default: off, a new
contact is refused (`PUSH_CODE_CONTACTS_FULL`); on, the contact heard longest ago leaves, whatever it is.

So with the default, Meshtastic nodes fill the table and a MeshCore node heard later never becomes a contact: its
messages, a room server's posts among them, show a key instead of a name. With overwrite on, MeshCore contacts heard a
few hours ago leave for Meshtastic nodes passing through.

## Decision

`helpers/ContactEviction.h` (pure code, host tested) picks the contact that makes room, for every new contact that
is not an anonymous request. Favourites and anonymous slots never leave. In order:

1. The Meshtastic node heard longest ago (`isForeignContact`: a chat contact with a node number and the ` (MT)`
   suffix), whatever the setting.
2. The MeshCore contact not heard for 3 days, the one heard longest ago, whatever the setting; unless the new contact
   is a Meshtastic node and overwrite is off.
3. With overwrite on, the contact heard longest ago, as upstream.

With none of them the new contact is refused, as upstream. "Heard" is `lastmod`, which an advert, a message or a
NodeInfo moves; a contact whose `lastmod` is ahead of the clock is not taken as dead. The app is told of every
contact that leaves (`PUSH_CODE_CONTACT_DELETED`), as for upstream's overwrite, and an ACK still awaited for its
slot is dropped.

Step 2 trusts `lastmod` only once the clock is valid (not before the firmware build): a companion that boots without
a valid time judges no contact dead, and when the time arrives the contacts stamped before it (before the build)
count as heard then. A contact the app adds is stamped with the current time, not the one it was exported with. Loading
the contacts file never makes room: a full table stops the load.

## Consequences

- With overwrite off, a contact the user kept that has not been heard for 3 days can leave once the table is full.
  Favourites never do.
- A Meshtastic node no longer takes the place of a MeshCore contact heard in the last 3 days.
- The number of hops a Meshtastic node was heard at is not kept in the contact, so it plays no part.
