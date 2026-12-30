# AI Animation Studio: user manual

## Draw and animate
Choose Select, Rectangle, Ellipse, Pencil, Pen, Bone, Polygon, Star or Text.
Double-click selected text to edit its words, font and size.
Edit > Gradient fill blends the fill color into a second color. Move the timeline to another frame, then move a shape:
that creates a keyframe. Properties sets exact values and easing; Curves edits them as a graph.
Mouse wheel zooms, middle-drag pans. Drag diamonds in the timeline to retime.
Pen: click for corners, drag for curves, Enter to finish, click the first point to close.

Edit > Scene settings sets size, frame rate and length. Edit > Preferences sets theme and autosave.

Edit > Keyboard shortcuts changes any command's keys. See TROUBLESHOOTING.md for common problems.

## Camera
Choose the Camera tool, move to a frame, drag to pan and use the wheel to zoom; each sets a keyframe.
The dashed frame shows the shot. View > View through camera (Ctrl+Shift+C) previews it; editing is off there.
Drag the blue diamonds in the timeline to retime. Reset or remove keys from the View menu.

Ctrl+Shift+K copies the pose of the selected layer and everything under it; Ctrl+Shift+V keys it at another frame.
Edit > Insert frames and Delete frames retime keys, camera and audio from the current frame.

Properties also holds Blur, Shadow, Glow, Brightness, Contrast, Saturation and Hue; all can be keyframed.

If playback stutters, choose View > Preview quality > Half or Quarter. Exports stay full quality.

## Grid, fill and eraser
View menu: Grid, Snap to grid and guides, Grid spacing, and guides. Drag a guide with Select; drag it off the page to remove it.
Fill: choose the tool, pick a color, click shapes. Eraser: erases the selected (or clicked) shape without destroying it;
Edit > Restore erased parts brings it back. Erasing is not included in SVG export and does not work on bent shapes.

## Expressions and rigs
Group the parts of a face (eyes, mouths, brows). Pose it, then Character > Save expression. Character > Apply expression
keys that pose at the current frame. Show or hide parts with Opacity, not Ctrl+H.
Character > Save character rig stores the selected group or bone, posed as now and without animation, for other projects.

## Converters
Select a layer and choose Convert property (Edit menu or Properties). Sine wave and Random add movement on top of the
keyframes; Time loop repeats a range; Linear adds a steady change; Stepped holds values. A field marked ~ edits the
keyframed base value. Edit > Bake converters to keys turns the result into ordinary keyframes.

## Movie
In the Scenes panel, Transition and notes sets how a scene comes in (cut, fade, dissolve) and holds notes.
File > Export whole movie joins all scenes. They need the same frame rate; size follows the first scene.

## Organise
Ctrl+] and Ctrl+[ move a layer forward or back. Edit > Blend mode changes how a shape mixes with what is below.
Ctrl+H hides a layer, Ctrl+L locks it, F2 renames it. Ctrl+Shift+O shows onion skin (red before, green after).
Ctrl+G group, Ctrl+Shift+G ungroup, Ctrl+M mask (inside a group), Ctrl+D duplicate.
The Scenes panel holds several shots in one project.

## Rig
Draw bones; start on a selected bone's tip to add a child. Select bones and artwork in Layers:
Ctrl+B attaches rigidly, Ctrl+Shift+B bends paths. Drag a bone to rotate it, or a child's tip for IK.

## Audio and export
File > Import audio (WAV). Drag a waveform to move it; right-click for volume, trim and fades.
Video export (MP4, WebM, ProRes MOV, GIF) needs FFmpeg installed separately. WebM, MOV, GIF and PNG can be transparent. PNG sequence and SVG frame export need nothing extra.

## AI Studio
Use AI Studio > Test Google connection first: it costs nothing. In Storyboard, leave the script empty to generate
one from a short idea.
Enter your Google API key first; requests may be charged. Images, voice and storyboard are under AI Studio.
Lip-sync: group mouth shapes. Loudness method: closed at the bottom, widest at the top.
Rhubarb method: name them A, B, C, D (E, F, G, H, X optional).

## Files
File > Open recent lists the last eight projects. If pictures or sounds were moved, File > Find missing files
searches a folder for files with the same names.

## If something goes wrong
Changes are autosaved every minute and offered back after a crash. Each save keeps .bak1 to .bak3.
The log is studio.log in %LOCALAPPDATA%\AIAnimationStudio\AIAnimationStudio.
