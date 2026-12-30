# gamedb.py reads F.E.A.R.'s game databases (.Gamdb00p files, "GADB" version 3): the default controls, weapons, enemies, objectives and so on. It prints every category, record and attribute as plain text, or just the categories you name.
#
# Usage:
#	python3 -I tools/gamedb.py <database file> [category name ...]
#
# Layout: a header, a table holding every string and vector, then categories, each holding records, each holding typed attributes. Worked out from the file itself with the help of a community extractor's reading of it.

import struct
import sys

ATTRIBUTE_TYPES = ["Invalid", "Bool", "Float", "Int32", "String", "WString", "Vector2", "Vector3", "Vector4", "RecordLink", "Struct"]


def table_string(table, offset):
	end = table.index(b"\0", offset)
	return table[offset:end].decode("utf-8", errors="replace")


def table_wide_string(table, offset):
	end = offset
	while end + 1 < len(table) and (table[end] != 0 or table[end + 1] != 0):
		end += 2
	return table[offset:end].decode("utf-16-le", errors="replace")


def read_database(path):
	with open(path, "rb") as database_file:
		data = database_file.read()
	signature = data[0:4]
	version, table_length = struct.unpack_from("<2i", data, 4)
	if signature != b"GADB" or version != 3:
		raise ValueError(f"{path} isn't a version 3 game database (starts with {signature!r}, version {version}).")
	position = 28
	table = data[position:position + table_length]
	position += table_length

	def read(format_string):
		nonlocal position
		values = struct.unpack_from("<" + format_string, data, position)
		position += struct.calcsize("<" + format_string)
		return values

	categories = []
	category_count = read("i")[0]
	for category_index in range(category_count):
		category_name_offset, record_count = read("2i")
		category = {"name": table_string(table, category_name_offset), "records": []}
		for record_index in range(record_count):
			record_name_offset, attribute_count = read("2i")
			record = {"name": table_string(table, record_name_offset), "attributes": []}
			for attribute_index in range(attribute_count):
				name_offset, type_number, usage, value_count = read("4i")
				type_name = ATTRIBUTE_TYPES[type_number] if 0 <= type_number < len(ATTRIBUTE_TYPES) else f"type{type_number}"
				values = []
				for value_index in range(value_count):
					if type_name == "RecordLink":
						record_link, category_link = read("2h")
						values.append(("link", category_link, record_link))
						continue
					raw = read("i")[0]
					if type_name == "Bool":
						values.append(raw != 0)
					elif type_name == "Float":
						values.append(struct.unpack("<f", struct.pack("<i", raw))[0])
					elif type_name == "String":
						values.append(table_string(table, raw))
					elif type_name == "WString":
						values.append(table_wide_string(table, raw))
					elif type_name in ("Vector2", "Vector3", "Vector4"):
						size = int(type_name[-1])
						values.append(struct.unpack_from(f"<{size}f", table, raw))
					else:
						values.append(raw)
				record["attributes"].append({"name": table_string(table, name_offset), "type": type_name, "values": values})
			category["records"].append(record)
		categories.append(category)
	return categories


def link_name(categories, value):
	if isinstance(value, tuple) and value and value[0] == "link":
		category_index, record_index = value[1], value[2]
		if 0 <= category_index < len(categories) and 0 <= record_index < len(categories[category_index]["records"]):
			return categories[category_index]["name"] + "/" + categories[category_index]["records"][record_index]["name"]
		return "(no link)"
	return value


def main(arguments):
	if not arguments:
		print("Usage: gamedb.py <database file> [category name ...]")
		return 2
	categories = read_database(arguments[0])
	wanted = set(arguments[1:])
	for category in categories:
		if wanted and category["name"] not in wanted:
			continue
		print(f"[{category['name']}] {len(category['records'])} records")
		for record in category["records"]:
			parts = []
			for attribute in record["attributes"]:
				shown = [link_name(categories, value) for value in attribute["values"]]
				if len(shown) == 1:
					shown = shown[0]
				parts.append(f"{attribute['name']}={shown}")
			print(f"  {record['name']}: " + "; ".join(str(part) for part in parts))
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
