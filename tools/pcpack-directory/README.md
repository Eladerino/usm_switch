# PCPACK directory parser (spike, standalone)

Read-only directory parser plus tools and tests. Not integrated: the
validated runtime DDS scan stays the menu route.

Desk gate passed byte-exactly on four player-supplied packs (directory
type-6 entries equal the strict scan set, negatives rejected). Limits:
four packs, one dump, one region; one count element size is inferred
from two observed values, so the parser hard-validates everything and
rejects the whole directory on any mismatch, leaving the caller to fall
back to the scan. Next proof is more player-supplied packs, then
integration behind the scan fallback, then hardware.

No game files, art, manifests or extracted data are included. Tests take
player-supplied pack paths and mutate copies in memory only.
