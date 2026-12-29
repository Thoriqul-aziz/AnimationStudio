import json, math, sys

scene = json.load(sys.stdin)["scene"]
index = len(scene.get("shapes", []))  # the new shape goes after the existing ones
floor = scene["height"] * 0.8
keys = [[f, floor - abs(math.sin(f / scene["fps"] * math.pi * 2)) * scene["height"] * 0.5]
        for f in range(scene["frames"])]
json.dump({"changes": [
    {"op": "addShape", "type": "ellipse", "name": "Ball", "x": scene["width"] / 2, "y": floor,
     "w": 80, "h": 80, "color": "#e8733a"},
    {"op": "setKeys", "shape": index, "property": "y", "keys": keys},
]}, sys.stdout)
