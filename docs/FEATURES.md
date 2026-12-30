# Feature matrix, 0.41.0
Status: **Verified** = you reported it working on Windows (0.33.0, or checklist steps 1-8 on 0.41.0).
**Tested** = automated tests on Linux, often not covering the windows. **Implemented** = written, untested.
**Missing** = not built.

| Area | Verified | Tested / Implemented | Missing |
|---|---|---|---|
| Foundation | build, installer, launch | icon and file association (implemented) | |
| Animation | keyframe and play a shape, save/reopen | easing, curves, timeline, onion skin, pose copy, insert/delete frames, converters (tested on Linux) | playback range, preview quality |
| Drawing | basic shapes | pencil, pen, polygon, star, text, gradients, SVG (subset), grid, snapping, guides, fill, eraser (tested on Linux) | spline tool, join/split paths, tablet pressure, palettes |
| Layers | | groups, masks, hide/lock, order, blend, images | camera/filter/reference layers, nested compositions |
| Effects | | blur, shadow, glow, colour correction | motion blur, levels, curves, distortion, noise |
| Rigging | | bones, FK, two-bone IK, limits, path skinning, saved expressions, rig files (tested on Linux) | longer IK chains, weight/mesh editing, facial control sliders |
| Camera | | pan and zoom keys, preview, export (tested) | camera rotation, camera curves |
| Scenes, storyboard | | multiple scenes, script panels, illustrations, transitions, notes, whole-movie export (tested) | sketches, episodes |
| Audio | playback | tracks, trim, fades, waveform | splitting, looping, audio-only export |
| Export | MP4 | batch MP4, PNG sequence, SVG frame, WebM, MOV, GIF, transparency (tested on Linux) | AVI, JPEG, codec options, render pause |
| AI (Google only) | | image, references, characters, voice, storyboard (fake server; never called Google) | provider manager, inpaint/outpaint, music, effects, queue |
| Lip-sync | | loudness, Rhubarb (stand-in program) | |
| Safety, extension | | autosave, recovery, backups, shortcuts, themes, plugins v1, recent files, relinking | saved workspaces |

Also open: project licence, performance measurements, tutorials.

## Verified on Windows, 0.41.0 (reported by the project owner)
Installer and icon; bones with rigid attach; dragging a forearm tip (IK); grouping; loudness lip-sync; text;
gradient; onion skin; save and double-click reopen; MP4 export with sound.
Not reported: Google AI and key storage (step 9), plugins (step 10), and features outside the checklist.
These override the Tested/Implemented column above.

## Verified on Windows, 0.48.0 (reported by the project owner)
Pose copy and insert frames; transparent WebM and GIF export; glow with Full and Half preview; finding a moved picture.
Still not reported: Google AI and key storage, plugins, ProRes MOV, delete frames, and features outside the checklists.

## Verified on Windows, 0.49.0 (reported by the project owner)
Build, grid snapping, moving a guide, eraser.
