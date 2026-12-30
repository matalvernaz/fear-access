# world.py reads F.E.A.R.'s compiled level files (.World00p): the objects the level designers placed, and the AI's walkable-space map (the nav mesh), so we can study how each level fits together without running the game.
#
# Usage:
#	python3 -I tools/world.py summary <world file>
#	python3 -I tools/world.py objects <world file> [class name ...]
#	python3 -I tools/world.py navmesh <world file>
#
# The layouts come from the game's own code in the 1.08 SDK: the nav mesh writer is
# Game/ObjectDLL/AINavMeshGen.cpp and its reader is CAINavMesh::RuntimeSetup in AINavMesh.cpp.
# The object and blind-data sections were worked out by the modding community and checked here.

import json
import math
import struct
import sys

WORLD_VERSION = 113

# Blind data entries are tagged with the ID of the object type that owns them.
NAVMESH_BLIND_ID = 0x83F47C31
NAVMESH_VERSION = 6

PROPERTY_STRING = 0
PROPERTY_VECTOR = 1
PROPERTY_COLOUR = 2
PROPERTY_FLOAT = 3
PROPERTY_INT = 4
PROPERTY_FLAGS = 5
PROPERTY_QUATERNION = 6
PROPERTY_COMMAND = 7
PROPERTY_TEXT = 8

# Nav mesh link types, in the order of the game's AIEnumNavMeshLinkTypeValues.h.
LINK_TYPE_NAMES = ["Base", "Climb", "Crawl", "DiveThru", "Door", "DuckRun", "DuckUnder", "Exit", "FlyThru", "FlamePot", "Jump", "JumpOver", "LoseTarget", "Player", "Stairs"]

EDGE_BORDER = 0
EDGE_SHARED = 1
INVALID_ID = 0xFFFFFFFF


class Reader:
	"""A cursor over a bytes object that reads little-endian values."""

	def __init__(self, data, position=0):
		self.data = data
		self.position = position

	def read(self, format_string):
		values = struct.unpack_from("<" + format_string, self.data, self.position)
		self.position += struct.calcsize("<" + format_string)
		return values

	def u32(self):
		return self.read("I")[0]

	def vector(self):
		return self.read("3f")

	def u32_list(self):
		count = self.u32()
		return list(self.read(f"{count}I")) if count else []


def c_string(buffer, offset):
	end = buffer.index(b"\0", offset)
	return buffer[offset:end].decode("latin-1")


def read_header(data):
	reader = Reader(data)
	version = reader.u32()
	if version != WORLD_VERSION:
		raise ValueError(f"This world is version {version}; the reader knows F.E.A.R.'s version {WORLD_VERSION}.")
	render_offset, sector_offset, object_offset, blind_offset = reader.read("4I")
	return {
		"render_offset": render_offset,
		"sector_offset": sector_offset,
		"object_offset": object_offset,
		"blind_offset": blind_offset,
	}


def read_objects(data, object_offset):
	reader = Reader(data, object_offset)
	object_count = reader.u32()
	objects = []
	for index in range(object_count):
		name_length = reader.read("H")[0]
		class_name = data[reader.position:reader.position + name_length].decode("latin-1")
		reader.position += name_length
		property_count, strings_size = reader.read("2I")
		strings = data[reader.position:reader.position + strings_size]
		reader.position += strings_size

		# Each property is a name, a type and four bytes that hold either the value itself or an offset into the strings block.
		properties = {}
		for property_index in range(property_count):
			name_offset, property_type = reader.read("2I")
			raw_value = data[reader.position:reader.position + 4]
			reader.position += 4
			property_name = c_string(strings, name_offset)
			if property_type == PROPERTY_FLOAT:
				value = struct.unpack("<f", raw_value)[0]
			elif property_type in (PROPERTY_INT, PROPERTY_FLAGS):
				value = struct.unpack("<i", raw_value)[0]
			else:
				value_offset = struct.unpack("<I", raw_value)[0]
				if property_type in (PROPERTY_STRING, PROPERTY_COMMAND, PROPERTY_TEXT):
					value = c_string(strings, value_offset)
				elif property_type in (PROPERTY_VECTOR, PROPERTY_COLOUR):
					value = struct.unpack_from("<3f", strings, value_offset)
				elif property_type == PROPERTY_QUATERNION:
					value = struct.unpack_from("<4f", strings, value_offset)
				else:
					raise ValueError(f"Object {index} ({class_name}) has a property of unknown type {property_type}.")
			properties[property_name] = value
		objects.append({"class": class_name, "properties": properties})
	return objects


def read_blind_index(data, blind_offset):
	"""Returns (type ID, start, size) for each blind data block. The index table sits after the data."""
	reader = Reader(data, blind_offset)
	entry_count, data_size = reader.read("2I")
	data_start = reader.position
	reader.position = data_start + data_size
	entries = []
	for entry_index in range(entry_count):
		block_size, type_id, block_start = reader.read("3I")
		entries.append((type_id, data_start + block_start, block_size))
	return entries


def read_navmesh(data, start):
	"""Unpacks the AI nav mesh in the order CAINavMesh::RuntimeSetup reads it."""
	reader = Reader(data, start)

	# The block opens with one extra 32-bit value (1 in every level checked so far) before the nav mesh's own header.
	block_prefix = reader.u32()
	version, already_fixed_up = reader.read("2I")
	if version != NAVMESH_VERSION:
		raise ValueError(f"Nav mesh version {version}; expected {NAVMESH_VERSION}.")

	# Edges: two corner points, the polys either side, and the inward edge normal.
	edges = []
	edge_count = reader.u32()
	for index in range(edge_count):
		fields = reader.read("2I3fI3fI3f2I3f")
		edges.append({
			"id": fields[0],
			"type": fields[1],
			"start": fields[2:5],
			"end": fields[6:9],
			"midpoint": fields[10:13],
			"poly_a": fields[13],
			"poly_b": fields[14],
		})

	edge_lists = reader.u32_list()
	region_lists = reader.u32_list()
	normal_count = reader.u32()
	normals = [reader.vector() for index in range(normal_count)]

	# Polys: convex walkable patches, each with its edges, its connected component and an optional link (ladder, door, jump...).
	polys = []
	poly_count = reader.u32()
	for index in range(poly_count):
		fields = reader.read("5I3f3f3f4I")
		edge_total = fields[14]
		edge_start = fields[15]
		polys.append({
			"id": fields[0],
			"normal": fields[1],
			"component": fields[2],
			"link": fields[3],
			"center": fields[5:8],
			"bounds_min": fields[8:11],
			"bounds_max": fields[11:14],
			"edges": edge_lists[edge_start:edge_start + edge_total],
		})

	region_poly_lists = reader.u32_list()
	regions = []
	region_count = reader.u32()
	for index in range(region_count):
		fields = reader.read("3I3ff")
		regions.append({"id": fields[0], "poly_count": fields[1], "center": fields[3:6], "radius": fields[6]})

	components = []
	component_count = reader.u32()
	for index in range(component_count):
		fields = reader.read("4I")
		components.append({"id": fields[0], "sensory": fields[1], "neighbor_count": fields[2], "neighbor_start": fields[3]})
	component_neighbor_lists = reader.u32_list()

	links = []
	link_count = reader.u32()
	for index in range(link_count):
		fields = reader.read("3I")
		links.append({"id": fields[0], "boundary_count": fields[1], "boundary_start": fields[2]})
	boundary_count = reader.u32()
	boundary_points = [reader.vector() for index in range(boundary_count)]

	cluster_count = reader.u32()
	reader.position += cluster_count * 8
	name_list_size = reader.u32()
	reader.position += name_list_size

	quad_tree_count = reader.u32()
	reader.position += quad_tree_count * 52
	quad_tree_poly_count = reader.u32()
	reader.position += quad_tree_poly_count * 4

	return {
		"end": reader.position,
		"edges": edges,
		"normals": normals,
		"polys": polys,
		"regions": regions,
		"components": components,
		"component_neighbor_lists": component_neighbor_lists,
		"links": links,
		"boundary_points": boundary_points,
	}


def poly_area(poly, edges):
	"""Convex polys: add up the triangles from the centre to each edge, measured flat on the ground."""
	area = 0.0
	center_x = poly["center"][0]
	center_z = poly["center"][2]
	for edge_id in poly["edges"]:
		edge = edges[edge_id]
		first_x = edge["start"][0] - center_x
		first_z = edge["start"][2] - center_z
		second_x = edge["end"][0] - center_x
		second_z = edge["end"][2] - center_z
		area += abs(first_x * second_z - second_x * first_z) / 2.0
	return area


def load_world(path):
	with open(path, "rb") as world_file:
		data = world_file.read()
	header = read_header(data)
	objects = read_objects(data, header["object_offset"])
	blind_entries = read_blind_index(data, header["blind_offset"])
	navmesh = None
	for type_id, start, size in blind_entries:
		if type_id == NAVMESH_BLIND_ID:
			navmesh = read_navmesh(data, start)
			# The reader must land exactly on the end of the block, or the layout is wrong somewhere.
			if navmesh["end"] != start + size:
				raise ValueError(f"Nav mesh parse ended at {navmesh['end'] - start} of {size} bytes.")
	return {"header": header, "objects": objects, "blind": blind_entries, "navmesh": navmesh}


def summary(world):
	class_counts = {}
	for world_object in world["objects"]:
		class_counts[world_object["class"]] = class_counts.get(world_object["class"], 0) + 1
	lines = [f"objects: {len(world['objects'])} in {len(class_counts)} classes"]
	for class_name, count in sorted(class_counts.items(), key=lambda item: -item[1]):
		lines.append(f"  {count}\t{class_name}")
	navmesh = world["navmesh"]
	if navmesh is None:
		lines.append("no nav mesh")
		return "\n".join(lines)
	border_count = sum(1 for edge in navmesh["edges"] if edge["type"] == EDGE_BORDER)
	total_area = sum(poly_area(poly, navmesh["edges"]) for poly in navmesh["polys"])
	lines.append(f"nav mesh: {len(navmesh['polys'])} polys, {len(navmesh['edges'])} edges ({border_count} border), {len(navmesh['components'])} components, {len(navmesh['links'])} links, {total_area / 10000:.0f} square metres if units are centimetres")
	return "\n".join(lines)


def main(arguments):
	if len(arguments) < 2:
		print("Usage: world.py summary|objects|navmesh <world file> [class name ...]")
		return 2
	command = arguments[0]
	world = load_world(arguments[1])
	if command == "summary":
		print(summary(world))
		return 0
	if command == "objects":
		wanted = set(arguments[2:])
		for world_object in world["objects"]:
			if wanted and world_object["class"] not in wanted:
				continue
			print(json.dumps(world_object))
		return 0
	if command == "navmesh":
		navmesh = world["navmesh"]
		print(json.dumps({key: len(value) for key, value in navmesh.items() if isinstance(value, list)}))
		return 0
	print(f"Unknown command {command}. Use summary, objects or navmesh.")
	return 2


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
