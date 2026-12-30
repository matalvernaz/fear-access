# arch.py lists and extracts files from F.E.A.R.'s .Arch00 archives (the LTAR format), so the level and game data can be studied on any machine.
#
# Usage:
#	python3 -I tools/arch.py list <archive>
#	python3 -I tools/arch.py extract <archive> <output folder> [path prefix ...]
#
# Prefixes are matched case-insensitively against the start of each stored path, so "worlds" pulls out every level.

import os
import struct
import sys
import zlib

# The header is the magic word, then eleven 32-bit fields.
HEADER_FORMAT = "<4s11I"
HEADER_SIZE = struct.calcsize(HEADER_FORMAT)

# A file entry: name offset, data offset, stored size, real size, compression flag.
FILE_ENTRY_FORMAT = "<IQQQI"
FILE_ENTRY_SIZE = struct.calcsize(FILE_ENTRY_FORMAT)

# A directory entry: name offset, first child directory, next sibling directory, number of files.
DIRECTORY_ENTRY_FORMAT = "<Iiii"
DIRECTORY_ENTRY_SIZE = struct.calcsize(DIRECTORY_ENTRY_FORMAT)

COPY_CHUNK_SIZE = 4 * 1024 * 1024


class ArchiveEntry:
	def __init__(self, path, offset, stored_size, real_size, compression):
		self.path = path
		self.offset = offset
		self.stored_size = stored_size
		self.real_size = real_size
		self.compression = compression


def read_name(name_table, offset):
	end = name_table.index(b"\0", offset)
	raw_name = name_table[offset:end]
	return raw_name.decode("latin-1")


def read_archive(archive_path):
	with open(archive_path, "rb") as archive_file:
		header_bytes = archive_file.read(HEADER_SIZE)
		if len(header_bytes) < HEADER_SIZE:
			raise ValueError(f"{archive_path} is too short to be an archive.")
		fields = struct.unpack(HEADER_FORMAT, header_bytes)
		magic = fields[0]
		version = fields[1]
		name_table_size = fields[2]
		directory_count = fields[3]
		file_count = fields[4]
		if magic != b"LTAR":
			raise ValueError(f"{archive_path} isn't an LTAR archive (it starts with {magic!r}).")
		if version != 3:
			raise ValueError(f"{archive_path} is LTAR version {version}; this tool only knows version 3.")

		# The name table, the file table and the directory table follow the header in that order.
		name_table = archive_file.read(name_table_size)
		file_table = archive_file.read(file_count * FILE_ENTRY_SIZE)
		directory_table = archive_file.read(directory_count * DIRECTORY_ENTRY_SIZE)

	# Files are stored directory by directory, in directory table order, so each directory's
	# file count says how many of the next file entries are its own.
	entries = []
	next_file_index = 0
	for directory_index in range(directory_count):
		directory_start = directory_index * DIRECTORY_ENTRY_SIZE
		directory_fields = struct.unpack_from(DIRECTORY_ENTRY_FORMAT, directory_table, directory_start)
		directory_name = read_name(name_table, directory_fields[0])
		directory_file_count = directory_fields[3]
		for file_index in range(next_file_index, next_file_index + directory_file_count):
			file_start = file_index * FILE_ENTRY_SIZE
			file_fields = struct.unpack_from(FILE_ENTRY_FORMAT, file_table, file_start)
			file_name = read_name(name_table, file_fields[0])
			if directory_name:
				full_path = directory_name + "/" + file_name
			else:
				full_path = file_name
			full_path = full_path.replace("\\", "/")
			entry = ArchiveEntry(full_path, file_fields[1], file_fields[2], file_fields[3], file_fields[4])
			entries.append(entry)
		next_file_index += directory_file_count

	# Every file should belong to exactly one directory; anything else means the layout guess is wrong.
	if next_file_index != file_count:
		raise ValueError(f"Directories account for {next_file_index} files but the header says {file_count}.")
	return entries


def extract_entry(archive_file, entry, output_root):
	output_path = os.path.join(output_root, *entry.path.split("/"))
	os.makedirs(os.path.dirname(output_path), exist_ok=True)
	archive_file.seek(entry.offset)

	# Uncompressed files are copied in chunks so big sound and texture files don't fill memory.
	if entry.compression == 0:
		remaining = entry.real_size
		with open(output_path, "wb") as output_file:
			while remaining > 0:
				chunk = archive_file.read(min(COPY_CHUNK_SIZE, remaining))
				if not chunk:
					raise ValueError(f"{entry.path} runs past the end of the archive.")
				output_file.write(chunk)
				remaining -= len(chunk)
		return output_path

	# Compressed files are zlib streams. They're small enough to inflate in one go.
	stored = archive_file.read(entry.stored_size)
	inflated = zlib.decompress(stored)
	if len(inflated) != entry.real_size:
		raise ValueError(f"{entry.path} inflated to {len(inflated)} bytes, expected {entry.real_size}.")
	with open(output_path, "wb") as output_file:
		output_file.write(inflated)
	return output_path


def main(arguments):
	if len(arguments) < 2 or arguments[0] not in ("list", "extract"):
		print(__doc__ if __doc__ else "Usage: arch.py list <archive> | extract <archive> <output folder> [prefix ...]")
		return 2
	command = arguments[0]
	archive_path = arguments[1]
	if not os.path.isfile(archive_path):
		print(f"There's no archive at {archive_path}. Check the path and try again.")
		return 1
	entries = read_archive(archive_path)

	if command == "list":
		for entry in entries:
			print(f"{entry.real_size}\t{entry.compression}\t{entry.path}")
		return 0

	if len(arguments) < 3:
		print("Extract needs an output folder after the archive path.")
		return 2
	output_root = arguments[2]
	prefixes = [prefix.lower().replace("\\", "/") for prefix in arguments[3:]]
	extracted_count = 0
	with open(archive_path, "rb") as archive_file:
		for entry in entries:
			lowered_path = entry.path.lower()
			if prefixes and not any(lowered_path.startswith(prefix) for prefix in prefixes):
				continue
			extract_entry(archive_file, entry, output_root)
			extracted_count += 1
	print(f"Extracted {extracted_count} of {len(entries)} files to {output_root}.")
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv[1:]))
