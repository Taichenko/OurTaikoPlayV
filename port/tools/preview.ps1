param([string]$Out="$PSScriptRoot/../../build/verify",[string]$Songs='', [string]$Assets="$PSScriptRoot/../../build/assets")
$ErrorActionPreference='Stop'
$port=(Resolve-Path "$PSScriptRoot/..").Path
$src="$port/app/src"
New-Item -ItemType Directory -Force $Out | Out-Null
New-Item -ItemType Directory -Force "$Assets/skin/pad" | Out-Null
Copy-Item "$port/app/assets/pad/pad.png" "$Assets/skin/pad/"  # kept with the sources; pad_parts.h goes with it
$objects=foreach($name in 'game','pack','work','song_ahead','song_measure','loudness','chart_offset','png_half','stage_pack','dan_select','dan_play','dan_result','practice','pause_menu','about','modes','friends','hints','title','main_host','gfx_soft','skin','stage','otanim','plate','don3d','branch','wheel','lumen','result_seq','ui_font','panel','text','curtain','search','settings','keyscheme','lang','stick','settings_overlay','pad_diagram','prompts','plates','room_parts','room_gallery','room_screen','room_select','room_play','room_result','login','qr','touch_panel','gfx_cover','don_poses','don_model','don_look','ghost_select','ghost_battle','kusudama','second_demo','remote_play','remote_flow','remote_screen','remote_load','remote_result','remote_scene','remote_outcome','remote_drum','remote_clock','remote_timing','remote_wire','room_wire','multi_wire','room_link_none') {
  $obj="$Out/$name.o"
  gcc -O2 "-I$src" -c "$src/$name.c" -o $obj
  if ($LASTEXITCODE) {throw "gcc: $name"}
  $obj
}
g++ -std=c++17 -O2 "-I$port/src/tja" "-I$src" "$src/songlib.cpp" "$src/charset.cpp" "$src/lyric_track.cpp" "$src/lyrics.cpp" "$src/dan.cpp" "$src/online.cpp" "$src/presence.cpp" "$src/site_rooms.cpp" "$src/room_run.cpp" "$src/multi_session.cpp" "$src/multi.cpp" "$src/remote_link.cpp" "$src/remote_session.cpp" "$src/remote.cpp" "$src/remote_charts.cpp" "$src/chart_digest.cpp" "$src/online_replays.cpp" "$src/replay.cpp" "$src/stage_catalog.cpp" "$src/stage_library.cpp" "$src/stage_downloads.cpp" "$src/plate_set.cpp" "$src/pictures.cpp" "$src/webp.cpp" "$src/json.cpp" "$src/glb.cpp" "$src/don_outfit.cpp" "$src/don_looks.cpp" "$src/net_none.cpp" "$port/src/tja/tja.cpp" @objects -lz -o "$Out/preview.exe"
if ($LASTEXITCODE) {throw 'preview link failed'}
& "$Out/preview.exe" $Out "$Assets/skin" "$Assets/fonts" "$Assets/stage" $Songs
if ($LASTEXITCODE) {throw "preview test failed: $LASTEXITCODE"}
