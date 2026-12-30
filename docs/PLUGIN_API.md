# Plugin API, version 1
Put a folder in the plugins folder (Plugins > Manage plugins > Open plugins folder), then tick it.
Any change to its files removes the approval. The example needs Python on PATH: examples/plugins/bounce.

`plugin.json`: apiVersion (1), name (unique), version, program (command and arguments; a file in the folder
or a program on PATH), commands [{id, title}], permissions ("read-scene", "edit-scene"), requires (names of
plugins that must also be enabled).

The app writes to stdin: `{"apiVersion":1,"command":id,"scene":{width,height,fps,frames,shapes}}`.
`shapes` (name, x, y, w, h, locked) is sent only with read-scene. Write one JSON object to stdout:
`{"changes":[...]}`.

- `{"op":"addShape","type":"rectangle"|"ellipse","name","x","y","w","h","color"}`
- `{"op":"setKeys","shape":index,"property":"x|y|rotation|scale|opacity|blur|shadow|glow|brightness|contrast|saturation|hue","keys":[[frame,value]]}`

Limits: 30 seconds, 5 MB output, 1000 changes. One invalid change rejects all of them.
Permissions limit what the app sends and accepts. They do not sandbox the program.
