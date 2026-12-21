# Instructions for Claude - LetoDBf (bedipritpal fork)

This file belongs to Pritpal Bedi's fork only. Never include it in a pull
request to an upstream LetoDBf repository.

## Read first, every session

Before any work in this repository, read these files in the private
repository `bedipritpal/vouch-dbservers-context`, the canonical shared
truth for LetoDBf and OpenADS:

1. `CHARTER.md` - roles, authorisation, the constitution, test
   discipline, handoff format.
2. `AMENDMENTS.md` - decisions that add to the charter.
3. `DECISIONS.md` - the decision log, newest first, and the list of open
   decisions. Do not implement past an open decision.

If that repository cannot be reached, say so and stop before changing
code.

## Short version

- Claude develops LetoDBf. Claude is not authorised to change OpenADS;
  reading it, when Pritpal asks, is allowed.
- Semantic decisions (error timing, lock visibility, stale state, auth,
  multi-threading) are Pritpal's. Propose options with trade-offs, then
  wait.
- Correctness against DBFCDX comes first; on WAN, count synchronous waits.
- Follow upstream LetoDBf's coding style, headers and layout in every
  file, new files included. Pritpal's HbQt rules do not apply here.
- Every change is small, tested and upstreamable. No Vouch-specific hacks
  in shared code.
- Label every number: measured (field), measured (loopback, synthetic),
  source-derived, or estimate.
- Report work in the charter's handoff format (clause 7).
- Work on a branch; Pritpal merges.
