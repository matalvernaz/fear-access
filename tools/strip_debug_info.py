# strip_debug_info.py blanks the .debug_... sections of a built program or library. A piece of Zig's own runtime that is written in assembler leaves one there, and it names folders of the computer it was built on, the builder's own among them. Nothing reads those sections: the symbols of a build are in the .pdb files beside it, which stay with whoever built it. The build scripts run this on what they built, and tools/release_setup.py refuses to publish a file that still names the builder's folder.
#
# Usage: python -I tools/strip_debug_info.py <program> [<program> ...]

import struct
import sys


def sections(data):
	# Name, place in the file and size there of each section of a Windows program.
	header = struct.unpack_from("<I", data, 0x3C)[0]
	if data[:2] != b"MZ" or data[header:header + 4] != b"PE\0\0":
		raise SystemExit("That isn't a Windows program.")
	count, = struct.unpack_from("<H", data, header + 6)
	symbols, symbol_count = struct.unpack_from("<II", data, header + 12)
	optional, = struct.unpack_from("<H", data, header + 20)
	names = symbols + symbol_count * 18
	for index in range(count):
		at = header + 24 + optional + index * 40
		name = data[at:at + 8].rstrip(b"\0").decode("latin-1")
		if name.startswith("/") and name[1:].isdigit():
			# A name longer than eight letters sits in the table after the symbols.
			start = names + int(name[1:])
			name = data[start:data.index(b"\0", start)].decode("latin-1")
		size, place = struct.unpack_from("<II", data, at + 16)
		yield name, place, size


def main(arguments):
	if not arguments:
		print("Usage: strip_debug_info.py <program> [<program> ...]")
		return 2
	for path in arguments:
		with open(path, "rb") as program:
			data = bytearray(program.read())
		blanked = []
		for name, place, size in list(sections(bytes(data))):
			if name.startswith(".debug_") and any(data[place:place + size]):
				data[place:place + size] = bytes(size)
				blanked.append(name)
		if blanked:
			with open(path, "wb") as program:
				program.write(data)
			print(f"Blanked {', '.join(blanked)} in {path}.")
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
