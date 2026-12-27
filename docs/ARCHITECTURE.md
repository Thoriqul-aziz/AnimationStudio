# Architecture
Dependencies point downward only:

    app -> ui -> {rendering, audio, ai, storyboard}
              -> project -> {animation, layers, drawing, rigging, effects} -> core

| Module | Responsibility |
|---|---|
| core | IDs, time, Result, logging, commands (exists: Result, Log) |
| animation / timeline | parameters, keyframes, interpolation / tracks, playback |
| layers, drawing, canvas | layer tree / vector paths and tools / interaction |
| graphics, rendering | IRenderer backends / frame evaluation, render queue |
| rigging, effects | bones, IK, mesh / filter nodes |
| project, assets | format, autosave, migration / media index |
| audio, storyboard | mixing, waveforms / scenes, shots |
| ai | capability interfaces and provider adapters |
| plugins | versioned loader |
| ui, app | widgets / startup |

A folder is created when its first code lands. Tests in tests/{unit,integration,performance}; resources/, packaging/, scripts/ likewise.

Rules: model and animation code never use Widgets or ai. All edits are undoable commands. Workers render immutable snapshots, never the live model. Expected errors use Result; exceptions are caught at thread and plugin boundaries. AI output enters a project only through a user-approved command.

## Risks
| Risk | Mitigation |
|---|---|
| Scope is years of work for one person | Small phases, feature matrix |
| Time model hard to change later | Decide ticks and rational FPS before Phase 1 code |
| Skia build cost | QPainter behind IRenderer first; measure |
| Preview speed on large scenes | Dirty regions, frame cache, snapshots |
| Data loss | Atomic writes (QSaveFile), backups, round-trip tests |
| FFmpeg licensing | Separate process, LGPL build; H.264 via h264_mf (libx264 is GPL) |
| Qt licensing | LGPL dynamic linking; check each module |
| Native plugins cannot be sandboxed | Explicit user trust; isolation is limited |
| AI APIs change, cost money | Adapters, mocked tests, cancel and timeout |
| Lip-sync quality varies by language | Provider timestamps or offline analyser; always editable |
