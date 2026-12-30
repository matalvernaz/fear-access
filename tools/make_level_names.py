# make_level_names.py writes one name table per level for the scanner: the doors, switches and other usable world models, the boards and vent covers that block a way until broken, and the characters placed in the level or spawned by it, each with its position in the level file and a plain name ("glass door", "phone", "elevator button", "Betters", "soldier"). The plugin matches the things it finds in the game to these by position: characters exactly (their spawn point is the file's position), doors and switches to the nearest one, since the game keeps a world model's centre while the file keeps its pivot.
# Designer names ("Prop113", "01_Door.Door_WM") are never written as names; they only feed the rules below. The tables are made from the player's own game files, so they aren't committed.
#
# Usage: python -I tools/make_level_names.py <Worlds/Release folder> <output folder> [level ...]

import json
import os
import re
import subprocess
import sys

DOOR_CLASSES = {"RotatingDoor", "SlidingDoor"}
USABLE_CLASSES = {"RotatingSwitch", "SlidingSwitch", "RotatingWorldModel", "SlidingWorldModel", "SpinningWorldModel"}

# Characters by their model template (the models database record), first match wins.
CHARACTER_RULES = [
	(r"^soldier_elite", "elite soldier"),
	(r"^soldier", "soldier"),
	(r"^fastrope", "soldier"),
	(r"^heavyarmor", "heavy armour"),
	(r"^powerarmor", "power armour"),
	(r"^assassin", "assassin"),
	(r"^sniper", "sniper"),
	(r"^atcsecurity", "security guard"),
	(r"^deltaforce", "Delta Force soldier"),
	(r"^turret", "turret"),
	(r"^flyingdrone", "drone"),
	(r"^scientist", "scientist"),
	(r"^corpse", "corpse"),
	(r"^meatpuppet", "body"),
	(r"^jankowski_meatpuppet", "Jankowski"),
	(r"^rat", "rat"),
	(r"^crow", "crow"),
	(r"^fettel", "Fettel"),
	(r"^alma", "Alma"),
	(r"^betters", "Betters"),
	(r"^jin", "Jin"),
	(r"^jankowski", "Jankowski"),
	(r"^holiday", "Holiday"),
	(r"^mapes", "Mapes"),
	(r"^moody", "Moody"),
	(r"^wade", "Wade"),
	(r"^alice", "Alice"),
]

# Doors by what their name and opening sound say, first match wins; the class gives the default.
DOOR_RULES = [
	(r"elev", "elevator door"),
	(r"fence", "fence gate"),
	(r"gate", "gate"),
	(r"glass", "glass door"),
	(r"cardoor|car_door|^car", "car door"),
	(r"garage", "garage door"),
	(r"hatch", "hatch"),
	(r"vault", "vault door"),
	(r"secdoor|security", "security door"),
]

# Switches and other usable world models by their name.
USABLE_RULES = [
	(r"phone", "phone"),
	(r"laptop", "laptop"),
	(r"elev.*(btn|button|panel)|(btn|button|panel).*elev", "elevator button"),
	(r"door_?panel|door_switch|doorswitch", "door panel"),
	(r"gate.*(panel|switch)", "gate control"),
	(r"turret", "turret switch"),
	(r"keypad", "keypad"),
	(r"valve", "valve"),
	(r"lever", "lever"),
	(r"computer|server|terminal|monitor", "computer"),
	(r"door", "door"),
	(r"panel|screen", "panel"),
	(r"button|btn", "button"),
	(r"switch", "switch"),
]


def first_match(rules, text, default):
	for pattern, name in rules:
		if re.search(pattern, text):
			return name
	return default


def read_objects(world_tool, world_path):
	result = subprocess.run([sys.executable, "-I", world_tool, "objects", world_path], capture_output=True, text=True, encoding="utf-8", errors="replace")
	if result.returncode != 0:
		raise SystemExit(f"world.py failed on {world_path}: {result.stderr.strip()}")
	objects = []
	for line in result.stdout.splitlines():
		if line.startswith("{"):
			objects.append(json.loads(line))
	return objects


def position(properties):
	pos = properties.get("Pos")
	if not isinstance(pos, list) or len(pos) != 3:
		return None
	return pos


def level_entries(objects):
	entries = []
	templates = {}
	for obj in objects:
		properties = obj["properties"]
		if obj["class"] == "CAI" and properties.get("Template") == 1:
			templates[properties.get("Name", "").lower()] = properties.get("ModelTemplate", "")
	for obj in objects:
		cls = obj["class"]
		properties = obj["properties"]
		pos = position(properties)
		if pos is None:
			continue
		name = (properties.get("Name") or "").lower()
		if cls in DOOR_CLASSES:
			sound = (properties.get("OpeningSound") or properties.get("OnSound") or "").lower()
			default = "sliding door" if cls == "SlidingDoor" else "door"
			entries.append(("door", pos, first_match(DOOR_RULES, name + " " + sound, default), cls))
		elif cls in USABLE_CLASSES and "ActivationType" in properties:
			entries.append(("usable", pos, first_match(USABLE_RULES, name, "switch" if "Switch" in cls else "usable object"), cls))
		elif cls == "CAI" and properties.get("Template") != 1:
			model = (properties.get("ModelTemplate") or "").lower()
			entries.append(("character", pos, first_match(CHARACTER_RULES, model, "person"), cls))
		elif cls == "WorldModel" and properties.get("NeverDestroy") == 0 and re.search(r"[.](dmgfront|damagefront)$", name):
			# Things that block a way until broken (the first level says "Break or shoot the loose boards to clear a route"): boards nailed across an opening and vent covers, each a prefab whose front damage brush breaks it.
			prefab = name.split(".")[0]
			entries.append(("breakable", pos, "vent cover" if "vent" in prefab else ("loose board" if "board" in prefab else "breakable thing"), cls))
		elif cls == "AISpawner":
			model = templates.get((properties.get("Target") or "").lower(), "").lower()
			if model:
				entries.append(("character", pos, first_match(CHARACTER_RULES, model, "person"), cls))
	return collapse(entries)


# One thing can be several objects in the file (a panel's screen in each of its states, a door's leaves sharing a name): entries of the same kind and name within a metre of one another become one.
def collapse(entries):
	kept = []
	for entry in entries:
		kind, pos, name, cls = entry
		duplicate = False

		# Boards nailed one above another each break on their own, and aiming level at a stack of three goes between them, so each is its own entry.
		for other_kind, other_pos, other_name, other_cls in kept if kind != "breakable" else []:
			if other_kind == kind and other_name == name and sum((a - b) ** 2 for a, b in zip(pos, other_pos)) < 100.0 ** 2:
				duplicate = True
				break
		if not duplicate:
			kept.append(entry)
	return kept


def main(arguments):
	if len(arguments) < 2:
		print("Usage: make_level_names.py <Worlds/Release folder> <output folder> [level ...]")
		return 2
	folder, output = arguments[0], arguments[1]
	wanted = {name.lower() for name in arguments[2:]}
	world_tool = os.path.join(os.path.dirname(os.path.abspath(__file__)), "world.py")
	os.makedirs(output, exist_ok=True)
	written = 0
	for file_name in sorted(os.listdir(folder)):
		if not file_name.lower().endswith(".world00p"):
			continue
		level = file_name[: -len(".World00p")]
		if wanted and level.lower() not in wanted:
			continue
		entries = level_entries(read_objects(world_tool, os.path.join(folder, file_name)))
		with open(os.path.join(output, level + ".txt"), "w", encoding="ascii", newline="\n") as table:
			table.write(f"# F.E.A.R. Access names for {level}, from its level file (tools/make_level_names.py). Kind, position x y z, name.\n")
			for kind, pos, name, _ in entries:
				table.write(f"{kind} {pos[0]:.1f} {pos[1]:.1f} {pos[2]:.1f} {name}\n")
		counts = {}
		for kind, _, _, _ in entries:
			counts[kind] = counts.get(kind, 0) + 1
		print(f"{level}: {len(entries)} names ({', '.join(f'{count} {kind}' for kind, count in sorted(counts.items()))})")
		written += 1
	print(f"Wrote {written} tables to {output}.")
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
