#!/usr/bin/env python3
"""What upstream reads of the long notes of rolls.tja, for roll_lane_test: python3 rolls.py > rolls.txt

By tja_upstream.py, which shares nothing with port/src/tja. A long note: kind, start, end (ms), BPM, SCROLL across and
down, mode, and the beat clock of both ends in measures; the clock's points: time, its own ms, measures, BPM."""
import os, sys
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(here))
import tja_upstream as u
chart = u.Chart(open(os.path.join(here, "rolls.tja"), encoding="utf-8").read())
for n in chart.notes:
    if n.is_long(): print("long", n.kind, *map(repr, (u.millis(n.time), u.millis(n.end), n.bpm, n.sx, n.sy)), n.mode, repr(n.clock), repr(n.end_clock))
for time, raw, clock, bpm, branch, route in chart.clocks: print("clock", *map(repr, (u.millis(time), raw, clock, bpm)))
