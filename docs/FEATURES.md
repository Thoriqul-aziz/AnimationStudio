# Feature matrix, 0.41.0
Status: **Verified** = you reported it working on Windows (0.33.0, may have changed since).
**Tested** = automated tests on Linux, often not covering the windows. **Implemented** = written, untested.
**Missing** = not built.

| Area | Verified | Tested / Implemented | Missing |
|---|---|---|---|
| Foundation | build, installer, launch | icon and file association (implemented) | |
| Animation | keyframe and play a shape, save/reopen | easing, curves, timeline, onion skin | insert/delete frame, keyframe copy, playback range, preview quality, camera |
| Drawing | basic shapes | pencil, pen, polygon, star, text, gradients, SVG (subset) | fill/eraser/spline tools, join/split paths, tablet pressure, palettes, grid, guides |
| Layers | | groups, masks, hide/lock, order, blend, images | camera/filter/reference layers, nested compositions |
| Effects | | blur, shadow | motion blur, glow, colour correction, distortion, noise |
| Rigging | | bones, FK, two-bone IK, limits, path skinning | longer IK chains, weight/mesh editing, facial controls, rig templates |
| Scenes, storyboard | | multiple scenes, script panels, illustrations | sketches, transitions, notes, episodes |
| Audio | playback | tracks, trim, fades, waveform | splitting, looping, audio-only export |
| Export | MP4 | batch MP4, PNG sequence, SVG frame | WebM, MOV, AVI, GIF, JPEG, alpha, codec options, render pause |
| AI (Google only) | | image, references, characters, voice, storyboard (fake server; never called Google) | provider manager, inpaint/outpaint, music, effects, queue |
| Lip-sync | | loudness, Rhubarb (stand-in program) | |
| Safety, extension | | autosave, recovery, backups, shortcuts, themes, plugins v1 | asset relinking, recent files, saved workspaces |

Also open: project licence, performance measurements, tutorials.
