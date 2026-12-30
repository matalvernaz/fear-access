# pe.py reads 32-bit Windows DLLs well enough to find the game's classes by their run-time type information (RTTI): which vtable belongs to which class, what each class derives from, and what code sits behind each virtual function. It's how we locate menu and HUD code in the retail GameClient.dll using the SDK's class names as the map.
#
# Usage (capstone is needed for disassembly; it's installed in ~/venvs/zig):
#	~/venvs/zig/bin/python -I tools/pe.py classes <dll> [name filter]
#	~/venvs/zig/bin/python -I tools/pe.py vtable <dll> <class name> [instructions per slot]
#	~/venvs/zig/bin/python -I tools/pe.py disasm <dll> <rva in hex> [instruction count]

import struct
import sys


class PortableExecutable:
	def __init__(self, path):
		with open(path, "rb") as dll_file:
			self.data = dll_file.read()
		header_offset = struct.unpack_from("<I", self.data, 0x3C)[0]
		if self.data[header_offset:header_offset + 4] != b"PE\0\0":
			raise ValueError(f"{path} isn't a PE file.")
		section_count = struct.unpack_from("<H", self.data, header_offset + 6)[0]
		self.timestamp = struct.unpack_from("<I", self.data, header_offset + 8)[0]
		optional_size = struct.unpack_from("<H", self.data, header_offset + 20)[0]
		optional_offset = header_offset + 24
		self.image_base = struct.unpack_from("<I", self.data, optional_offset + 28)[0]
		section_table = optional_offset + optional_size
		self.sections = []
		for index in range(section_count):
			base = section_table + index * 40
			name = self.data[base:base + 8].rstrip(b"\0").decode("latin-1")
			virtual_size, virtual_address, raw_size, raw_pointer = struct.unpack_from("<4I", self.data, base + 8)
			self.sections.append({"name": name, "rva": virtual_address, "virtual_size": virtual_size, "raw_size": raw_size, "raw_pointer": raw_pointer})

	def section(self, name):
		for section in self.sections:
			if section["name"] == name:
				return section
		raise KeyError(name)

	def rva_to_offset(self, rva):
		for section in self.sections:
			if section["rva"] <= rva < section["rva"] + section["raw_size"]:
				return rva - section["rva"] + section["raw_pointer"]
		return None

	def section_of_rva(self, rva):
		for section in self.sections:
			if section["rva"] <= rva < section["rva"] + max(section["virtual_size"], section["raw_size"]):
				return section["name"]
		return None

	def u32_at_rva(self, rva):
		offset = self.rva_to_offset(rva)
		if offset is None:
			return None
		return struct.unpack_from("<I", self.data, offset)[0]

	def c_string_at_rva(self, rva):
		offset = self.rva_to_offset(rva)
		end = self.data.index(b"\0", offset)
		return self.data[offset:end].decode("latin-1")


def find_rtti(executable):
	"""Returns {class name: {"vtables": [rva...], "bases": [names]}} from the RTTI records."""
	image_base = executable.image_base

	# Type descriptors: a pointer to type_info's vtable, a spare zero, then the decorated name ".?AV...@@".
	type_descriptors = {}
	for section_name in (".data", ".rdata"):
		try:
			section = executable.section(section_name)
		except KeyError:
			continue
		start = section["raw_pointer"]
		end = start + section["raw_size"]
		position = executable.data.find(b".?A", start, end)
		while position != -1:
			name_end = executable.data.find(b"\0", position, end)
			decorated = executable.data[position:name_end].decode("latin-1")
			descriptor_offset = position - 8
			descriptor_rva = descriptor_offset - section["raw_pointer"] + section["rva"]
			if decorated.startswith((".?AV", ".?AU")) and decorated.endswith("@@"):
				type_descriptors[descriptor_rva + image_base] = decorated[4:-2]
			position = executable.data.find(b".?A", name_end, end)

	# Complete object locators: signature 0, offset, constructor displacement, type descriptor, hierarchy descriptor.
	rdata = executable.section(".rdata")
	locators = {}
	rdata_start = rdata["raw_pointer"]
	rdata_end = rdata_start + rdata["raw_size"]
	for offset in range(rdata_start, rdata_end - 20, 4):
		signature, this_offset, constructor_offset, type_va, hierarchy_va = struct.unpack_from("<5I", executable.data, offset)
		if signature != 0 or type_va not in type_descriptors:
			continue
		if executable.section_of_rva(hierarchy_va - image_base) is None:
			continue
		locator_va = offset - rdata["raw_pointer"] + rdata["rva"] + image_base
		locators[locator_va] = (type_descriptors[type_va], this_offset, hierarchy_va)

	# A vtable sits one slot after a pointer to its locator.
	classes = {}
	for offset in range(rdata_start, rdata_end - 8, 4):
		value = struct.unpack_from("<I", executable.data, offset)[0]
		if value not in locators:
			continue
		class_name, this_offset, hierarchy_va = locators[value]
		vtable_rva = offset + 4 - rdata["raw_pointer"] + rdata["rva"]
		first_entry = executable.u32_at_rva(vtable_rva)
		if first_entry is None or executable.section_of_rva(first_entry - image_base) != ".text":
			continue
		entry = classes.setdefault(class_name, {"vtables": [], "bases": []})
		entry["vtables"].append({"rva": vtable_rva, "this_offset": this_offset})
		if not entry["bases"]:
			entry["bases"] = read_bases(executable, hierarchy_va, type_descriptors)
	return classes


def read_bases(executable, hierarchy_va, type_descriptors):
	image_base = executable.image_base
	hierarchy_rva = hierarchy_va - image_base
	base_count = executable.u32_at_rva(hierarchy_rva + 8)
	base_array_va = executable.u32_at_rva(hierarchy_rva + 12)
	names = []
	for index in range(base_count or 0):
		base_descriptor_va = executable.u32_at_rva(base_array_va - image_base + index * 4)
		type_va = executable.u32_at_rva(base_descriptor_va - image_base)
		names.append(type_descriptors.get(type_va, "?"))
	return names


def vtable_entries(executable, vtable_rva):
	entries = []
	rva = vtable_rva
	while True:
		value = executable.u32_at_rva(rva)
		if value is None or executable.section_of_rva(value - executable.image_base) != ".text":
			break
		entries.append(value - executable.image_base)
		rva += 4
	return entries


def disassemble(executable, function_rva, count):
	import capstone
	disassembler = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
	offset = executable.rva_to_offset(function_rva)
	code = executable.data[offset:offset + count * 15]
	lines = []
	for instruction in disassembler.disasm(code, function_rva + executable.image_base):
		lines.append(f"{instruction.address - executable.image_base:08x}  {instruction.mnemonic} {instruction.op_str}")
		if len(lines) >= count:
			break
	return lines


def main(arguments):
	if len(arguments) < 2:
		print("Usage: pe.py classes <dll> [filter] | vtable <dll> <class> [count] | disasm <dll> <rva> [count]")
		return 2
	command = arguments[0]
	executable = PortableExecutable(arguments[1])
	if command == "classes":
		name_filter = arguments[2].lower() if len(arguments) > 2 else ""
		classes = find_rtti(executable)
		for class_name in sorted(classes):
			if name_filter and name_filter not in class_name.lower():
				continue
			info = classes[class_name]
			vtables = ", ".join(f"{vtable['rva']:08x}+{vtable['this_offset']}" for vtable in info["vtables"])
			print(f"{class_name}: vtables {vtables}; bases {' > '.join(info['bases'][1:])}")
		return 0
	if command == "vtable":
		class_name = arguments[2]
		count = int(arguments[3]) if len(arguments) > 3 else 6
		classes = find_rtti(executable)
		primary = [vtable for vtable in classes[class_name]["vtables"] if vtable["this_offset"] == 0][0]
		for slot, function_rva in enumerate(vtable_entries(executable, primary["rva"])):
			print(f"slot {slot} ({slot * 4:#x}): {function_rva:08x}")
			for line in disassemble(executable, function_rva, count):
				print("    " + line)
		return 0
	if command == "disasm":
		function_rva = int(arguments[2], 16)
		count = int(arguments[3]) if len(arguments) > 3 else 40
		for line in disassemble(executable, function_rva, count):
			print(line)
		return 0
	print(f"Unknown command {command}.")
	return 2


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
