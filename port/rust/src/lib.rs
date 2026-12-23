//! C ABI facade over `ourtaiko-play` for the PS Vita build.
//!
//! Everything the Vita presentation layer needs and nothing about drawing: load a TJA block,
//! step the play session against the audio clock, read the judgments back, ask for BPM / GOGO /
//! gauge state at a time. The rules themselves are the team's own Rust rewrite of PlaySession,
//! which is checked against the game's C# step by step — this file must not add rules of its own.
//!
//! NOT COMPILED YET: this machine has no Rust toolchain (no rustc/cargo), so treat the code as
//! a reviewable design that still needs `cargo check --target armv7-sony-vita-newlibeabihf`.
//! Field and function names below were taken from the crates at their pinned commits
//! (`OuRustTaiko@4d7c0ea`, `TJAParser-Rust@v0.24.0`).

#![allow(clippy::missing_safety_doc)]

use std::ffi::{c_char, CStr, CString};
use std::slice;

use ourtaiko_play::{load, Judged, Judgment, Loaded, PlaySession, Summary};
use ourtaiko_tja::scroll::{self, ScrollClockTimeline};
use ourtaiko_tja::BranchRoute;

/// `Judgment` as the C side sees it.
pub const OT_GOOD: i32 = 0;
pub const OT_OK: i32 = 1;
pub const OT_BAD: i32 = 2;
pub const OT_ROLL: i32 = 3;

/// `Face` as the C side sees it.
pub const OT_FACE_REST: i32 = 0;
pub const OT_FACE_OPEN: i32 = 1;
pub const OT_FACE_ANGRY: i32 = 2;
pub const OT_FACE_CLOSED: i32 = 3;

#[repr(C)]
pub struct OtNote {
    pub kind: i32,       // NoteKind as i32 (chart.rs: Don=1, Ka=2, BigDon, BigKa, Roll, BigRoll, Balloon=7, Kusudama=9)
    pub time: f64,       // seconds on the chart clock
    pub end_time: f64,   // == time for a short note
    pub beat: f64,
    pub bpm: f64,
    pub balloon_hits: i32,
    pub moji: i32,       // NoteMoji id (-1 = no text)
    pub is_ka: bool,
    pub is_big: bool,
    pub is_long: bool,
    pub is_balloon: bool,
    pub display: bool,
}

/// One note the lane should draw right now, in the chart's own 1920-design canvas units.
///
/// `dx`/`dy` are the distances from the judge point (Nijiiro's judge X = 618), positive `dx`
/// scrolling in from the right; `tail_*` equals the head for a short note. The C side only has
/// to scale (× 544/1080, or whatever it chose) and add the judge position — it never sees
/// `TaikoChart` and never recomputes `#SCROLL` / BM-HB clock rules.
#[repr(C)]
pub struct OtVisible {
    pub index: u32,
    pub dx: f64,
    pub dy: f64,
    pub tail_dx: f64,
    pub tail_dy: f64,
    pub kind: i32,
    pub is_ka: bool,
    pub is_big: bool,
    pub is_long: bool,
}

#[repr(C)]
pub struct OtJudged {
    pub note: u32,
    pub judgment: i32,     // OT_GOOD / OT_OK / OT_BAD / OT_ROLL
    pub missed: bool,
    pub exploded: bool,
    pub has_offset: bool,
    pub offset_ms: f64,
}

#[repr(C)]
pub struct OtSummary {
    pub hits: u32,
    pub early: u32,
    pub late: u32,
    pub has_mean: bool,
    pub mean_ms: f64,
    pub has_deviation: bool,
    pub deviation_ms: f64,
}

pub struct OtSong {
    loaded: Loaded,
    title: CString,
    hash: CString,
}

pub struct OtSession {
    session: PlaySession,
    clocks: ScrollClockTimeline,
}

// ---------------------------------------------------------------- helpers

fn judgment_code(j: Judgment) -> i32 {
    match j {
        Judgment::Good => OT_GOOD,
        Judgment::Ok => OT_OK,
        Judgment::Bad => OT_BAD,
        Judgment::Roll => OT_ROLL,
    }
}

fn face_code(face: ourtaiko_play::Face) -> i32 {
    match face {
        ourtaiko_play::Face::Rest => OT_FACE_REST,
        ourtaiko_play::Face::Open => OT_FACE_OPEN,
        ourtaiko_play::Face::Angry => OT_FACE_ANGRY,
        ourtaiko_play::Face::Closed => OT_FACE_CLOSED,
    }
}

fn cstr_lossy(s: &str) -> CString {
    CString::new(s.replace('\0', " ")).unwrap_or_default()
}

unsafe fn str_from<'a>(ptr: *const c_char, len: usize) -> Option<&'a str> {
    if ptr.is_null() {
        return None;
    }
    let bytes = slice::from_raw_parts(ptr as *const u8, len);
    std::str::from_utf8(bytes).ok()
}

fn route_of(index: i32) -> Option<BranchRoute> {
    match index {
        0 | 1 | 2 => Some(BranchRoute::from_index(index as usize)),
        _ => None,
    }
}

fn write_error(out: *mut *mut c_char, message: &str) {
    if out.is_null() {
        return;
    }
    let owned = cstr_lossy(message);
    unsafe { *out = owned.into_raw() };
}

// ---------------------------------------------------------------- lifecycle

/// Frees a string this library handed out through an error out-parameter.
#[no_mangle]
pub unsafe extern "C" fn ot_string_free(s: *mut c_char) {
    if !s.is_null() {
        drop(CString::from_raw(s));
    }
}

/// Reads one course block of a TJA file. `course` is "Oni", "Hard", "Normal", "Easy", "Edit" or
/// a numeric form; returns null and fills `err` on failure.
#[no_mangle]
pub unsafe extern "C" fn ot_load(
    tja: *const c_char,
    len: usize,
    course: *const c_char,
    err: *mut *mut c_char,
) -> *mut OtSong {
    let Some(text) = str_from(tja, len) else {
        write_error(err, "tja text is null or not UTF-8");
        return std::ptr::null_mut();
    };
    if course.is_null() {
        write_error(err, "course is null");
        return std::ptr::null_mut();
    }
    let Ok(course) = CStr::from_ptr(course).to_str() else {
        write_error(err, "course is not UTF-8");
        return std::ptr::null_mut();
    };

    match load(text, course) {
        Ok(loaded) => {
            let title = cstr_lossy(&loaded.chart.title);
            let hash = cstr_lossy(&loaded.hash);
            Box::into_raw(Box::new(OtSong { loaded, title, hash }))
        }
        Err(e) => {
            write_error(err, &format!("{e:?}"));
            std::ptr::null_mut()
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn ot_song_free(song: *mut OtSong) {
    if !song.is_null() {
        drop(Box::from_raw(song));
    }
}

#[no_mangle]
pub unsafe extern "C" fn ot_song_title(song: *const OtSong) -> *const c_char {
    match song.as_ref() {
        Some(s) => s.title.as_ptr(),
        None => std::ptr::null(),
    }
}

/// The block's content hash (`v2:` + SHA-256 of the canonical text) — what scores are keyed by.
#[no_mangle]
pub unsafe extern "C" fn ot_song_hash(song: *const OtSong) -> *const c_char {
    match song.as_ref() {
        Some(s) => s.hash.as_ptr(),
        None => std::ptr::null(),
    }
}

#[no_mangle]
pub unsafe extern "C" fn ot_song_level(song: *const OtSong) -> i32 {
    song.as_ref().map_or(-1, |s| s.loaded.chart.level)
}

#[no_mangle]
pub unsafe extern "C" fn ot_song_duration(song: *const OtSong) -> f64 {
    song.as_ref().map_or(0.0, |s| s.loaded.chart.duration)
}

#[no_mangle]
pub unsafe extern "C" fn ot_note_count(song: *const OtSong) -> u32 {
    song.as_ref().map_or(0, |s| s.loaded.chart.notes.len() as u32)
}

/// Copies one note into `out`. Returns false when the index is out of range.
#[no_mangle]
pub unsafe extern "C" fn ot_note(song: *const OtSong, index: u32, out: *mut OtNote) -> bool {
    let (Some(s), false) = (song.as_ref(), out.is_null()) else {
        return false;
    };
    let Some(note) = s.loaded.chart.notes.get(index as usize) else {
        return false;
    };
    *out = OtNote {
        kind: note.kind as i32,
        time: note.time,
        end_time: note.end_time,
        beat: note.beat,
        bpm: note.bpm,
        balloon_hits: note.balloon_hits,
        moji: note.moji,
        is_ka: note.is_ka(),
        is_big: note.is_big(),
        is_long: note.is_long(),
        is_balloon: note.is_balloon(),
        display: note.display,
    };
    true
}

// ---------------------------------------------------------------- the play

/// Opens a play. `forced_route`: -1 = by the chart's branch conditions, 0/1/2 = Normal/Expert/Master.
/// `rate` is the playback rate (1.0 = normal).
#[no_mangle]
pub unsafe extern "C" fn ot_play(
    song: *const OtSong,
    forced_route: i32,
    rate: f64,
    err: *mut *mut c_char,
) -> *mut OtSession {
    let Some(s) = song.as_ref() else {
        write_error(err, "song is null");
        return std::ptr::null_mut();
    };
    let forced = if forced_route < 0 { None } else { route_of(forced_route) };
    if forced_route >= 0 && forced.is_none() {
        write_error(err, "forced_route must be -1, 0, 1 or 2");
        return std::ptr::null_mut();
    }
    match s.loaded.play(forced, rate) {
        Ok(session) => {
            // The scroll clock timeline is per chart, so it is built once and kept with the play.
            let clocks = ScrollClockTimeline::new(session.chart());
            Box::into_raw(Box::new(OtSession { session, clocks }))
        }
        Err(e) => {
            write_error(err, &format!("{e:?}"));
            std::ptr::null_mut()
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn ot_session_free(session: *mut OtSession) {
    if !session.is_null() {
        drop(Box::from_raw(session));
    }
}

unsafe fn copy_judged(events: &[Judged], out: *mut OtJudged, cap: usize) -> u32 {
    if out.is_null() {
        return 0;
    }
    let n = events.len().min(cap);
    let dst = slice::from_raw_parts_mut(out, n);
    for (slot, e) in dst.iter_mut().zip(events.iter()) {
        *slot = OtJudged {
            note: e.note as u32,
            judgment: judgment_code(e.judgment),
            missed: e.missed,
            exploded: e.exploded,
            has_offset: e.offset_ms.is_some(),
            offset_ms: e.offset_ms.unwrap_or(0.0),
        };
    }
    n as u32
}

/// Moves the session to `time` (seconds on the chart clock) and returns the results that fell
/// due, up to `cap`. Call at least once per frame, before drawing. Returns the count; results
/// beyond `cap` are lost, so size the buffer well above the notes in one frame.
#[no_mangle]
pub unsafe extern "C" fn ot_advance(
    session: *mut OtSession,
    time: f64,
    auto: bool,
    out: *mut OtJudged,
    cap: usize,
) -> u32 {
    let Some(s) = session.as_mut() else { return 0 };
    let events = s.session.advance(time, auto);
    copy_judged(&events, out, cap)
}

/// Fills `out` with the notes the lane must draw at `now` (seconds on the chart clock) and returns
/// how many were written. `travel` is the note travel distance in canvas units — pass
/// `ot_travel_default()` unless the skin overrides it. Only notes that have appeared, sit on the
/// resolved branch route and are within one travel of the judge come back, so a 64-slot buffer is
/// generous; the C side never recomputes `#SCROLL` or the BM/HB clock rules.
#[no_mangle]
pub unsafe extern "C" fn ot_visible(
    session: *mut OtSession,
    now: f64,
    travel: f64,
    out: *mut OtVisible,
    cap: usize,
) -> u32 {
    let Some(s) = session.as_mut() else { return 0 };
    if out.is_null() || cap == 0 {
        return 0;
    }
    let dst = slice::from_raw_parts_mut(out, cap);
    let mut n = 0usize;
    for (index, note) in s.session.chart().notes.iter().enumerate() {
        if n == cap {
            break;
        }
        if !note.display || !s.session.is_shown(note) || !scroll::appeared(note, now) {
            continue;
        }
        let (dx, dy) = scroll::distance(note, now, &s.clocks, travel);
        if !(dx.abs() <= travel && dy.abs() <= travel) {
            continue;
        }
        let (tail_dx, tail_dy) = if note.is_long() {
            scroll::tail_distance(note, now, &s.clocks, travel)
        } else {
            (dx, dy)
        };
        dst[n] = OtVisible {
            index: index as u32,
            dx,
            dy,
            tail_dx,
            tail_dy,
            kind: note.kind as i32,
            is_ka: note.is_ka(),
            is_big: note.is_big(),
            is_long: note.is_long(),
        };
        n += 1;
    }
    n as u32
}

/// The travel distance the Nijiiro field uses, in canvas units (skin may override).
#[no_mangle]
pub extern "C" fn ot_travel_default() -> f64 {
    scroll::DEFAULT_TRAVEL_DISTANCE
}

/// The judge's X on the 1920-wide canvas, and the note half-width, so the C side can lay the
/// lane out without hard-coding numbers of its own.
#[no_mangle]
pub extern "C" fn ot_note_half_width() -> f64 {
    scroll::NOTE_HALF_WIDTH
}

#[no_mangle]
pub extern "C" fn ot_measure_width() -> f64 {
    scroll::MEASURE_WIDTH
}

/// Reports one press. `ka` = true for a hit on the rim. `judgment_out` receives the press's own
/// result (OT_GOOD..OT_ROLL) or -1 when the press hit nothing. Returns the results it closed.
#[no_mangle]
pub unsafe extern "C" fn ot_hit(
    session: *mut OtSession,
    ka: bool,
    time: f64,
    judgment_out: *mut i32,
    out: *mut OtJudged,
    cap: usize,
) -> u32 {
    let Some(s) = session.as_mut() else { return 0 };
    let (judgment, events) = s.session.hit(ka, time);
    if !judgment_out.is_null() {
        *judgment_out = judgment.map_or(-1, judgment_code);
    }
    copy_judged(&events, out, cap)
}

/// The timing statistics of the judged presses: the number to look at when calibrating the
/// Vita's audio latency (`mean_ms` positive = pressing late).
#[no_mangle]
pub unsafe extern "C" fn ot_summary(session: *const OtSession, out: *mut OtSummary) {
    let (Some(s), false) = (session.as_ref(), out.is_null()) else { return };
    let Summary { hits, early, late, mean_ms, deviation_ms } = s.session.summary();
    *out = OtSummary {
        hits,
        early,
        late,
        has_mean: mean_ms.is_some(),
        mean_ms: mean_ms.unwrap_or(0.0),
        has_deviation: deviation_ms.is_some(),
        deviation_ms: deviation_ms.unwrap_or(0.0),
    };
}

#[no_mangle]
pub unsafe extern "C" fn ot_bpm_at(session: *const OtSession, time: f64) -> f64 {
    session.as_ref().map_or(0.0, |s| s.session.bpm_at(time))
}

/// GOGO state at `time`: returns 1/0, and writes the GOGO's own progress (0..1) to `progress`.
#[no_mangle]
pub unsafe extern "C" fn ot_gogo_at(session: *const OtSession, time: f64, progress: *mut f64) -> i32 {
    let Some(s) = session.as_ref() else { return 0 };
    let (on, p) = s.session.gogo_state_at(time);
    if !progress.is_null() {
        *progress = p;
    }
    i32::from(on)
}

/// The dancers' face at `time`.
#[no_mangle]
pub unsafe extern "C" fn ot_face_at(session: *const OtSession, time: f64) -> i32 {
    session.as_ref().map_or(OT_FACE_REST, |s| face_code(s.session.face_at(time)))
}

/// Whether the note is shown at all (a resolved branch route hides the other routes' notes).
#[no_mangle]
pub unsafe extern "C" fn ot_note_shown(session: *const OtSession, song: *const OtSong, index: u32) -> bool {
    let (Some(sess), Some(s)) = (session.as_ref(), song.as_ref()) else {
        return false;
    };
    match s.loaded.chart.notes.get(index as usize) {
        Some(note) => sess.session.is_shown(note),
        None => false,
    }
}

#[no_mangle]
pub extern "C" fn ot_version() -> *const c_char {
    // Static, so no ownership question crosses the boundary.
    concat!("ourtaiko-vita-core ", env!("CARGO_PKG_VERSION"), "\0").as_ptr() as *const c_char
}
