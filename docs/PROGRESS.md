# Progress, 2026-12-28
| Feature | Status |
|---|---|
| Window, panels | Implemented; docking and layout restore not tested |
| Draw, move, undo, keyframes, save/load | Tested on Linux |
| Playback, PNG export, property panel, pencil | Tested on Linux |
| Color and Bezier keys | Model and file tested on Linux; their controls not tested |
| Track timeline: select, drag keys | Tested on Linux |
| Groups | Model and file tested on Linux; menu and canvas selection not tested |
| Bezier pen: draw and move points | Tested on Linux |
| Bezier handles, close path, add/delete point by mouse | Implemented, not tested |
| Curve editor: drag keys and handles | Tested on Linux, appearance not checked |
| Bones, FK, rigid attach | Tested on Linux |
| Two-bone IK | Solver tested; canvas tip drag not tested |
| Joint limits | Model, IK and file tested; menu dialogs not tested |
| SVG import/export | Basic shapes tested on Linux; arcs, gradients, text unsupported |
| Clipping masks | Render, file, SVG export tested on Linux; menu not tested |
| Duplicate, cut, copy, paste | Tested on Linux (shortcuts not tested) |
| Multiple scenes | Add, delete, undo, file tested on Linux; rename, duplicate, reorder not tested |
| Blur, drop shadow | Rendering and file tested on Linux; not in SVG export; speed not measured |
| Bone skinning | Deformation and file tested on Linux; bind menu not tested |
| WAV import and waveform | Parsing and paths tested on Linux (16-bit mono); drawing not checked |
| Audio playback in sync | Implemented; sound and sync never heard |
| MP4 export | Tested on Linux with libx264; Windows h264_mf never run; dialog not tested |
| Audio start and volume | Drag, file and export tested on Linux; live playback never heard |
| Multiple audio tracks | Mix, file and drag tested on Linux; live playback never heard; track menu not tested |
| Audio trim and fades | Export and file tested on Linux; settings dialog and live fades not tested |
| Batch render of all scenes | Queue tested on Linux; dialogs not tested |
| Google image generation | Tested against a fake server only; never called Google |
| Reference images | Request format tested on fake server; dialog not tested |
| Google voice generation | Request and reply tested on fake server; dialog not tested; never called Google |
| Panel illustrations | Prompt, file and scene building tested on Linux; button not tested |
| Rhubarb lip-sync | Tested with a stand-in program only; real Rhubarb never run |
| Windows installer | Scripts written, never run |
| Autosave, recovery, backups | Storage tested on Linux; timer and restore prompt not tested |
| Loudness lip-sync | Core tested on Linux; menu not tested, not tried on real speech |
| Storyboard assistant | Request, merge and file tested on Linux; dialog and scene creation not tested; never called Google |
| Character library | Files tested on Linux; dialogs not tested |
| Credential Manager key storage | Written, never compiled (Windows only) |
| Image layers | File handling tested on Linux; drawing not tested |
| Zoom/pan | Implemented, not tested |
| Logging with secret redaction | Tested on Linux |
| Windows build, CI | Written, never run |
| Everything else | Planned |

Polygon, star, text tools (0.35.0): tested on Linux except the text and count dialogs.

Font choice and gradients (0.36.0): gradients tested on Linux; dialogs not tested.

Themes, preferences, scene settings (0.37.0): logic tested on Linux; windows and light theme not viewed.

Onion skin, hide, lock, rename (0.38.0): tested on Linux except rename and menus.

Reorder and blend modes (0.39.0): tested on Linux; menu commands not tested.

Shortcut editor (0.40.0): loading and default clashes tested on Linux; window not tested.

Plugins (0.41.0): loading, running and validation tested on Linux; menu and approval window not tested.

Playback cache and frame-rate readout (0.47.0): cache tested on Linux; speed on Windows not measured.

Real Google test on 0.53.0 (owner): key and connection OK; storyboard generation timed out. Changed in 0.53.1; next attempt answered 503 (model busy).

## Windows check (reported by the project owner, 0.33.0)
Verified: build, installer, launch, animate, save/reopen, audio playback, MP4 export.
Not yet reported: AI features and key storage, and everything not listed here.

0.41.0 Windows checklist steps 1-8 reported OK; 9-10 not reported.

0.48.0 Windows checklist (pose/frames, WebM/GIF, glow preview, relink) reported all OK.

0.49.0 grid, guide and eraser checks reported OK.
