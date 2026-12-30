# levels_report.py measures, for every single-player level, how much of the player's route the AI's walkable-space map (the nav mesh) covers, and lists the things a blind player has to find: start points, the triggers that move the story on, doors, switches, ladders and the level exit.
#
# Usage:
#	python3 -I tools/levels_report.py <folder of .World00p files> [output folder]
#
# Units in F.E.A.R. are centimetres (a doorway trigger is 140 wide and 230 tall), so distances are reported in metres.

import json
import os
import sys

# These tools run with python3 -I (isolated mode), which leaves the script's own folder off the import path, so add it back by hand.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import world

# A trigger or object counts as "on the nav mesh" if a walkable poly sits under or beside it within these margins.
HORIZONTAL_MARGIN = 100.0
BELOW_MARGIN = 250.0
ABOVE_MARGIN = 100.0

DOOR_CLASSES = {"RotatingDoor", "SlidingDoor", "Door", "DoorKnob", "SpinningWorldModel"}
SWITCH_CLASSES = {"RotatingSwitch", "SlidingSwitch", "Switch", "Button"}
LADDER_CLASSES = {"Ladder"}
PICKUP_CLASSES = {"WeaponItem", "GearItem", "AmmoBox", "PickupItem"}
INTEL_CLASSES = {"Intelligence", "IntelItem", "Intel"}


def object_position(world_object):
	return world_object["properties"].get("Pos")


def command_text(world_object):
	"""Every command-like string an object carries, joined, lower-cased, for searching."""
	parts = []
	for name, value in world_object["properties"].items():
		if isinstance(value, str) and ("command" in name.lower() or name.lower().startswith("command") or "cmd" in name.lower()):
			parts.append(value)
	return " ; ".join(parts).lower()


def build_poly_index(navmesh):
	"""A coarse grid over the polys' flat bounds so point lookups don't scan every poly."""
	cell_size = 500.0
	grid = {}
	for poly in navmesh["polys"]:
		low_x = int(poly["bounds_min"][0] // cell_size)
		high_x = int(poly["bounds_max"][0] // cell_size)
		low_z = int(poly["bounds_min"][2] // cell_size)
		high_z = int(poly["bounds_max"][2] // cell_size)
		for cell_x in range(low_x, high_x + 1):
			for cell_z in range(low_z, high_z + 1):
				grid.setdefault((cell_x, cell_z), []).append(poly)
	return grid, cell_size


def near_navmesh(position, extent, poly_grid):
	"""True if any walkable poly overlaps the box around position, widened by the margins."""
	grid, cell_size = poly_grid
	half_x = extent[0] + HORIZONTAL_MARGIN
	half_z = extent[2] + HORIZONTAL_MARGIN
	low_y = position[1] - extent[1] - BELOW_MARGIN
	high_y = position[1] + extent[1] + ABOVE_MARGIN
	low_x = position[0] - half_x
	high_x = position[0] + half_x
	low_z = position[2] - half_z
	high_z = position[2] + half_z
	for cell_x in range(int(low_x // cell_size), int(high_x // cell_size) + 1):
		for cell_z in range(int(low_z // cell_size), int(high_z // cell_size) + 1):
			for poly in grid.get((cell_x, cell_z), []):
				if poly["bounds_max"][0] < low_x or poly["bounds_min"][0] > high_x:
					continue
				if poly["bounds_max"][2] < low_z or poly["bounds_min"][2] > high_z:
					continue
				if poly["bounds_max"][1] < low_y or poly["bounds_min"][1] > high_y:
					continue
				return True
	return False


def report_level(path):
	level = world.load_world(path)
	navmesh = level["navmesh"]
	objects = level["objects"]
	result = {"level": os.path.splitext(os.path.basename(path))[0]}

	# The nav mesh itself: size, how many separate pieces, and what its special links are.
	if navmesh is None:
		result["navmesh"] = None
		poly_grid = ({}, 500.0)
	else:
		area = sum(world.poly_area(poly, navmesh["edges"]) for poly in navmesh["polys"])
		link_classes = {}
		for world_object in objects:
			if world_object["class"].startswith("AINavMeshLink"):
				link_classes[int(world_object["properties"].get("AINavMeshLinkID", -1))] = world_object["class"]
		link_type_counts = {}
		for link in navmesh["links"]:
			link_class = link_classes.get(link["id"], "unknown")
			link_type_counts[link_class] = link_type_counts.get(link_class, 0) + 1
		component_sizes = {}
		for poly in navmesh["polys"]:
			component_sizes[poly["component"]] = component_sizes.get(poly["component"], 0) + 1
		result["navmesh"] = {
			"polys": len(navmesh["polys"]),
			"square_metres": round(area / 10000.0),
			"components": len(component_sizes),
			"largest_component_polys": max(component_sizes.values()) if component_sizes else 0,
			"links": link_type_counts,
		}
		poly_grid = build_poly_index(navmesh)

	# The player's route, as the designers marked it: start points and the triggers the player walks into.
	starts = [world_object for world_object in objects if world_object["class"] == "GameStartPoint"]
	player_triggers = [world_object for world_object in objects if world_object["class"] == "PlayerTrigger"]
	covered_triggers = 0
	uncovered_trigger_names = []
	for trigger in player_triggers:
		dims = trigger["properties"].get("Dims", (0.0, 0.0, 0.0))
		if near_navmesh(object_position(trigger), dims, poly_grid):
			covered_triggers += 1
		else:
			uncovered_trigger_names.append(trigger["properties"].get("Name", "?"))
	covered_starts = sum(1 for start in starts if near_navmesh(object_position(start), (0.0, 0.0, 0.0), poly_grid))

	# Where the level ends: anything whose commands tell the player to exit the level.
	exits = []
	for world_object in objects:
		if "exitlevel" in command_text(world_object):
			exits.append({
				"class": world_object["class"],
				"name": world_object["properties"].get("Name", "?"),
				"position_m": [round(value / 100.0, 1) for value in object_position(world_object)],
			})

	# Things a blind player needs to find or use.
	def count_classes(class_names):
		return sum(1 for world_object in objects if world_object["class"] in class_names)

	doors = [world_object for world_object in objects if world_object["class"] in DOOR_CLASSES]
	covered_doors = sum(1 for door in doors if near_navmesh(object_position(door), (50.0, 100.0, 50.0), poly_grid))
	result["route"] = {
		"start_points": len(starts),
		"start_points_on_navmesh": covered_starts,
		"player_triggers": len(player_triggers),
		"player_triggers_on_navmesh": covered_triggers,
		"uncovered_trigger_examples": uncovered_trigger_names[:12],
		"doors": len(doors),
		"doors_on_navmesh": covered_doors,
		"switches": count_classes(SWITCH_CLASSES),
		"ladders": count_classes(LADDER_CLASSES),
		"pickups": count_classes(PICKUP_CLASSES),
		"exits": exits,
	}
	class_counts = {}
	for world_object in objects:
		class_counts[world_object["class"]] = class_counts.get(world_object["class"], 0) + 1
	result["classes"] = class_counts
	return result


def main(arguments):
	if not arguments:
		print("Usage: levels_report.py <folder of .World00p files> [output folder]")
		return 2
	folder = arguments[0]
	output_folder = arguments[1] if len(arguments) > 1 else None
	world_files = sorted(name for name in os.listdir(folder) if name.lower().endswith(".world00p"))
	if not world_files:
		print(f"No .World00p files in {folder}. Point this at the extracted Worlds/Release folder.")
		return 1
	all_results = []
	for name in world_files:
		result = report_level(os.path.join(folder, name))
		all_results.append(result)
		navmesh = result["navmesh"]
		route = result["route"]
		navmesh_text = "no nav mesh" if navmesh is None else f"{navmesh['polys']} polys, {navmesh['square_metres']} m2, {navmesh['components']} pieces, links {navmesh['links']}"
		print(f"{result['level']}: {navmesh_text}")
		print(f"  triggers on mesh {route['player_triggers_on_navmesh']}/{route['player_triggers']}, starts {route['start_points_on_navmesh']}/{route['start_points']}, doors {route['doors_on_navmesh']}/{route['doors']}, switches {route['switches']}, ladders {route['ladders']}, exits {len(route['exits'])}")
	if output_folder:
		os.makedirs(output_folder, exist_ok=True)
		with open(os.path.join(output_folder, "levels.json"), "w") as output_file:
			json.dump(all_results, output_file, indent=1)
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
