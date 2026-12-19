# Single-level network elevations

Single-level BOD/COD and terminal neck elevations are relative to their assigned
building floor. During source preparation, retained segment endpoints identify
the floor from saved level boundaries in the active drawing space. Overlapping
boundaries, different floors, and partially contained networks report an error.
Networks outside all boundaries, or drawings without boundaries, use zero.

The network saves a `single_level` snapshot with the floor ID, elevation and
boundary handle. Its 3D component placements and terminal bodies include the
floor offset exactly once. Source XY coordinates, input metadata, and plan BOD
annotations remain unchanged. Multi-level assembly retains its own floor offsets.

New records use persistence schema 10; schema 9 remains readable without a
single-level assignment. Re-pick the root and analyze/register an older network
to capture its floor assignment. Recovery checks the assigned floor and its
boundary as source dependencies. Re-preparing a network refreshes the snapshot.

The core regression tests cover boundary assignment, zero fallback, BOD/COD
placement, terminal bodies, fitting rebuilds, persistence, and schema 9 reads.
AutoCAD integration requires a Windows/ObjectARX build and an in-app check.
